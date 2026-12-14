// Collar wake/track state machine. No I/O: the Meshtastic module feeds events and reads outputs.
// HARD RULE: this firmware has no shock output. Alerts are LoRa messages, beep and vibration only.
#pragma once
#include "geofence.h"
#include <stdint.h>

enum class CollarState : uint8_t { IDLE, TRACKING };

// Why GPS is on. Several can be active at once.
enum WakeReason : uint8_t {
    WAKE_GPS_ON = 1 << 0,    // GPS_ON command lock
    WAKE_GATE = 1 << 1,      // GPS_WAKE from base (gate open)
    WAKE_LOST_BASE = 1 << 2, // missed beacons / weak RSSI
};

struct GpsFix {
    LatLon pos;
    float hdop;
    uint8_t sats;
};

// What the module should do after each call. Flags are one-shot: the module clears them after acting.
struct CollarOutputs {
    bool gpsPower = false;
    bool sendPosition = false;
    uint8_t sendAlerts = 0; // bit (1 << code) per collar_proto::AlertCode; several can be raised at once
    bool buzz = false;     // start one local beep + vibration pattern
};

class CollarFsm
{
  public:
    void setZones(const LatLon *outer, uint8_t nOuter, const LatLon *house, uint8_t nHouse);
    void begin(uint32_t now);

    // events
    // gateMask: -1 = beacon had no gate byte, else bit n = gate n open
    void onBeacon(uint32_t now, int16_t rssi, int16_t gateMask = -1);
    void onGpsOn(uint32_t now, uint16_t timeoutMin);
    void onGpsOff();
    void onGpsWake(uint32_t now);
    void onGateClosed(uint32_t now);
    void onFix(uint32_t now, const GpsFix &fix); // any fix; quality is checked here
    void onBattery(uint8_t pct);

    // call often (e.g. every 1 s); advances timers
    void tick(uint32_t now);

    CollarState state() const { return state_; }
    uint8_t wakeReasons() const { return wake_; }
    bool outsideOuter() const { return outer_.known() && !outer_.inside(); }
    bool insideHouse() const { return house_.known() && house_.inside(); }
    bool gpsFault() const { return gpsFault_; }
    const GpsFix &lastGoodFix() const { return lastFix_; }
    bool hasGoodFix() const { return haveFix_; }
    uint8_t battery() const { return battPct_; }
    CollarOutputs out;

  private:
    void wake(uint32_t now, uint8_t reason);
    void maybeSleep(uint32_t now);
    bool breached() const { return outsideOuter() || insideHouse(); }

    CollarState state_ = CollarState::IDLE;
    uint8_t wake_ = 0;
    GeofenceZone outer_, house_;

    uint32_t lastBeaconMs_ = 0;
    uint8_t missed_ = 0, lowRssi_ = 0, steady_ = 0;

    uint32_t gpsOnUntil_ = 0; // 0 = no timeout
    bool gateClosed_ = false;
    uint32_t gateClosedInRangeSince_ = 0;

    uint32_t trackingSince_ = 0, lastFixMs_ = 0, lastSendMs_ = 0;
    bool haveFix_ = false, gpsFault_ = false, sentFirst_ = false;
    GpsFix lastFix_{};
    uint8_t battPct_ = 100;
    bool lowBattAlerted_ = false;
};
