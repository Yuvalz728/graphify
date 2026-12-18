#include "collar_fsm.h"
#include "../../shared/collar_proto.h"
#include "config.h"

using namespace collar_cfg;

void CollarFsm::setZones(const LatLon *outer, uint8_t nOuter, const LatLon *house, uint8_t nHouse)
{
    outer_.setPolygon(outer, nOuter);
    house_.setPolygon(house, nHouse);
}

void CollarFsm::begin(uint32_t now)
{
    state_ = CollarState::IDLE;
    wake_ = 0;
    lastBeaconMs_ = now; // give the base one full period before counting misses
    checking_ = false;
    nextCheck_ = now + CHECK_PERIOD_MS;
    out = CollarOutputs{};
}

void CollarFsm::wake(uint32_t now, uint8_t reason)
{
    wake_ |= reason;
    checking_ = false; // tracking takes over the GPS
    if (state_ == CollarState::TRACKING)
        return;
    state_ = CollarState::TRACKING;
    trackingSince_ = now;
    lastFixMs_ = now;
    haveFix_ = false;
    gpsFault_ = false;
    sentFirst_ = false;
    steady_ = 0;
    out.gpsPower = true;
}

void CollarFsm::onBeacon(uint32_t now, int16_t rssi)
{
    lastBeaconMs_ = now;
    missed_ = 0;
    if (rssi < YARD_EDGE_RSSI_DBM) {
        steady_ = 0;
        if (++lowRssi_ >= LOW_RSSI_BEACONS_TO_WAKE)
            wake(now, WAKE_LOST_BASE);
        return;
    }
    lowRssi_ = 0;
    if (steady_ < 255)
        steady_++;
    maybeSleep(now);
}

void CollarFsm::onGpsOn(uint32_t now, uint16_t timeoutMin)
{
    if (timeoutMin > GPS_ON_MAX_MIN)
        timeoutMin = GPS_ON_MAX_MIN; // past ~24 days the millis() deadline would wrap and expire at once
    gpsOnUntil_ = timeoutMin ? now + timeoutMin * 60000UL : 0;
    wake(now, WAKE_GPS_ON);
}

void CollarFsm::onBattery(uint8_t pct)
{
    battPct_ = pct;
    if (pct < LOW_BATT_PCT && !lowBattAlerted_) {
        lowBattAlerted_ = true;
        out.sendAlerts |= 1 << collar_proto::ALERT_BATTERY_LOW;
    } else if (pct >= LOW_BATT_PCT + 5) {
        lowBattAlerted_ = false; // re-arm after charging
    }
}

void CollarFsm::onGpsOff()
{
    // Only releases the manual lock. Left and lost-base wakes stay: safety beats a stale command.
    wake_ &= ~WAKE_GPS_ON;
    gpsOnUntil_ = 0;
}

void CollarFsm::startCheck(uint32_t now)
{
    checking_ = true;
    checkOutOnce_ = false;
    checkStart_ = now;
    out.gpsPower = true;
}

void CollarFsm::endCheck(uint32_t now, uint32_t nextIn)
{
    checking_ = false;
    nextCheck_ = now + nextIn;
    out.gpsPower = false;
}

// One fix during an IDLE spot check. Only asks: is he clearly past the alarm line?
void CollarFsm::onCheckFix(uint32_t now, const GpsFix &fix)
{
    if (fix.hdop > CHECK_MAX_HDOP || fix.sats < CHECK_MIN_SATS)
        return; // wait for a better one until the timeout
    checkFails_ = 0;
    gpsFault_ = false;
    if (!outer_.valid()) {
        endCheck(now, CHECK_PERIOD_MS);
        return;
    }
    float d = outer_.distanceM(fix.pos); // > 0 inside
    if (d >= -ALARM_MARGIN_M) {
        bool near = d < CHECK_NEAR_EDGE_M; // close to the wire, or just past it
        endCheck(now, near ? CHECK_NEAR_PERIOD_MS : CHECK_PERIOD_MS);
        return;
    }
    if (!checkOutOnce_) { // first fix outside: stay on for a second, independent one
        checkOutOnce_ = true;
        checkOutMs_ = checkStart_ = now;
        return;
    }
    if (now - checkOutMs_ < CHECK_CONFIRM_GAP_MS)
        return;
    // Confirmed: he really left. Alert, beep, and switch to live tracking.
    wake(now, WAKE_LEFT);
    outer_.update(fix.pos, HYSTERESIS_M); // seed the zones so tracking doesn't raise a second breach alert
    house_.update(fix.pos, HYSTERESIS_M);
    lastFix_ = fix;
    lastFixMs_ = lastSendMs_ = now;
    haveFix_ = sentFirst_ = true;
    out.sendAlerts |= 1 << collar_proto::ALERT_LEFT;
    out.buzz = true;
    out.sendPosition = true;
}

