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
    BEACON = 0x01,      // base -> collar, every 60 s. Optional payload: u8 gate_open_mask (bit n = gate n open).
                        // Length 0 or 1 is valid. RSSI is measured by the receiver.
    GPS_ON = 0x10,      // -> collar. Payload: u16 timeout_min (0 = until GPS_OFF)
    GPS_OFF = 0x11,     // -> collar. No payload. Clears the GPS_ON lock only.
    GPS_WAKE = 0x12,    // base -> collar on gate open. No payload.
    GATE_CLOSED = 0x13, // base -> collar when all gates are closed again. No payload.
    POSITION = 0x20,    // collar -> all. Payload: Position
    ALERT = 0x21,       // collar -> all. Payload: Alert
    HEARTBEAT = 0x22,   // collar -> base every 10 min without other traffic. Payload: u8 batt_pct
    BASE_STATUS = 0x30, // base -> all. Payload: BaseStatus. The collar ignores it.
};

enum AlertCode : uint8_t {
    ALERT_OUTSIDE_OUTER = 1, // left the outer perimeter polygon
    ALERT_INSIDE_HOUSE = 2,  // entered the house exclusion polygon
    ALERT_GPS_FAULT = 3,     // no NMEA / no fix within timeout
    ALERT_BATTERY_LOW = 4,
};

enum PositionFlags : uint8_t {
    POS_OUTSIDE_OUTER = 1 << 0,
    POS_INSIDE_HOUSE = 1 << 1,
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
static_assert(sizeof(Alert) == 13, "wire size");
static_assert(sizeof(BaseStatus) == 4, "wire size");

} // namespace collar_proto
