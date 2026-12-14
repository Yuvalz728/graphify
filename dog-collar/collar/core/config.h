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

// Gate pre-wake: stay tracking until gate closed AND in range this long
constexpr uint32_t GATE_CLOSED_IN_RANGE_MS = 2UL * 60 * 1000;

constexpr uint16_t GPS_ON_MAX_MIN = 7 * 24 * 60; // longest GPS_ON timeout: one week

// GPS fix quality
constexpr float MAX_HDOP = 2.5f;
constexpr uint8_t MIN_SATS = 5;
constexpr uint32_t GPS_NO_FIX_FAULT_MS = 5UL * 60 * 1000; // GUESS: L76K cold start is ~30 s; 5 min = fault

// Streaming
constexpr uint32_t STREAM_PERIOD_MS = 60000;
constexpr uint32_t STREAM_PERIOD_LOWBATT_MS = 15UL * 60 * 1000;
constexpr uint8_t LOW_BATT_PCT = 30;

// Geofence
constexpr float HYSTERESIS_M = 5.0f;

// Israel LoRa duty cycle: 1% of a rolling hour = 36 s per node
constexpr uint32_t AIRTIME_BUDGET_MS_PER_HOUR = 36000;

} // namespace collar_cfg
