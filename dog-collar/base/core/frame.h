// Frame builder for collar_proto (byte0 type, byte1 seq, packed little-endian payload).
#pragma once
#include "../../shared/collar_proto.h"
#include <stddef.h>
#include <string.h>

namespace base
{
constexpr size_t HEADER_LEN = sizeof(collar_proto::Header);
constexpr size_t MAX_FRAME = HEADER_LEN + sizeof(collar_proto::Alert) + collar_proto::AUTH_TRAILER_LEN;

// Both nodes are little-endian (ESP32-S3, nRF52840), so memcpy of packed structs is the wire format.
inline size_t encode(uint8_t *out, uint8_t type, uint8_t seq, const void *payload = nullptr, size_t len = 0)
{
    out[0] = type;
    out[1] = seq;
    if (len)
        memcpy(out + HEADER_LEN, payload, len);
    return HEADER_LEN + len;
}
} // namespace base
