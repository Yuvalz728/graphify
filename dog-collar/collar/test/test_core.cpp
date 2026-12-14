// Host tests for the collar core logic: g++ -std=c++17 test_core.cpp ../core/*.cpp && ./a.out
#include "../../shared/collar_proto.h"
#include "../core/airtime.h"
#include "../core/collar_fsm.h"
#include "../core/config.h"
#include "../core/rx_window.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int fails = 0;
#define CHECK(c)                                                                                                         \
    do {                                                                                                                 \
        if (!(c)) {                                                                                                      \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);                                                          \
            fails++;                                                                                                     \
        }                                                                                                                \
    } while (0)

// ~100 m x 100 m square farm near 32N, house 20 m square in the middle
static const double LAT0 = 32.0, LON0 = 35.0;
static const double DLAT = 1.0 / 111320.0, DLON = 1.0 / (111320.0 * cos(LAT0 * M_PI / 180));
static LatLon at(double eastM, double northM) { return {LAT0 + northM * DLAT, LON0 + eastM * DLON}; }
static const LatLon OUTER[] = {at(0, 0), at(100, 0), at(100, 100), at(0, 100)};
static const LatLon HOUSE[] = {at(40, 40), at(60, 40), at(60, 60), at(40, 60)};
static GpsFix fixAt(double e, double n) { return {at(e, n), 1.0f, 8}; }

static void testGeofence()
{
    CHECK(fabs(polygonSignedDistanceM(OUTER, 4, at(50, 50)) - 50) < 0.5);
    CHECK(fabs(polygonSignedDistanceM(OUTER, 4, at(110, 50)) + 10) < 0.5);
    GeofenceZone z;
    z.setPolygon(OUTER, 4);
    CHECK(z.update(at(50, 50), 5));
    CHECK(z.update(at(103, 50), 5));  // 3 m outside: still inside (hysteresis)
    CHECK(!z.update(at(106, 50), 5)); // 6 m outside: flips
    CHECK(!z.update(at(97, 50), 5));  // 3 m inside: still outside
    CHECK(z.update(at(94, 50), 5));
}

static void testAirtime()
{
    uint32_t t = loraTimeOnAirMs(16);
    CHECK(t > 150 && t < 260); // SF9/125k, 16-byte frame + preamble 16
    AirtimeLimiter a(36000);
    uint32_t now = 0;
    int sent = 0;
    while (a.canSend(now, 1000)) {
        a.record(now, 1000);
        sent++;
        now += 1000;
    }
    CHECK(sent == 36);
    CHECK(!a.canSend(now + 30 * 60000, 1000)); // still within the hour
    CHECK(a.canSend(now + 61 * 60000, 1000));  // window rolled
    AirtimeLimiter b(36000);
    b.record(59000, 36000);                     // sent at 0:59
    CHECK(!b.canSend(60 * 60000, 1000));        // 59 min 1 s later: still inside the hour
    CHECK(b.canSend(61 * 60000, 1000));
    AirtimeLimiter c(36000);
    uint32_t w = 0xFFFFFFFFu - 30000; // 30 s before millis() wraps
    c.record(w, 36000);
    CHECK(!c.canSend(w + 10 * 60000, 1000)); // 10 min later, past the wrap: still counted
    CHECK(c.canSend(w + 62 * 60000, 1000));
}

static void beacon(CollarFsm &f, uint32_t &now, int n, int16_t rssi = -80)
{
    for (int i = 0; i < n; i++) {
        now += collar_cfg::BEACON_PERIOD_MS;
        f.tick(now);
        f.onBeacon(now, rssi);
    }
}

static CollarFsm makeFsm(uint32_t now)
{
    CollarFsm f;
    f.setZones(OUTER, 4, HOUSE, 4);
    f.begin(now);
    return f;
}

