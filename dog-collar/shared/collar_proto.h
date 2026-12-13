// Shared radio protocol between the base (Heltec V3) and the collar (Heltec T114).
// Owner: collar thread (branch claude/project-thread-ipq8u7). This is the base
// branch's copy of the agreed layout; diff the two before merging.
//
// Transport: Meshtastic PRIVATE_APP port (256) on the private PSK channel 0.
// Frame: byte0 = MsgType, byte1 = seq (u8, wraps), then packed little-endian payload.
#pragma once
#include <stdint.h>
#include <string.h>

namespace collar_proto
{

constexpr uint32_t PORTNUM = 256; // meshtastic_PortNum_PRIVATE_APP

enum MsgType : uint8_t {
    BEACON = 0x01,      // base -> collar, every 60 s. Payload: optional u8 gate_open_mask (len 0 or 1 valid)
    GPS_ON = 0x10,      // {u16 timeout_min, 0 = until GPS_OFF}
    GPS_OFF = 0x11,     // no payload
    GPS_WAKE = 0x12,    // base -> collar on any gate opening, no payload
    GATE_CLOSED = 0x13, // base -> collar when ALL gates are closed, no payload
    POSITION = 0x20,    // collar -> all, Position (12 bytes)
    ALERT = 0x21,       // collar -> all, {u8 code, Position} (13 bytes)
    BASE_STATUS = 0x30, // base -> all, {u16 fault_mask, u16 batt_mv}
};

enum AlertCode : uint8_t {
    ALERT_OUTSIDE_OUTER = 1,
    ALERT_INSIDE_HOUSE = 2,
    ALERT_GPS_FAULT = 3,
    ALERT_BATTERY_LOW = 4,
};

enum PositionFlags : uint8_t {
    POS_OUTSIDE_OUTER = 1 << 0,
    POS_INSIDE_HOUSE = 1 << 1,
    POS_GPS_FAULT = 1 << 2,
};

#pragma pack(push, 1)
struct Position {
    int32_t lat_e7;
    int32_t lon_e7;
    uint8_t hdop_x10;
    uint8_t sats;
    uint8_t batt_pct;
    uint8_t flags;
};
struct Alert {
    uint8_t code;
    Position pos;
};
struct BaseStatus {
    uint16_t fault_mask;
    uint16_t batt_mv;
};
#pragma pack(pop)
static_assert(sizeof(Position) == 12, "Position must be 12 bytes");
static_assert(sizeof(Alert) == 13, "Alert must be 13 bytes");
static_assert(sizeof(BaseStatus) == 4, "BaseStatus must be 4 bytes");

constexpr size_t HEADER_LEN = 2;
constexpr size_t MAX_FRAME = HEADER_LEN + sizeof(Alert);

// Writes header + payload into out (at least MAX_FRAME bytes). Returns frame length.
// Both nodes are little-endian (ESP32-S3, nRF52840), so memcpy of packed structs is the wire format.
inline size_t encode(uint8_t *out, MsgType type, uint8_t seq, const void *payload = nullptr, size_t len = 0)
{
    out[0] = type;
    out[1] = seq;
    if (len)
        memcpy(out + HEADER_LEN, payload, len);
    return HEADER_LEN + len;
}

} // namespace collar_proto
