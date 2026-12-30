#include "rx_window.h"
#include "config.h"

using namespace collar_cfg;

bool RxWindow::listen(uint32_t now) const
{
    if (!synced_)
        return true; // never heard the base: listen until we do
    uint32_t e = now - last_;
    uint32_t k = (e + BEACON_PERIOD_MS / 2) / BEACON_PERIOD_MS; // index of the nearest expected beacon
    if (k == 0)
        return e < RX_TAIL_MS; // just after a beacon: a relayed command follows it
    if (k > MISSED_BEACONS_TO_WAKE)
        return true; // lost sync: listen full time until the next beacon
    int32_t d = (int32_t)(e - k * BEACON_PERIOD_MS);
    int32_t w = (int32_t)(RX_LEAD_MS * k); // drift and jitter grow with each missed beacon
    return d >= -w && d <= w + (int32_t)RX_TAIL_MS;
}
