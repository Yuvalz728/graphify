#pragma once
#include <stdint.h>
namespace meshtastic { struct PowerStatus { bool getHasBattery() const { return true; } uint8_t getBatteryChargePercent() const { return 80; } }; }
extern meshtastic::PowerStatus *powerStatus;
