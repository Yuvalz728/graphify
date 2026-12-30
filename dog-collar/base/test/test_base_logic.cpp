// Host unit tests for the base logic. Run: make -C dog-collar/base/test
#include "../../shared/collar_proto.h"
#include "../core/base_logic.h"
#include "../core/frame.h"
#include <cstdio>
#include <cstdlib>

using namespace base;
namespace cp = collar_proto;

static int failures = 0;
#define CHECK(cond)                                                                                                         \
    do {                                                                                                                    \
        if (!(cond)) {                                                                                                      \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);                                                          \
            failures++;                                                                                                     \
        }                                                                                                                   \
    } while (0)

static Inputs healthy()
{
    Inputs in;
    in.inaOk = true;
    in.battMv = 13600; // on charger
    return in;
}

// Run the logic from t0 to t1 in 50 ms steps; return the last outputs.
static Outputs run(BaseLogic &b, const Inputs &in, uint32_t &t, uint32_t until)
{
    Outputs o;
    for (; t <= until; t += 50)
        o = b.tick(in, t);
    return o;
}

static bool drainHas(BaseLogic &b, uint32_t t, uint8_t type, bool routine = true)
{
    Msg m;
    bool found = false;
    while (b.nextMessage(t, routine, true, m))
        found |= m.type == type;
    return found;
}

static void test_boot_sends_status_and_beacon()
{
    BaseLogic b;
    uint32_t t = 0;
    Outputs o = run(b, healthy(), t, 1000);
    CHECK(!o.siren && !o.nvr && !o.txRelayCoil);
    CHECK(b.faults() == 0);
    Msg m;
    CHECK(b.nextMessage(t, true, true, m) && m.type == cp::BASE_STATUS);
    CHECK(b.nextMessage(t, true, true, m) && m.type == cp::BEACON && !m.priority);
    CHECK(!b.nextMessage(t, true, true, m));
    t += 60000;
    CHECK(b.nextMessage(t, true, true, m) && m.type == cp::BEACON);
}

static void test_wire_break_blinking_led_is_one_alarm()
{
    BaseLogic b;
    uint32_t t = 0;
    Inputs in = healthy();
    run(b, in, t, 1000);
    drainHas(b, t, 0);
    int nvrPulses = 0;
    bool lastNvr = false;
    for (int i = 0; i < 20; i++) { // LED blinks 500 ms on / 500 ms off for 20 s
        in.wireBreakRaw = (i % 2) == 0;
        for (uint32_t end = t + 500; t < end; t += 50) {
            Outputs o = b.tick(in, t);
            if (o.nvr && !lastNvr)
                nvrPulses++;
            lastNvr = o.nvr;
            if (t > 2000)
                CHECK(o.siren);
        }
    }
    CHECK(b.faults() & F_WIRE_BREAK);
    CHECK(nvrPulses == 1);
    in.wireBreakRaw = false;
    Outputs o = run(b, in, t, t + 3500);
    CHECK(!(b.faults() & F_WIRE_BREAK));
    CHECK(!o.siren);
}

static void test_siren_times_out_and_nvr_pulse_length()
{
    BaseLogic b;
    uint32_t t = 0;
    Inputs in = healthy();
    run(b, in, t, 1000);
    in.fencePowerLostRaw = true;
    Outputs o = run(b, in, t, 3100); // 2 s to assert
    CHECK(o.siren && o.nvr);
    o = run(b, in, t, 4100);
    CHECK(o.siren && !o.nvr); // 1 s pulse
    o = run(b, in, t, 3000 + 120000 + 100);
    CHECK(!o.siren); // silenced after 2 min
    CHECK(b.faults() & F_FENCE_POWER); // still reported
}

static void test_ina_error_and_voltage_thresholds()
{
    BaseLogic b;
    uint32_t t = 0;
    Inputs in = healthy();
    run(b, in, t, 500);
    in.inaOk = false;
    run(b, in, t, 600);
    CHECK(b.faults() & F_INA_ERROR);
    in.inaOk = true;
    in.battMv = 0; // disconnected shunt reads 0 V: a sensor fault, not a flat battery
    run(b, in, t, 700);
    CHECK(b.faults() & F_INA_ERROR);
    in.battMv = 12600;
    run(b, in, t, 800);
    CHECK(!(b.faults() & F_INA_ERROR));
    CHECK(b.faults() & F_MAINS_LOST);
    CHECK(!(b.faults() & F_BATT_LOW));
    in.battMv = 11700;
    run(b, in, t, 900);
    CHECK(b.faults() & F_BATT_LOW);
    in.battMv = 12000; // inside hysteresis band
    run(b, in, t, 1000);
    CHECK(b.faults() & F_BATT_LOW);
    in.battMv = 13700;
    run(b, in, t, 1100);
    CHECK(!(b.faults() & (F_BATT_LOW | F_MAINS_LOST)));
    CHECK(b.battMv() == 13700);
}

