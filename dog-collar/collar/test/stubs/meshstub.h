// Minimal stand-ins for Meshtastic types, only to compile-check CollarModule.cpp on a host.
// They mirror the field and method names of meshtastic/firmware (checked 2026-12-13); not a simulator.
#pragma once
#include <stdint.h>
#include <string.h>
typedef uint32_t NodeNum;
#define NODENUM_BROADCAST UINT32_MAX
#define LOG_WARN(...) do {} while (0)
#define LOG_ERROR(...) do {} while (0)
typedef enum { meshtastic_PortNum_PRIVATE_APP = 256 } meshtastic_PortNum;
typedef enum { meshtastic_MeshPacket_Priority_DEFAULT = 64, meshtastic_MeshPacket_Priority_ALERT = 110 } meshtastic_MeshPacket_Priority;
struct meshtastic_Data { meshtastic_PortNum portnum; struct { uint16_t size; uint8_t bytes[233]; } payload; };
struct meshtastic_MeshPacket {
    uint32_t from, to; uint8_t channel; meshtastic_Data decoded; uint8_t hop_limit, hop_start;
    bool want_ack; meshtastic_MeshPacket_Priority priority; bool has_rx_rssi; int32_t rx_rssi; bool via_mqtt;
};
struct meshtastic_Position { int32_t latitude_i, longitude_i; uint32_t time, HDOP, sats_in_view; };
