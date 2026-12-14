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
    out = CollarOutputs{};
}

void CollarFsm::wake(uint32_t now, uint8_t reason)
{
    wake_ |= reason;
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

void CollarFsm::onBeacon(uint32_t now, int16_t rssi, int16_t gateMask)
{
    // Gate state in the beacon backs up a lost GPS_WAKE / GATE_CLOSED packet.
    if (gateMask > 0 && !((wake_ & WAKE_GATE) && !gateClosed_))
        onGpsWake(now);
    else if (gateMask == 0 && (wake_ & WAKE_GATE) && !gateClosed_)
        onGateClosed(now);
    lastBeaconMs_ = now;
    missed_ = 0;
    if (rssi < YARD_EDGE_RSSI_DBM) {
        steady_ = 0;
        gateClosedInRangeSince_ = 0;
        if (++lowRssi_ >= LOW_RSSI_BEACONS_TO_WAKE)
            wake(now, WAKE_LOST_BASE);
        return;
    }
    lowRssi_ = 0;
    if (steady_ < 255)
        steady_++;
    if (gateClosed_ && !gateClosedInRangeSince_)
        gateClosedInRangeSince_ = now;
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
    // Only releases the manual lock. Gate and lost-base wakes stay: safety beats a stale command.
    wake_ &= ~WAKE_GPS_ON;
    gpsOnUntil_ = 0;
}

void CollarFsm::onGpsWake(uint32_t now)
{
    gateClosed_ = false;
    gateClosedInRangeSince_ = 0;
    wake(now, WAKE_GATE);
}

void CollarFsm::onGateClosed(uint32_t now)
{
    if (!(wake_ & WAKE_GATE))
        return;
    gateClosed_ = true;
    gateClosedInRangeSince_ = (missed_ == 0 && lowRssi_ == 0) ? now : 0;
}

void CollarFsm::onFix(uint32_t now, const GpsFix &fix)
{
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
    if ((wake_ & WAKE_GATE) && !(gateClosed_ && gateClosedInRangeSince_ && now - gateClosedInRangeSince_ >= GATE_CLOSED_IN_RANGE_MS))
        return;
    if (!haveFix_ || !outer_.known() || breached())
        return;
    if (steady_ < STEADY_BEACONS_TO_IDLE)
        return;
    state_ = CollarState::IDLE;
    wake_ = 0;
    gateClosed_ = false;
    gateClosedInRangeSince_ = 0;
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
        gateClosedInRangeSince_ = 0;
        if (missed_ >= MISSED_BEACONS_TO_WAKE)
            wake(now, WAKE_LOST_BASE);
    }
    if (state_ != CollarState::TRACKING)
        return;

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
