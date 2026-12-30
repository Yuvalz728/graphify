#include "BaseControllerModule.h"
#include "../core/frame.h"
#include "../../shared/auth_config.h"
#include "../../shared/auth_store.h"
#include "NodeDB.h"
#include "MeshRadio.h"
#include "MeshService.h"
#include "airtime.h"
#include "base_pins.h"
#include "configuration.h"
#include "main.h"
#include <Wire.h>

namespace cp = collar_proto;

BaseControllerModule *baseControllerModule;

constexpr uint32_t POLL_MS = 50;
constexpr uint32_t INA_PERIOD_MS = 1000;
static const char *TX_CTR_PATH = "/prefs/dog_tx.bin";
static const char *RX_CTR_PATH = "/prefs/dog_rx_collar.bin";

constexpr float ROUTINE_SHARE = 0.6f; // beacons/heartbeats stop at 60% of the duty cycle, alerts get the rest

BaseControllerModule::BaseControllerModule()
    : SinglePortModule("dogbase", meshtastic_PortNum_PRIVATE_APP), OSThread("DogBase"), logic()
{
    // Drive relays to their safe state as early as possible: transmitter relay de-energised = transmitter ON.
    for (uint8_t pin : {DOG_TX_RELAY_PIN, DOG_SIREN_RELAY_PIN, DOG_NVR_RELAY_PIN}) {
        digitalWrite(pin, LOW);
        pinMode(pin, OUTPUT);
    }
    digitalWrite(DOG_NVR_RELAY_PIN, HIGH); // energised = no alarm
    keyOk = collar_auth::parseKey(DOG_AUTH_KEY, authKey);
    loopbackOk = true; // see GPS_ON / GPS_OFF the phone sends through this node, to relay them to the collar
}

// INA219 bus-voltage register (0x02): bits 15..3 in 4 mV steps; needs no calibration,
// so it does not disturb Meshtastic's own INA219 telemetry driver on the same chip.
static bool readIna219BusMv(uint16_t &mv)
{
    Wire1.beginTransmission(DOG_INA219_ADDR);
    Wire1.write(0x02);
    if (Wire1.endTransmission(false) != 0)
        return false;
    if (Wire1.requestFrom((uint8_t)DOG_INA219_ADDR, (uint8_t)2) != 2)
        return false;
    uint16_t r = (uint16_t)Wire1.read() << 8;
    r |= Wire1.read();
    if (r & 0x01) // math overflow flag
        return false;
    mv = (r >> 3) * 4;
    return true;
}

int32_t BaseControllerModule::runOnce()
{
    uint32_t now = millis();
    if (firstTime) {
        firstTime = false;
        pinMode(DOG_FENCE_POWER_PIN, INPUT_PULLUP);
        pinMode(DOG_WIRE_BREAK_PIN, INPUT_PULLUP);
        pinMode(DOG_WALK_BUTTON_PIN, INPUT_PULLUP);
        uint32_t v = 0;
        tx.begin(collar_auth::loadU32(TX_CTR_PATH, v) ? v : 0);
        bool have = collar_auth::loadU32(RX_CTR_PATH, v);
        rxCollar.begin(have ? v : 0, have);
        if (!keyOk)
            LOG_ERROR("DogBase: DOG_AUTH_KEY is not 64 hex chars: radio frames disabled");
        LOG_INFO("DogBase: init");
    }

    if (now - lastInaRead >= INA_PERIOD_MS) {
        lastInaRead = now;
        inaOk = readIna219BusMv(inaMv);
        if (!inaOk)
            LOG_WARN("DogBase: INA219 read failed");
    }

    base::Inputs in;
    in.fencePowerLostRaw = digitalRead(DOG_FENCE_POWER_PIN) == HIGH; // opto off = no power
    in.wireBreakRaw = digitalRead(DOG_WIRE_BREAK_PIN) == LOW;
    in.walkButtonRaw = digitalRead(DOG_WALK_BUTTON_PIN) == LOW;
    in.inaOk = inaOk;
    in.battMv = inaMv;

    uint16_t before = logic.faults();
    base::Outputs out = logic.tick(in, now);
    if (logic.faults() != before)
        LOG_INFO("DogBase: faults 0x%04x -> 0x%04x", before, logic.faults());

    digitalWrite(DOG_TX_RELAY_PIN, out.txRelayCoil ? HIGH : LOW);
    digitalWrite(DOG_SIREN_RELAY_PIN, out.siren ? HIGH : LOW);
    digitalWrite(DOG_NVR_RELAY_PIN, out.nvr ? LOW : HIGH);

    // Router::send already refuses anything past the duty cycle (node-wide, rolling hour).
    float duty = getEffectiveDutyCycle();
    float used = airTime->utilizationTXPercent();
    bool allowPriority = duty >= 100 || used < duty;
    bool allowRoutine = duty >= 100 || used < duty * ROUTINE_SHARE;
    base::Msg m;
    if (logic.nextMessage(now, allowRoutine, allowPriority, m)) // at most one frame per poll
        send(m);

    return POLL_MS;
}

