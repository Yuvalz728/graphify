// When the collar's LoRa receiver must be on while IDLE, so the radio can sleep between base beacons.
// No I/O: the module asks listen(now) every tick and sleeps or wakes the radio to match.
#pragma once
#include <stdint.h>

class RxWindow
{
  public:
    void onBeacon(uint32_t now) // a direct beacon from the base: resync
    {
        last_ = now;
        synced_ = true;
    }
    bool listen(uint32_t now) const;

  private:
    uint32_t last_ = 0;
    bool synced_ = false;
};