static void test_collar_alert_latch()
{
    BaseLogic b;
    uint32_t t = 0;
    Inputs in = healthy();
    run(b, in, t, 500);
    b.onCollarAlert(cp::ALERT_BATTERY_LOW, t);
    Outputs o = run(b, in, t, 600);
    CHECK((b.faults() & F_COLLAR_WARN) && o.siren && !o.nvr); // chirp: charge it
    o = run(b, in, t, 1600);
    CHECK(!o.siren);
    b.onCollarAlert(cp::ALERT_OUTSIDE_OUTER, t);
    o = run(b, in, t, 1700);
    CHECK((b.faults() & F_COLLAR_BREACH) && o.siren && o.nvr);
    for (int i = 0; i < 10; i++) { // keep the collar talking
        b.onCollarHeard(t);
        run(b, in, t, t + 60000);
    }
    run(b, in, t, t + 1000);
    CHECK(!(b.faults() & (F_COLLAR_BREACH | F_COLLAR_WARN)));
    run(b, in, t, t + 1000);
    b.onCollarAlert(cp::ALERT_LEFT, t); // spot check: he really left
    o = run(b, in, t, t + 100);
    CHECK((b.faults() & F_COLLAR_BREACH) && o.siren && o.nvr);
}

static void test_status_rate_limit()
{
    BaseLogic b;
    uint32_t t = 0;
    Inputs in = healthy();
    run(b, in, t, 500);
    drainHas(b, t, 0);
    in.battMv = 12600; // mains lost -> status
    run(b, in, t, 600);
    Msg m;
    CHECK(!b.nextMessage(t, false, true, m)); // last status <30 s ago
    t += 30000;
    CHECK(b.nextMessage(t, false, true, m) && m.type == cp::BASE_STATUS && m.priority);
}

static void test_tx_relay_never_energised()
{
    BaseLogic b;
    uint32_t t = 0;
    Inputs in = healthy();
    in.wireBreakRaw = in.fencePowerLostRaw = true;
    b.onCollarAlert(cp::ALERT_LEFT, 0);
    for (; t < 200000; t += 50)
        CHECK(!b.tick(in, t).txRelayCoil);
}

static void test_proto_encode()
{
    uint8_t buf[MAX_FRAME];
    cp::BaseStatus s{0x0102, 13600};
    size_t n = encode(buf, cp::BASE_STATUS, 7, &s, sizeof(s));
    CHECK(n == 6 && buf[0] == 0x30 && buf[1] == 7 && buf[2] == 0x02 && buf[3] == 0x01);
    CHECK(buf[4] == (13600 & 0xFF) && buf[5] == (13600 >> 8));
}

static void test_collar_command_follows_beacons()
{
    BaseLogic b;
    uint32_t t = 0;
    run(b, healthy(), t, 1000);
    drainHas(b, t, cp::BEACON); // boot status + beacon
    b.onCollarCommand(cp::GPS_ON, 60);
    Msg m;
    CHECK(!b.nextMessage(t, true, true, m)); // collar asleep: wait for the next beacon
    for (int i = 0; i < BaseLogic::CMD_REPEATS; i++) {
        t += 60000;
        CHECK(b.nextMessage(t, true, true, m) && m.type == cp::BEACON);
        CHECK(b.nextMessage(t + 50, true, true, m) && m.type == cp::GPS_ON && m.arg == 60 && m.priority);
        CHECK(!b.nextMessage(t + 100, true, true, m));
    }
    t += 60000;
    CHECK(b.nextMessage(t, true, true, m) && m.type == cp::BEACON);
    CHECK(!b.nextMessage(t + 50, true, true, m)); // repeats used up
    // no airtime right after a beacon: that repeat is kept for the next one
    b.onCollarCommand(cp::GPS_OFF, 0);
    t += 60000;
    CHECK(b.nextMessage(t, true, true, m) && m.type == cp::BEACON);
    CHECK(!b.nextMessage(t + 50, true, false, m));
    t += 60000;
    CHECK(b.nextMessage(t, true, true, m) && m.type == cp::BEACON);
    CHECK(b.nextMessage(t + 50, true, true, m) && m.type == cp::GPS_OFF);
}

// Runs with a collar message every 65 s (flags as given).
static Outputs runTalking(BaseLogic &b, const Inputs &in, uint32_t &t, uint32_t ms, uint8_t flags = 0)
{
    Outputs o;
    for (uint32_t end = t + ms; t < end;) {
        b.onCollarHeard(t);
        b.onCollarFlags(flags, t);
        o = run(b, in, t, t + 65000 < end ? t + 65000 : end);
    }
    return o;
}

static void test_collar_silent_sounds_siren()
{
    BaseLogic b;
    Inputs in = healthy();
    uint32_t t = 0;
    Outputs o = runTalking(b, in, t, 60 * 60000);
    CHECK(b.faults() == 0 && !o.siren);
    b.onCollarHeard(t);
    uint32_t last = t;
    o = run(b, in, t, last + 325000); // 5 messages due, none heard
    CHECK(!o.siren);
    o = run(b, in, t, last + 330100);
    CHECK((b.faults() & F_COLLAR_SILENT) && o.siren && o.nvr);
    b.onCollarHeard(t);
    o = run(b, in, t, t + 100);
    CHECK(!(b.faults() & F_COLLAR_SILENT) && !o.siren);
}

