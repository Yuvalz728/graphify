#include "CollarModule.h"
#include "../../shared/collar_proto.h"
#include "../../shared/auth_config.h"
#include "../../shared/auth_store.h"
#include "../core/config.h"
#include "MeshService.h"
#include "NodeDB.h"
#include "PowerStatus.h"
#include "gps/GPS.h"
#include "main.h"
#include "zones.h"
#ifdef DOG_RX_DUTY
#include "mesh/RadioLibInterface.h"
#endif
#include <Arduino.h>

using namespace collar_proto;

CollarModule *collarModule;

static constexpr uint32_t TICK_MS = 1000;
static constexpr uint32_t HEARTBEAT_MS = 10UL * 60 * 1000; // base flags the collar silent after 30 min
static const char *TX_CTR_PATH = "/prefs/dog_tx.bin";
static const char *RX_CTR_PATH = "/prefs/dog_rx_base.bin";
static constexpr uint32_t BUZZ_STEP_MS = 200;
static constexpr uint8_t BUZZ_STEPS = 6; // on/off x3

CollarModule::CollarModule()
    : SinglePortModule("collar", (meshtastic_PortNum)PORTNUM), concurrency::OSThread("Collar"),
      airtime(collar_cfg::AIRTIME_BUDGET_MS_PER_HOUR)
{
#ifdef DOG_READ_PROTECT
    enableReadProtect();
#endif
    keyOk = collar_auth::parseKey(DOG_AUTH_KEY, authKey);
    if (!keyOk)
        LOG_ERROR("Collar: DOG_AUTH_KEY is not 64 hex chars: radio commands disabled");
    if (COLLAR_BUZZER_PIN >= 0)
        pinMode(COLLAR_BUZZER_PIN, OUTPUT);
    if (COLLAR_VIBE_PIN >= 0)
        pinMode(COLLAR_VIBE_PIN, OUTPUT);
    setAlarmPins(false);
    fsm.setZones(OUTER_POLYGON, sizeof(OUTER_POLYGON) / sizeof(LatLon), HOUSE_POLYGON,
                 sizeof(HOUSE_POLYGON) / sizeof(LatLon));
    fsm.begin(millis());
    if (gps)
        gps->disable(); // GPS power-gated off by default (VEXT on the T114)
}

ProcessMessage CollarModule::handleReceived(const meshtastic_MeshPacket &mp)
{
    const auto &pl = mp.decoded.payload;
    if (mp.from != (uint32_t)DOG_BASE_NODE || !keyOk || !ctrLoaded)
        return ProcessMessage::CONTINUE; // only the base may command the collar
    uint32_t ctr;
    int len = collar_auth::verify(authKey, mp.from, pl.bytes, pl.size, ctr);
    bool mustSave;
    if (len < 0 || !rxBase.accept(ctr, pl.bytes[0] != BEACON && pl.bytes[0] != BASE_STATUS, mustSave)) {
        LOG_WARN("Collar: rejected frame 0x%02x from the base (bad signature or replay)", pl.size ? pl.bytes[0] : 0);
        return ProcessMessage::STOP;
    }
    if (mustSave && !collar_auth::saveU32(RX_CTR_PATH, ctr))
        LOG_WARN("Collar: can't save the base counter");
    uint32_t now = millis();
    const uint8_t *b = pl.bytes + sizeof(Header);
    size_t n = len - sizeof(Header);
    switch (pl.bytes[0]) {
    case BEACON:
        // Only a beacon heard directly over LoRa proves we are near the base.
        if (!mp.has_rx_rssi || mp.via_mqtt || mp.hop_start != mp.hop_limit)
            return ProcessMessage::STOP;
        fsm.onBeacon(now, mp.rx_rssi, n >= 1 ? b[0] : -1);
        rxWin.onBeacon(now);
        break;
    case GPS_ON: {
        if (n < 2)
            return ProcessMessage::STOP; // truncated: don't read it as "on until GPS_OFF"
        uint16_t minutes = (uint16_t)(b[0] | b[1] << 8);
        fsm.onGpsOn(now, minutes);
        break;
    }
    case GPS_OFF:
        fsm.onGpsOff();
        break;
    case GPS_WAKE:
        fsm.onGpsWake(now);
        break;
    case GATE_CLOSED:
        fsm.onGateClosed(now);
        break;
    default:
        return ProcessMessage::CONTINUE; // POSITION/ALERT from others, BASE_STATUS: not ours
    }
    applyOutputs(now);
    return ProcessMessage::STOP;
}

