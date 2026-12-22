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

// ~100 m x 100 m square farm near 32N
static const double LAT0 = 32.0, LON0 = 35.0;
static const double DLAT = 1.0 / 111320.0, DLON = 1.0 / (111320.0 * cos(LAT0 * M_PI / 180));
static LatLon at(double eastM, double northM) { return {LAT0 + northM * DLAT, LON0 + eastM * DLON}; }
static const LatLon OUTER[] = {at(0, 0), at(100, 0), at(100, 100), at(0, 100)};
static GpsFix fixAt(double e, double n) { return {at(e, n), 1.0f, 8}; }

static void testGeofence()
{
    CHECK(fabs(polygonSignedDistanceM(OUTER, 4, at(50, 50)) - 50) < 0.5);
    CHECK(fabs(polygonSignedDistanceM(OUTER, 4, at(110, 50)) + 10) < 0.5);
    GeofenceZone z;
    z.setPolygon(OUTER, 4);
    CHECK(z.update(at(50, 50), 30, 5));
    CHECK(z.update(at(129, 50), 30, 5));  // 29 m outside: not past the alarm line
    CHECK(!z.update(at(131, 50), 30, 5)); // 31 m outside: left
    CHECK(!z.update(at(97, 50), 30, 5));  // 3 m inside: still outside
    CHECK(z.update(at(94, 50), 30, 5));
    GeofenceZone first;
    first.setPolygon(OUTER, 4);
    CHECK(first.update(at(120, 50), 30, 5)); // the first fix uses the alarm line too, not the raw wire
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
    f.setZone(OUTER, 4);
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
    f.onFix(now, fixAt(120, 50)); // 20 m outside: short of the alarm line
    CHECK(!f.out.sendAlerts && !f.out.buzz);
    f.out.sendPosition = false;
    f.onFix(now, fixAt(140, 50)); // 40 m outside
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

static void testLowBattStream()
{
    uint32_t now = 0;
    CollarFsm f = makeFsm(now);
    f.onGpsOn(now, 0);
    f.onFix(now, fixAt(50, 50));
    f.out = CollarOutputs{true};
    f.onBattery(25);
    CHECK((f.out.sendAlerts & 1 << collar_proto::ALERT_BATTERY_LOW));
    f.out = CollarOutputs{true};
    f.tick(now += 60000);
    CHECK(!f.out.sendPosition); // low battery: 15 min period
    f.tick(now += 14 * 60000);
    CHECK(f.out.sendPosition);
}

// Runs the FSM with beacons every 60 s until a spot check starts; returns its start time.
static uint32_t untilCheck(CollarFsm &f, uint32_t &now)
{
    for (int s = 0; s < 10 * 60 && !f.checking(); s++) {
        now += 1000;
        f.tick(now);
        if (now % collar_cfg::BEACON_PERIOD_MS == 0)
            f.onBeacon(now, -80);
    }
    return now;
}

static void testSpotCheckInside()
{
    using namespace collar_cfg;
    uint32_t now = 0;
    CollarFsm f = makeFsm(now);
    uint32_t t = untilCheck(f, now);
    CHECK(f.checking() && f.out.gpsPower && f.state() == CollarState::IDLE && t == CHECK_PERIOD_MS);
    f.onFix(now, {at(50, 20), 4.0f, 5}); // loose fix is fine for a check
    CHECK(!f.checking() && !f.out.gpsPower && !f.out.sendAlerts);
    CHECK(untilCheck(f, now) - t == CHECK_PERIOD_MS); // far from the wire: normal period
    f.onFix(now, fixAt(95, 50));                     // 5 m inside the wire
    t = now;
    CHECK(untilCheck(f, now) - t == CHECK_NEAR_PERIOD_MS);
    f.onFix(now, fixAt(120, 50)); // 20 m out: inside the 30 m margin, no alarm, check soon
    CHECK(!f.checking() && !f.out.sendAlerts && f.state() == CollarState::IDLE);
    t = now;
    CHECK(untilCheck(f, now) - t == CHECK_NEAR_PERIOD_MS);
    f.onFix(now, {at(200, 50), 6.0f, 8}); // HDOP too poor: ignored
    CHECK(f.checking() && !f.out.sendAlerts);
}

static void testSpotCheckLeft()
{
    using namespace collar_cfg;
    uint32_t now = 0;
    CollarFsm f = makeFsm(now);
    untilCheck(f, now);
    f.onFix(now, fixAt(140, 50)); // 40 m out: one fix is not enough
    CHECK(f.checking() && !f.out.sendAlerts);
    f.onFix(now + 5000, fixAt(141, 50)); // too soon to count as a second fix
    CHECK(f.checking() && !f.out.sendAlerts);
    now += CHECK_CONFIRM_GAP_MS;
    f.onFix(now, fixAt(145, 50));
    CHECK(f.state() == CollarState::TRACKING && (f.wakeReasons() & WAKE_LEFT) && f.out.gpsPower);
    CHECK(f.out.sendAlerts == 1 << collar_proto::ALERT_LEFT && f.out.buzz && f.out.sendPosition);
    CHECK(f.outsideOuter() && f.hasGoodFix());
    f.out = CollarOutputs{true};
    f.onFix(now += 1000, fixAt(150, 50));
    CHECK(!f.out.sendAlerts); // tracking doesn't raise a second breach for the same exit
    f.onGpsOff();             // a stale GPS_OFF doesn't stop tracking him
    f.tick(now += 1000);
    CHECK(f.state() == CollarState::TRACKING);
    f.onFix(now, fixAt(50, 20)); // back inside, 5 steady beacons: idle again
    beacon(f, now, 5);
    CHECK(f.state() == CollarState::IDLE && !f.out.gpsPower);
}

static void testSpotCheckOneOutThenNoFix()
{
    uint32_t now = 0;
    CollarFsm f = makeFsm(now);
    untilCheck(f, now);
    f.onFix(now, fixAt(140, 50));
    for (int s = 0; s < 31; s++)
        f.tick(now += 1000);
    CHECK(f.state() == CollarState::TRACKING && (f.wakeReasons() & WAKE_LEFT)); // unsure: track to be safe
}

static void testSpotCheckNoFixFault()
{
    uint32_t now = 0;
    CollarFsm f = makeFsm(now);
    for (int i = 0; i < 2; i++) {
        untilCheck(f, now);
        for (int s = 0; s < 31; s++)
            f.tick(now += 1000);
        CHECK(!f.checking() && !f.out.gpsPower && !f.out.sendAlerts);
    }
    untilCheck(f, now);
    for (int s = 0; s < 31; s++)
        f.tick(now += 1000);
    CHECK(f.gpsFault() && f.out.sendAlerts == 1 << collar_proto::ALERT_GPS_FAULT && f.state() == CollarState::IDLE);
}

static void testSpoofedFixIsAFault()
{
    uint32_t now = 0;
    CollarFsm f = makeFsm(now);
    for (int i = 0; i < 3; i++) { // GPS says he is 200 km north for three checks
        untilCheck(f, now);
        for (int s = 0; s < 31; s++) {
            f.onFix(now, fixAt(50, 200000));
            f.tick(now += 1000);
        }
    }
    CHECK(f.gpsFault() && f.out.sendAlerts == 1 << collar_proto::ALERT_GPS_FAULT && f.state() == CollarState::IDLE);
    untilCheck(f, now);
    f.onFix(now, fixAt(50, 20)); // real GPS is back
    CHECK(!f.gpsFault());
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
    f.setZone(OUTER, 4);
    f.begin(0);
    f.onGpsOn(1000, 60000); // ~41 days: capped, must not wrap and expire at once
    f.tick(2000);
    CHECK(f.state() == CollarState::TRACKING && (f.wakeReasons() & WAKE_GPS_ON));
}

int main()
{
    testLongGpsOnTimeout();
    testRxWindow();
    testSpotCheckInside();
    testSpotCheckLeft();
    testSpotCheckOneOutThenNoFix();
    testSpotCheckNoFixFault();
    testGeofence();
    testAirtime();
    testLostBaseWakeAndReturn();
    testLowRssiWake();
    testGpsOnTimeoutAndOff();
    testGpsOffDoesNotCancelLostBase();
    testBadFixIgnoredAndFault();
    testLowBattStream();
    testSpoofedFixIsAFault();
    printf(fails ? "%d FAILED\n" : "all tests passed\n", fails);
    return fails ? 1 : 0;
}
