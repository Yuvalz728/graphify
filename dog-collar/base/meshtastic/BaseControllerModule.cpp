#include "BaseControllerModule.h"
#include "../core/frame.h"
#include "MeshRadio.h"
#include "MeshService.h"
#include "airtime.h"
#include "base_pins.h"
#include "configuration.h"
#include "main.h"
#include <Wire.h>

namespace cp = collar_proto;

BaseControllerModule *baseControllerModule;

static const uint8_t gatePins[] = DOG_GATE_PINS;
static_assert(sizeof(gatePins) == DOG_GATE_COUNT, "DOG_GATE_PINS and DOG_GATE_COUNT disagree");

constexpr uint32_t POLL_MS = 50;
constexpr uint32_t INA_PERIOD_MS = 1000;
constexpr float ROUTINE_SHARE = 0.6f; // beacons/heartbeats stop at 60% of the duty cycle, alerts get the rest

static base::Config makeConfig()
{
    base::Config c;
    c.numGates = DOG_GATE_COUNT;
    return c;
}

BaseControllerModule::BaseControllerModule()
    : SinglePortModule("dogbase", meshtastic_PortNum_PRIVATE_APP), OSThread("DogBase"), logic(makeConfig())
{
    // Drive relays to their safe state as early as possible: transmitter relay de-energised = transmitter ON.
    for (uint8_t pin : {DOG_TX_RELAY_PIN, DOG_SIREN_RELAY_PIN, DOG_NVR_RELAY_PIN}) {
        digitalWrite(pin, LOW);
        pinMode(pin, OUTPUT);
    }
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
        for (uint8_t pin : gatePins)
            pinMode(pin, INPUT_PULLUP);
        pinMode(DOG_FENCE_POWER_PIN, INPUT_PULLUP);
        pinMode(DOG_WIRE_BREAK_PIN, INPUT_PULLUP);
        LOG_INFO("DogBase: init, %d gates", DOG_GATE_COUNT);
    }

    if (now - lastInaRead >= INA_PERIOD_MS) {
        lastInaRead = now;
        inaOk = readIna219BusMv(inaMv);
        if (!inaOk)
            LOG_WARN("DogBase: INA219 read failed");
    }

    base::Inputs in;
    for (uint8_t i = 0; i < DOG_GATE_COUNT; i++)
        if (digitalRead(gatePins[i]) == HIGH)
            in.gateOpenRaw |= 1 << i;
    in.fencePowerLostRaw = digitalRead(DOG_FENCE_POWER_PIN) == HIGH; // opto off = no power
    in.wireBreakRaw = digitalRead(DOG_WIRE_BREAK_PIN) == LOW;
    in.inaOk = inaOk;
    in.battMv = inaMv;

    uint16_t before = logic.faults();
    base::Outputs out = logic.tick(in, now);
    if (logic.faults() != before)
        LOG_INFO("DogBase: faults 0x%04x -> 0x%04x", before, logic.faults());

    digitalWrite(DOG_TX_RELAY_PIN, out.txRelayCoil ? HIGH : LOW);
    digitalWrite(DOG_SIREN_RELAY_PIN, out.siren ? HIGH : LOW);
    digitalWrite(DOG_NVR_RELAY_PIN, out.nvr ? HIGH : LOW);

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
    meshtastic_MeshPacket *p = allocDataPacket();
    if (!p) {
        LOG_ERROR("DogBase: no packet buffer, dropped type 0x%02x", m.type);
        return;
    }
    uint8_t buf[base::MAX_FRAME];
    size_t n;
    if (m.type == cp::BEACON) {
        uint8_t mask = logic.gateMask();
        n = base::encode(buf, cp::BEACON, seq++, &mask, 1);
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
    if (pl.size >= base::HEADER_LEN + sizeof(cp::Alert) && pl.bytes[0] == cp::ALERT) {
        uint8_t code = pl.bytes[base::HEADER_LEN];
        LOG_WARN("DogBase: collar ALERT code %u from 0x%08x", code, mp.from);
        logic.onCollarAlert(code, millis());
    }
    bool ours = false;
    for (uint32_t id : sentIds)
        ours |= id && id == mp.id;
    bool gpsOn = pl.size >= base::HEADER_LEN + sizeof(cp::GpsOn) && pl.bytes[0] == cp::GPS_ON; // truncated GPS_ON is dropped
    bool gpsOff = pl.size >= base::HEADER_LEN && pl.bytes[0] == cp::GPS_OFF;
    if (!ours && (gpsOn || gpsOff)) {
        const uint8_t *b = pl.bytes + base::HEADER_LEN;
        uint16_t arg = gpsOn ? (uint16_t)(b[0] | b[1] << 8) : 0;
        LOG_INFO("DogBase: relaying 0x%02x to the collar after the next beacons", pl.bytes[0]);
        logic.onCollarCommand(pl.bytes[0], arg);
    }
    return ProcessMessage::CONTINUE; // let the phone app see it too
}