static void testLostBaseWakeAndReturn()
{
    uint32_t now = 1000;
    CollarFsm f = makeFsm(now);
    beacon(f, now, 3);
    CHECK(f.state() == CollarState::IDLE);
    for (int s = 0; s < 3 * 70; s++) // 3.5 min of silence, ticking each second
        f.tick(now += 1000);
    CHECK(f.state() == CollarState::TRACKING && (f.wakeReasons() & WAKE_LOST_BASE) && f.out.gpsPower);
    f.onFix(now, fixAt(120, 50)); // 20 m outside
    CHECK((f.out.sendAlerts & 1 << collar_proto::ALERT_OUTSIDE_OUTER) && f.out.buzz && f.out.sendPosition);
    f.out = CollarOutputs{true};
    // streaming every 60 s
    f.tick(now += 60000);
    CHECK(f.out.sendPosition);
    f.out.sendPosition = false;
    // back inside, beacons return: needs 5 steady beacons
    f.onFix(now, fixAt(50, 20));
    beacon(f, now, 4);
    CHECK(f.state() == CollarState::TRACKING);
    beacon(f, now, 1);
    CHECK(f.state() == CollarState::IDLE && !f.out.gpsPower);
}

static void testLowRssiWake()
{
    uint32_t now = 0;
    CollarFsm f = makeFsm(now);
    beacon(f, now, 2, -115);
    CHECK(f.state() == CollarState::IDLE);
    beacon(f, now, 1, -115);
    CHECK(f.state() == CollarState::TRACKING);
}

static void testGpsOnTimeoutAndOff()
{
    uint32_t now = 0;
    CollarFsm f = makeFsm(now);
    f.onGpsOn(now, 2);
    f.onFix(now, fixAt(50, 20));
    beacon(f, now, 1); // 1 min
    CHECK(f.state() == CollarState::TRACKING);
    beacon(f, now, 5); // past 2 min timeout and 5 steady beacons
    CHECK(f.state() == CollarState::IDLE);

    f.onGpsOn(now, 0); // no timeout
    f.onFix(now, fixAt(50, 20));
    beacon(f, now, 10);
    CHECK(f.state() == CollarState::TRACKING);
    f.onGpsOff();
    f.tick(now += 1000);
    CHECK(f.state() == CollarState::IDLE);
}

static void testGateHold()
{
    uint32_t now = 0;
    CollarFsm f = makeFsm(now);
    f.onGpsWake(now);
    f.onFix(now, fixAt(50, 20));
    beacon(f, now, 6);
    CHECK(f.state() == CollarState::TRACKING); // gate still open
    f.onGateClosed(now);
    beacon(f, now, 1); // 1 min in range after close
    CHECK(f.state() == CollarState::TRACKING);
    beacon(f, now, 1); // 2 min
    CHECK(f.state() == CollarState::IDLE);
}

static void testGpsOffDoesNotCancelLostBase()
{
    uint32_t now = 0;
    CollarFsm f = makeFsm(now);
    f.onGpsOn(now, 0);
    for (int s = 0; s < 4 * 60; s++)
        f.tick(now += 1000);
    f.onGpsOff();
    f.tick(now += 1000);
    CHECK(f.state() == CollarState::TRACKING && (f.wakeReasons() & WAKE_LOST_BASE));
}

static void testBadFixIgnoredAndFault()
{
    uint32_t now = 0;
    CollarFsm f = makeFsm(now);
    f.onGpsOn(now, 0);
    f.onFix(now, {at(200, 200), 3.0f, 8}); // HDOP too high
    f.onFix(now, {at(200, 200), 1.0f, 4}); // too few sats
    CHECK(!f.hasGoodFix() && !f.outsideOuter());
    for (int s = 0; s < 5 * 60; s++)
        f.tick(now += 1000);
    CHECK(f.gpsFault() && (f.out.sendAlerts & 1 << collar_proto::ALERT_GPS_FAULT));
}

static void testHouseAndLowBattStream()
{
    uint32_t now = 0;
    CollarFsm f = makeFsm(now);
    f.onGpsOn(now, 0);
    f.onFix(now, fixAt(50, 50));
    CHECK((f.out.sendAlerts & 1 << collar_proto::ALERT_INSIDE_HOUSE) && f.out.buzz);
    f.out = CollarOutputs{true};
    f.onBattery(25);
    CHECK((f.out.sendAlerts & 1 << collar_proto::ALERT_BATTERY_LOW));
    f.out = CollarOutputs{true};
    f.tick(now += 60000);
    CHECK(!f.out.sendPosition); // low battery: 15 min period
    f.tick(now += 14 * 60000);
    CHECK(f.out.sendPosition);
}

