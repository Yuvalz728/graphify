// Dog collar <-> base wire protocol. Shared by dog-collar/base and dog-collar/collar.
// Carried in Meshtastic packets on port PRIVATE_APP (256), private PSK channel.
// Layout: byte0 = MsgType, byte1 = seq (wraps), then payload, little-endian, packed,
// then the collar_auth trailer (u32 counter + 8-byte HMAC tag) on every frame.
#pragma once
#include <stdint.h>

namespace collar_proto {

constexpr uint16_t PORTNUM = 256; // meshtastic_PortNum_PRIVATE_APP
constexpr uint8_t AUTH_TRAILER_LEN = 12; // collar_auth::TRAILER_LEN

enum MsgType : uint8_t {
    BEACON = 0x01,      // base -> collar, every 60 s. No payload (a trailing byte is ignored). RSSI is measured by the receiver.
    GPS_ON = 0x10,      // -> collar. Payload: u16 timeout_min (0 = until GPS_OFF)
    GPS_OFF = 0x11,     // -> collar. No payload. Clears the GPS_ON lock only.
    // 0x12, 0x13 retired (gate sensors dropped 2026-12-18): don't reuse.
    POSITION = 0x20,    // collar -> all. Payload: Position
    ALERT = 0x21,       // collar -> all. Payload: Alert
    HEARTBEAT = 0x22,   // collar -> base after 65 s without other traffic. Payload: Heartbeat
    BASE_STATUS = 0x30, // base -> all. Payload: BaseStatus. The collar ignores it.
};

enum AlertCode : uint8_t {
    ALERT_OUTSIDE_OUTER = 1, // left the outer perimeter polygon
    // 2 retired (house zone dropped 2026-12-22, Dogtrace's inner loop covers it): don't reuse.
    ALERT_GPS_FAULT = 3,     // no NMEA / no fix within timeout
    ALERT_BATTERY_LOW = 4,
    ALERT_LEFT = 5, // spot check: 2 GPS fixes in a row >= 30 m outside the outer polygon. Treated as a breach.
};

enum PositionFlags : uint8_t {
    POS_OUTSIDE_OUTER = 1 << 0,
    // 1 << 1 retired (house zone)
    POS_GPS_FAULT = 1 << 2,
};

#pragma pack(push, 1)
struct Header {
    uint8_t type;
    uint8_t seq;
};
struct GpsOn {
    uint16_t timeout_min;
};
struct Position {
    int32_t lat_e7;
    int32_t lon_e7;
    uint8_t hdop_x10;
    uint8_t sats;
    uint8_t batt_pct;
    uint8_t flags; // PositionFlags
};
struct Heartbeat {
    uint8_t batt_pct;
    uint8_t flags; // PositionFlags
};
struct Alert {
    uint8_t code; // AlertCode
    Position pos;
};
struct BaseStatus {
    uint16_t fault_mask;
    uint16_t batt_mv;
};
#pragma pack(pop)

static_assert(sizeof(Position) == 12, "wire size");
static_assert(sizeof(Heartbeat) == 2, "wire size");
static_assert(sizeof(Alert) == 13, "wire size");
static_assert(sizeof(BaseStatus) == 4, "wire size");

} // namespace collar_proto