int32_t CollarModule::runOnce()
{
    uint32_t now = millis();
    if (!ctrLoaded) { // the filesystem is up by the first run
        uint32_t v = 0;
        tx.begin(collar_auth::loadU32(TX_CTR_PATH, v) ? v : 0);
        bool have = collar_auth::loadU32(RX_CTR_PATH, v);
        rxBase.begin(have ? v : 0, have);
        ctrLoaded = true;
    }

    if (buzzStep) { // non-blocking beep/vibe pattern; the FSM below keeps running
        setAlarmPins(buzzStep % 2 == 0);
        if (--buzzStep == 0)
            setAlarmPins(false);
    }

    if (powerStatus && powerStatus->getHasBattery())
        fsm.onBattery(powerStatus->getBatteryChargePercent());

    if (fsm.state() != CollarState::TRACKING)
        lastFixTime = localPosition.time; // a fix from an earlier tracking session is stale: only count new ones
    else if (localPosition.time != lastFixTime && localPosition.latitude_i) {
        lastFixTime = localPosition.time;
        GpsFix fix{{localPosition.latitude_i * 1e-7, localPosition.longitude_i * 1e-7},
                   localPosition.HDOP ? localPosition.HDOP / 100.0f : 99.0f, // HDOP is in 1/100; 0 = unknown = reject
                   (uint8_t)localPosition.sats_in_view};
        fsm.onFix(now, fix);
    }
    fsm.tick(now);
    applyOutputs(now);
    if (now - lastTxMs >= HEARTBEAT_MS) {
        uint8_t batt = fsm.battery();
        send(HEARTBEAT, &batt, 1, false); // tells the base we're alive (jamming / flat battery detection)
    }
    updateRadioSleep(now);
    return buzzStep ? BUZZ_STEP_MS : TICK_MS;
}

void CollarModule::applyOutputs(uint32_t now)
{
    CollarOutputs &o = fsm.out;
    if (gps) {
        if (o.gpsPower && !gps->isEnabled())
            gps->enable();
        else if (!o.gpsPower && gps->isEnabled())
            gps->disable();
    }
    if (o.buzz) {
        buzzStep = BUZZ_STEPS;
        o.buzz = false;
        setIntervalFromNow(0);
    }
    pendingAlerts |= o.sendAlerts;
    o.sendAlerts = 0;
    for (uint8_t code = 1; code < 8 && pendingAlerts; code++) { // lowest code first: breaches before warnings
        if (!(pendingAlerts & 1 << code))
            continue;
        Alert a{};
        a.code = code;
        fillPosition(&a.pos);
        uint8_t before = seq;
        send(ALERT, &a, sizeof(a), true);
        if (seq == before)
            break; // no airtime: keep the rest for the next tick
        pendingAlerts &= ~(1 << code);
    }
    if (o.sendPosition) {
        Position p{};
        fillPosition(&p);
        send(POSITION, &p, sizeof(p), false);
        o.sendPosition = false; // a skipped position is not retried: the next period sends a fresh one
    }
    (void)now;
}

void CollarModule::fillPosition(void *out)
{
    Position &p = *(Position *)out;
    const GpsFix &f = fsm.lastGoodFix();
    if (fsm.hasGoodFix()) {
        p.lat_e7 = (int32_t)(f.pos.lat * 1e7);
        p.lon_e7 = (int32_t)(f.pos.lon * 1e7);
        p.hdop_x10 = (uint8_t)(f.hdop * 10);
        p.sats = f.sats;
    }
    p.batt_pct = fsm.battery();
    p.flags = (fsm.outsideOuter() ? POS_OUTSIDE_OUTER : 0) | (fsm.insideHouse() ? POS_INSIDE_HOUSE : 0) |
              (fsm.gpsFault() ? POS_GPS_FAULT : 0);
}

