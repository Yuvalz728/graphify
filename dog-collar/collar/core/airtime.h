// Rolling 1-hour LoRa airtime limiter (Israel 1% duty cycle). Host-testable.
#pragma once
#include <stdint.h>

// LoRa time on air in ms for explicit header, CRC on, CR 4/5.
uint32_t loraTimeOnAirMs(uint8_t payloadBytes, uint8_t sf = 9, uint32_t bwHz = 125000, uint8_t preambleSyms = 16);

class AirtimeLimiter
{
  public:
    explicit AirtimeLimiter(uint32_t budgetMsPerHour) : budget_(budgetMsPerHour) {}
    bool canSend(uint32_t nowMs, uint32_t airMs);
    void record(uint32_t nowMs, uint32_t airMs);
    uint32_t usedMs(uint32_t nowMs);

  private:
    // shortcut: 60 one-minute buckets, so a send can be up to 1 min "older" than real; fine for a 1 h window.
    static constexpr uint8_t BUCKETS = 60;
    uint32_t bucket_[BUCKETS] = {};
    uint32_t bucketMinute_[BUCKETS] = {};
    uint32_t budget_;
};
