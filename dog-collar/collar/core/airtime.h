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
    uint32_t minute(uint32_t nowMs); // minutes since start, keeps counting across the millis() wrap (~49.7 days)
    uint64_t elapsedMs_ = 0;
    uint32_t lastNowMs_ = 0;
    bool started_ = false;
    // One-minute buckets kept for 61 minutes: airtime counts for 60-61 min, never less than the legal hour.
    static constexpr uint8_t BUCKETS = 61;
    uint32_t bucket_[BUCKETS] = {};
    uint32_t bucketMinute_[BUCKETS] = {};
    uint32_t budget_;
};
