// Tunables for the collar. Values marked GUESS were never confirmed by the owner.
#pragma once
#include <stdint.h>

namespace collar_cfg {

// Beacon / range (spec: N=3 misses, M=5 steady beacons)
constexpr uint32_t BEACON_PERIOD_MS = 60000;   // GUESS: base agreed 60 s LoRa beacon (spec allows 30-60 s)
constexpr uint32_t BEACON_GRACE_MS = 10000;    // GUESS: jitter allowance before a window counts as missed
constexpr uint8_t MISSED_BEACONS_TO_WAKE = 3;
constexpr int16_t YARD_EDGE_RSSI_DBM = -110;   // GUESS: calibrate at the fence line
constexpr uint8_t LOW_RSSI_BEACONS_TO_WAKE = 3; // GUESS: "RSSI stays below" = 3 consecutive beacons
constexpr uint8_t STEADY_BEACONS_TO_IDLE = 5;

// Radio sleep between beacons while IDLE (build flag DOG_RX_DUTY). Window = LEAD before to LEAD+TAIL after.
constexpr uint32_t RX_LEAD_MS = 1500; // GUESS: base timer jitter + Meshtastic TX delay; widen if beacons are missed
constexpr uint32_t RX_TAIL_MS = 3000; // GUESS: covers the beacon itself plus the command the base relays right after it

// Spot check: while IDLE the collar turns GPS on by itself, so a crossing anywhere along the wire is caught.
// Approved by the owner 2026-12-18: every 3 min, alarm line = fence + 30 m, 2 fixes in a row.
constexpr uint32_t CHECK_PERIOD_MS = 3UL * 60 * 1000;
constexpr uint32_t CHECK_NEAR_PERIOD_MS = 60000;   // next check sooner when the last fix was near the wire
constexpr float CHECK_NEAR_EDGE_M = 20.0f;         // "near" = within this of the wire, either side
constexpr float ALARM_MARGIN_M = 30.0f;            // alarm line = outer polygon + this, in every mode (GPS error is ~8-12 m)
constexpr uint32_t CHECK_FIX_TIMEOUT_MS = 30000;   // GUESS: L76K warm start is a few s, cold ~30 s
constexpr uint32_t CHECK_CONFIRM_GAP_MS = 10000;   // the 2nd fix must be this much later than the 1st
constexpr float CHECK_MAX_HDOP = 5.0f;             // looser than tracking: the 30 m margin absorbs the error
constexpr uint8_t CHECK_MIN_SATS = 4;
constexpr uint8_t CHECK_FAILS_TO_FAULT = 3;        // checks in a row with no fix -> ALERT_GPS_FAULT

constexpr uint16_t GPS_ON_MAX_MIN = 7 * 24 * 60; // longest GPS_ON timeout: one week

// GPS fix quality
constexpr float MAX_FROM_FARM_M = 10000.0f; // farther than LoRa could ever report from: a spoofed fix, treated as no fix
constexpr float MAX_HDOP = 2.5f;
constexpr uint8_t MIN_SATS = 5;
constexpr uint32_t GPS_NO_FIX_FAULT_MS = 5UL * 60 * 1000; // GUESS: L76K cold start is ~30 s; 5 min = fault

// Streaming
constexpr uint32_t STREAM_PERIOD_MS = 60000;
constexpr uint32_t STREAM_PERIOD_LOWBATT_MS = 15UL * 60 * 1000;
constexpr uint8_t LOW_BATT_PCT = 30;

// Geofence
constexpr float REENTER_M = 5.0f; // after leaving, this far inside the wire counts as back

// Israel LoRa duty cycle: 1% of a rolling hour = 36 s per node
constexpr uint32_t AIRTIME_BUDGET_MS_PER_HOUR = 36000;

} // namespace collar_cfg
