#include "airtime.h"
#include <math.h>

uint32_t loraTimeOnAirMs(uint8_t pl, uint8_t sf, uint32_t bwHz, uint8_t preamble)
{
    const double tsym = (double)(1UL << sf) / bwHz * 1000.0;
    const int de = tsym > 16.0 ? 1 : 0; // low data-rate optimise
    const int cr = 1;                   // 4/5
    double num = 8.0 * pl - 4.0 * sf + 28 + 16; // CRC on, explicit header
    double sym = ceil(num / (4.0 * (sf - 2 * de)));
    double payloadSyms = 8 + (sym > 0 ? sym * (cr + 4) : 0);
    return (uint32_t)ceil((preamble + 4.25 + payloadSyms) * tsym);
}

uint32_t AirtimeLimiter::minute(uint32_t now)
{
    if (started_)
        elapsedMs_ += (uint32_t)(now - lastNowMs_); // unsigned difference is right across the wrap
    else
        elapsedMs_ = now;
    started_ = true;
    lastNowMs_ = now;
    return (uint32_t)(elapsedMs_ / 60000);
}

uint32_t AirtimeLimiter::usedMs(uint32_t now)
{
    uint32_t minute = this->minute(now), sum = 0;
    for (uint8_t i = 0; i < BUCKETS; i++)
        if (minute - bucketMinute_[i] < BUCKETS)
            sum += bucket_[i];
    return sum;
}

bool AirtimeLimiter::canSend(uint32_t now, uint32_t airMs) { return usedMs(now) + airMs <= budget_; }

void AirtimeLimiter::record(uint32_t now, uint32_t airMs)
{
    uint32_t minute = this->minute(now);
    uint8_t i = minute % BUCKETS;
    if (bucketMinute_[i] != minute) {
        bucketMinute_[i] = minute;
        bucket_[i] = 0;
    }
    bucket_[i] += airMs;
}