static void testBeaconGateMask()
{
    uint32_t now = 0;
    CollarFsm f = makeFsm(now);
    now += 60000;
    f.onBeacon(now, -80, 0x02); // gate 2 open, GPS_WAKE packet was lost
    CHECK(f.state() == CollarState::TRACKING && (f.wakeReasons() & WAKE_GATE));
    f.onFix(now, fixAt(50, 20));
    for (int i = 0; i < 6; i++) {
        now += 60000;
        f.tick(now);
        f.onBeacon(now, -80, 0x02);
    }
    CHECK(f.state() == CollarState::TRACKING);
    for (int i = 0; i < 2; i++) { // GATE_CLOSED lost, mask says closed
        now += 60000;
        f.tick(now);
        f.onBeacon(now, -80, 0);
    }
    CHECK(f.state() == CollarState::TRACKING); // only 1 min in range since close
    now += 60000;
    f.tick(now);
    f.onBeacon(now, -80, 0);
    CHECK(f.state() == CollarState::IDLE);
}

static void testRxWindow()
{
    using namespace collar_cfg;
    const uint32_t P = BEACON_PERIOD_MS, T0 = 1000000;
    RxWindow w;
    CHECK(w.listen(T0));                     // not synced: always on
    w.onBeacon(T0);
    CHECK(w.listen(T0 + RX_TAIL_MS - 1));    // command right after the beacon
    CHECK(!w.listen(T0 + RX_TAIL_MS + 10));  // then asleep
    CHECK(!w.listen(T0 + P / 2));
    CHECK(!w.listen(T0 + P - RX_LEAD_MS - 10));
    CHECK(w.listen(T0 + P - RX_LEAD_MS + 10)); // opens early for the next beacon
    CHECK(w.listen(T0 + P + RX_LEAD_MS + RX_TAIL_MS - 10));
    CHECK(!w.listen(T0 + P + RX_LEAD_MS + RX_TAIL_MS + 10));
    CHECK(w.listen(T0 + 2 * P - 2 * RX_LEAD_MS + 10)); // one beacon missed: window is twice as wide
    CHECK(!w.listen(T0 + 2 * P - 2 * RX_LEAD_MS - 10));
    CHECK(w.listen(T0 + (MISSED_BEACONS_TO_WAKE + 1) * P + P / 3)); // lost sync: always on
    w.onBeacon(T0 + 5 * P);
    CHECK(!w.listen(T0 + 5 * P + P / 2)); // resynced
    uint32_t wrap = 0xFFFFFFFFu - 1000;   // millis() wrap
    w.onBeacon(wrap);
    CHECK(!w.listen(wrap + P / 2));
    CHECK(w.listen(wrap + P));
    // Idle radio-on share, for the battery estimate
    w.onBeacon(T0);
    uint32_t on = 0;
    for (uint32_t t = T0; t < T0 + 10 * P; t += 100) {
        if ((t - T0) % P == 0)
            w.onBeacon(t); // base beacons on time
        on += w.listen(t);
    }
    CHECK(on * 9 <= 10 * P / 100); // radio on at most ~11% of the time (was 100%)
}

static void testLongGpsOnTimeout()
{
    CollarFsm f;
    f.setZones(OUTER, 4, HOUSE, 4);
    f.begin(0);
    f.onGpsOn(1000, 60000); // ~41 days: capped, must not wrap and expire at once
    f.tick(2000);
    CHECK(f.state() == CollarState::TRACKING && (f.wakeReasons() & WAKE_GPS_ON));
}

int main()
{
    testLongGpsOnTimeout();
    testRxWindow();
    testBeaconGateMask();
    testGeofence();
    testAirtime();
    testLostBaseWakeAndReturn();
    testLowRssiWake();
    testGpsOnTimeoutAndOff();
    testGateHold();
    testGpsOffDoesNotCancelLostBase();
    testBadFixIgnoredAndFault();
    testHouseAndLowBattStream();
    printf(fails ? "%d FAILED\n" : "all tests passed\n", fails);
    return fails ? 1 : 0;
}