void CollarFsm::onFix(uint32_t now, const GpsFix &fix)
{
    if (checking_) {
        onCheckFix(now, fix);
        return;
    }
    if (state_ != CollarState::TRACKING)
        return;
    if (fix.hdop > MAX_HDOP || fix.sats < MIN_SATS)
        return; // not good enough for a geofence decision
    bool wasBreached = breached();
    bool wasOutside = outsideOuter(), wasHouse = insideHouse();
    outer_.update(fix.pos, HYSTERESIS_M);
    house_.update(fix.pos, HYSTERESIS_M);
    lastFix_ = fix;
    lastFixMs_ = now;
    haveFix_ = true;
    gpsFault_ = false;

    if (outsideOuter() && !wasOutside) {
        out.sendAlerts |= 1 << collar_proto::ALERT_OUTSIDE_OUTER;
        out.buzz = true;
    } else if (insideHouse() && !wasHouse) {
        out.sendAlerts |= 1 << collar_proto::ALERT_INSIDE_HOUSE;
        out.buzz = true;
    }
    if (!sentFirst_ || (breached() != wasBreached)) {
        out.sendPosition = true; // first good fix, or zone change: report now
        sentFirst_ = true;
        lastSendMs_ = now;
    }
    maybeSleep(now);
}

void CollarFsm::maybeSleep(uint32_t now)
{
    if (state_ != CollarState::TRACKING)
        return;
    if (wake_ & WAKE_GPS_ON)
        return;
    if (!haveFix_ || !outer_.known() || breached())
        return;
    if (steady_ < STEADY_BEACONS_TO_IDLE)
        return;
    state_ = CollarState::IDLE;
    wake_ = 0;
    nextCheck_ = now + CHECK_PERIOD_MS;
    out.gpsPower = false;
}

void CollarFsm::tick(uint32_t now)
{
    // missed beacon windows
    if (now - lastBeaconMs_ >= BEACON_PERIOD_MS + BEACON_GRACE_MS) {
        lastBeaconMs_ += BEACON_PERIOD_MS;
        if (missed_ < 255)
            missed_++;
        steady_ = 0;
        if (missed_ >= MISSED_BEACONS_TO_WAKE)
            wake(now, WAKE_LOST_BASE);
    }
    if (state_ != CollarState::TRACKING) {
        if (!checking_ && (int32_t)(now - nextCheck_) >= 0) {
            startCheck(now);
        } else if (checking_ && now - checkStart_ >= CHECK_FIX_TIMEOUT_MS) {
            if (checkOutOnce_) { // one fix said outside, no second one came: track to be sure
                wake(now, WAKE_LEFT);
                return;
            }
            if (checkFails_ < 255 && ++checkFails_ == CHECK_FAILS_TO_FAULT) {
                gpsFault_ = true; // a sensor error is a fault, never read as "inside"
                out.sendAlerts |= 1 << collar_proto::ALERT_GPS_FAULT;
            }
            endCheck(now, CHECK_PERIOD_MS);
        }
        return;
    }

    if ((wake_ & WAKE_GPS_ON) && gpsOnUntil_ && (int32_t)(now - gpsOnUntil_) >= 0)
        onGpsOff();

    if (!gpsFault_ && now - lastFixMs_ >= GPS_NO_FIX_FAULT_MS) {
        gpsFault_ = true; // sensor error is a fault: report it, keep the GPS on and keep trying
        out.sendAlerts |= 1 << collar_proto::ALERT_GPS_FAULT;
    }

    uint32_t period = battPct_ < LOW_BATT_PCT ? STREAM_PERIOD_LOWBATT_MS : STREAM_PERIOD_MS;
    if (haveFix_ && now - lastSendMs_ >= period) {
        out.sendPosition = true;
        lastSendMs_ = now;
    }
    maybeSleep(now);
}