static void test_outside_flag_alone_sounds_siren()
{
    BaseLogic b;
    Inputs in = healthy();
    uint32_t t = 0;
    runTalking(b, in, t, 60000);
    b.onCollarFlags(cp::POS_OUTSIDE_OUTER, t); // the ALERT frame was lost
    Outputs o = run(b, in, t, t + 100);
    CHECK((b.faults() & F_COLLAR_BREACH) && o.siren && o.nvr);
}

static void test_gps_blind_chirps_after_an_hour()
{
    BaseLogic b;
    Inputs in = healthy();
    uint32_t t = 0;
    Outputs o = runTalking(b, in, t, 59 * 60000, cp::POS_GPS_FAULT);
    CHECK(!(b.faults() & F_COLLAR_BLIND) && !o.siren);
    int chirps = 0;
    for (uint32_t end = t + 3 * 60 * 60000u, i = 0; t < end; t += 50, i++) {
        if (i % 1200 == 0) {
            b.onCollarHeard(t);
            b.onCollarFlags(cp::POS_GPS_FAULT, t);
        }
        bool was = o.siren;
        o = b.tick(in, t);
        chirps += o.siren && !was;
        CHECK(!o.nvr);
    }
    CHECK((b.faults() & F_COLLAR_BLIND) && chirps == 1);
    runTalking(b, in, t, 65000);
    CHECK(!(b.faults() & F_COLLAR_BLIND));
}

static void press(BaseLogic &b, Inputs &in, uint32_t &t)
{
    in.walkButtonRaw = true;
    run(b, in, t, t + 200);
    in.walkButtonRaw = false;
    run(b, in, t, t + 2000);
}

static void test_walk_button()
{
    BaseLogic b;
    Inputs in = healthy();
    uint32_t t = 0;
    runTalking(b, in, t, 60000);
    press(b, in, t);
    CHECK(b.faults() & F_WALK);
    b.onCollarAlert(cp::ALERT_LEFT, t);
    Outputs o = run(b, in, t, t + 6 * 60000); // outside, then out of range
    CHECK((b.faults() & F_COLLAR_BREACH) && (b.faults() & F_COLLAR_SILENT) && !o.siren && !o.nvr);
    in.fencePowerLostRaw = true; // the pause covers the collar only
    o = run(b, in, t, t + 2100);
    CHECK(o.siren && o.nvr);
    in.fencePowerLostRaw = false;
    o = run(b, in, t, t + 3000);
    CHECK(!o.siren);
    press(b, in, t); // re-armed while he is still away
    o = run(b, in, t, t + 100);
    CHECK(!(b.faults() & F_WALK) && o.siren);
    press(b, in, t); // pausing also silences it
    o = run(b, in, t, t + 100);
    CHECK((b.faults() & F_WALK) && !o.siren);
    run(b, in, t, t + 59 * 60000);
    CHECK(b.faults() & F_WALK);
    o = run(b, in, t, t + 60000); // 60 min: re-arms by itself, still silent
    CHECK(!(b.faults() & F_WALK) && o.siren);
}

static void test_rearm_after_walk_home_is_quiet()
{
    BaseLogic b;
    Inputs in = healthy();
    uint32_t t = 0;
    runTalking(b, in, t, 60000);
    press(b, in, t);
    runTalking(b, in, t, 20 * 60000, cp::POS_OUTSIDE_OUTER); // out on the leash
    runTalking(b, in, t, 65000);                             // home
    press(b, in, t);
    Outputs o = runTalking(b, in, t, 65000);
    CHECK(!(b.faults() & (F_WALK | F_COLLAR_BREACH)) && !o.siren && !o.nvr);
}

static void test_shorted_walk_button_never_pauses()
{
    BaseLogic b;
    Inputs in = healthy();
    in.walkButtonRaw = true;
    uint32_t t = 0;
    run(b, in, t, 10000);
    CHECK(!(b.faults() & F_WALK));
}

int main()
{
    test_collar_command_follows_beacons();
    test_collar_silent_sounds_siren();
    test_outside_flag_alone_sounds_siren();
    test_gps_blind_chirps_after_an_hour();
    test_walk_button();
    test_rearm_after_walk_home_is_quiet();
    test_shorted_walk_button_never_pauses();
    test_boot_sends_status_and_beacon();
    test_wire_break_blinking_led_is_one_alarm();
    test_siren_times_out_and_nvr_pulse_length();
    test_ina_error_and_voltage_thresholds();
    test_collar_alert_latch();
    test_status_rate_limit();
    test_tx_relay_never_energised();
    test_proto_encode();
    if (failures) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("all base logic tests passed\n");
    return 0;
}