void CollarModule::send(uint8_t type, const void *payload, uint8_t len, bool urgent)
{
    uint32_t now = millis();
    if (!keyOk || !ctrLoaded)
        return;
    // 16 = Meshtastic header, + our header, + payload, + signature trailer, + 4 MIC/padding (approximate)
    uint32_t air = loraTimeOnAirMs(16 + sizeof(Header) + len + collar_auth::TRAILER_LEN + 4);
    if (!airtime.canSend(now, air)) {
        LOG_WARN("Collar: airtime budget full, holding msg 0x%02x", type);
        return;
    }
    meshtastic_MeshPacket *p = allocDataPacket();
    if (!p)
        return;
    bool mustSave;
    uint32_t reserve = 0, ctr = tx.take(mustSave, reserve);
    if (mustSave && !collar_auth::saveU32(TX_CTR_PATH, reserve)) {
        LOG_ERROR("Collar: can't save the message counter: not sending");
        tx.begin(ctr);
        service->releaseToPool(p);
        return;
    }
    p->to = NODENUM_BROADCAST;
    p->channel = 0; // GUESS: the private PSK channel is the primary channel
    p->want_ack = false;
    p->priority = urgent ? meshtastic_MeshPacket_Priority_ALERT : meshtastic_MeshPacket_Priority_DEFAULT;
    p->decoded.payload.bytes[0] = type;
    p->decoded.payload.bytes[1] = seq;
    memcpy(p->decoded.payload.bytes + sizeof(Header), payload, len);
    p->decoded.payload.size =
        collar_auth::sign(authKey, nodeDB->getNodeNum(), p->decoded.payload.bytes, sizeof(Header) + len, ctr);
    service->sendToMesh(p);
    airtime.record(now, air);
    lastTxMs = now;
    seq++;
}

void CollarModule::setAlarmPins(bool on)
{
    if (COLLAR_BUZZER_PIN >= 0)
        digitalWrite(COLLAR_BUZZER_PIN, on ? HIGH : LOW);
    if (COLLAR_VIBE_PIN >= 0)
        digitalWrite(COLLAR_VIBE_PIN, on ? HIGH : LOW);
}

// Battery: the receiver draws ~5 mA, so while IDLE it sleeps except in a short window around each base beacon.
// TRACKING keeps it on, so commands land at once. Off unless built with -DDOG_RX_DUTY.
void CollarModule::updateRadioSleep(uint32_t now)
{
#ifdef DOG_RX_DUTY
    auto *r = static_cast<RadioLibInterface *>(RadioInterface::active);
    if (!r)
        return;
    if (fsm.state() == CollarState::TRACKING || rxWin.listen(now)) {
        if (radioSlept) {
            r->startReceive();
            radioSlept = false;
        }
    } else if (r->canSleep(false)) { // false while sending or mid-packet
        r->sleep(); // repeated every tick: Meshtastic re-arms receive after its own TX
        radioSlept = true;
    }
#else
    (void)now;
#endif
}

#ifdef DOG_READ_PROTECT
#include <nrf.h>
// Locks the nRF52840 debug port (APPROTECT) so the keys can't be read out with a debugger.
// USB/DFU updates keep working. Only a full chip erase over SWD clears it, and that wipes the keys too.
// Older silicon (build codes AAB0-AAF0) can still be glitched by a lab attacker: rotate keys if a collar is lost.
void CollarModule::enableReadProtect()
{
    if (NRF_UICR->APPROTECT == 0x00)
        return;
    LOG_WARN("Collar: enabling APPROTECT and rebooting");
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Wen;
    while (NRF_NVMC->READY == NVMC_READY_READY_Busy)
        ;
    NRF_UICR->APPROTECT = 0x00;
    while (NRF_NVMC->READY == NVMC_READY_READY_Busy)
        ;
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Ren;
    while (NRF_NVMC->READY == NVMC_READY_READY_Busy)
        ;
    NVIC_SystemReset(); // the lock latches at reset
}
#endif