void BaseControllerModule::send(const base::Msg &m)
{
    if (!keyOk)
        return;
    meshtastic_MeshPacket *p = allocDataPacket();
    if (!p) {
        LOG_ERROR("DogBase: no packet buffer, dropped type 0x%02x", m.type);
        return;
    }
    uint8_t buf[base::MAX_FRAME];
    size_t n;
    if (m.type == cp::BEACON) {
        n = base::encode(buf, cp::BEACON, seq++, nullptr, 0);
        p->hop_limit = 0; // proximity beacon must not be relayed
    } else if (m.type == cp::BASE_STATUS) {
        cp::BaseStatus s{logic.faults(), logic.battMv()};
        n = base::encode(buf, cp::BASE_STATUS, seq++, &s, sizeof(s));
    } else if (m.type == cp::GPS_ON) {
        cp::GpsOn g{m.arg};
        n = base::encode(buf, cp::GPS_ON, seq++, &g, sizeof(g));
    } else {
        n = base::encode(buf, m.type, seq++);
    }
    bool mustSave;
    uint32_t reserve = 0, ctr = tx.take(mustSave, reserve);
    if (mustSave && !collar_auth::saveU32(TX_CTR_PATH, reserve)) {
        LOG_ERROR("DogBase: can't save the message counter: not sending");
        tx.begin(ctr); // retry the reservation next time
        service->releaseToPool(p);
        return;
    }
    n = collar_auth::sign(authKey, nodeDB->getNodeNum(), buf, n, ctr);
    p->to = NODENUM_BROADCAST;
    p->channel = 0; // private PSK channel
    p->want_ack = false;
    p->priority = m.priority ? meshtastic_MeshPacket_Priority_ALERT : meshtastic_MeshPacket_Priority_BACKGROUND;
    p->decoded.payload.size = n;
    memcpy(p->decoded.payload.bytes, buf, n);
    LOG_DEBUG("DogBase: send type 0x%02x len %u", m.type, (unsigned)n);
    sentIds[sentIdx++ % 4] = p->id;
    service->sendToMesh(p);
}

ProcessMessage BaseControllerModule::handleReceived(const meshtastic_MeshPacket &mp)
{
    const auto &pl = mp.decoded.payload;
    if (!keyOk || pl.size < base::HEADER_LEN)
        return ProcessMessage::CONTINUE;
    uint8_t type = pl.bytes[0];

    // From the collar: must be signed and newer than anything accepted before.
    if (mp.from == (uint32_t)DOG_COLLAR_NODE) {
        uint32_t ctr;
        int n = collar_auth::verify(authKey, mp.from, pl.bytes, pl.size, ctr);
        bool mustSave;
        if (n < 0 || !rxCollar.accept(ctr, type == cp::ALERT, mustSave)) {
            LOG_WARN("DogBase: rejected frame 0x%02x from the collar (bad signature or replay)", type);
            return ProcessMessage::CONTINUE;
        }
        if (mustSave && !collar_auth::saveU32(RX_CTR_PATH, ctr))
            LOG_WARN("DogBase: can't save the collar counter");
        uint32_t now = millis();
        logic.onCollarHeard(now);
        if (type == cp::ALERT && n >= (int)(base::HEADER_LEN + sizeof(cp::Alert))) {
            uint8_t code = pl.bytes[base::HEADER_LEN];
            LOG_WARN("DogBase: collar ALERT code %u", code);
            logic.onCollarAlert(code, now);
        }
        const uint8_t *body = pl.bytes + base::HEADER_LEN;
        if (type == cp::POSITION && n >= (int)(base::HEADER_LEN + sizeof(cp::Position)))
            logic.onCollarFlags(((const cp::Position *)body)->flags, now); // packed: any alignment is fine
        else if (type == cp::HEARTBEAT && n >= (int)(base::HEADER_LEN + sizeof(cp::Heartbeat)))
            logic.onCollarFlags(((const cp::Heartbeat *)body)->flags, now);
        return ProcessMessage::CONTINUE; // let the phone app see it too
    }

    // GPS_ON / GPS_OFF: only from the phone connected to this base (Bluetooth/USB), never over the air.
    bool local = (mp.from == 0 || mp.from == nodeDB->getNodeNum()) && !mp.via_mqtt &&
                 (mp.transport_mechanism == meshtastic_MeshPacket_TransportMechanism_TRANSPORT_INTERNAL ||
                  mp.transport_mechanism == meshtastic_MeshPacket_TransportMechanism_TRANSPORT_API);
    bool ours = false;
    for (uint32_t id : sentIds)
        ours |= id && id == mp.id;
    bool gpsOn = pl.size >= base::HEADER_LEN + sizeof(cp::GpsOn) && type == cp::GPS_ON; // truncated GPS_ON is dropped
    bool gpsOff = type == cp::GPS_OFF;
    if (!(gpsOn || gpsOff) || ours)
        return ProcessMessage::CONTINUE;
    if (!local) {
        LOG_WARN("DogBase: ignored GPS command 0x%02x from 0x%08x: not from the local phone", type, mp.from);
        return ProcessMessage::CONTINUE;
    }
    const uint8_t *b = pl.bytes + base::HEADER_LEN;
    uint16_t arg = gpsOn ? (uint16_t)(b[0] | b[1] << 8) : 0;
    LOG_INFO("DogBase: relaying 0x%02x to the collar after the next beacons", type);
    logic.onCollarCommand(type, arg);
    return ProcessMessage::CONTINUE;
}
