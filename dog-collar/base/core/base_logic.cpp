#include "base_logic.h"
#include "../../shared/collar_proto.h"

namespace base
{

void BaseLogic::chirp(uint32_t now, uint32_t ms)
{
    chirpStart = now;
    chirpLen = ms;
    chirpArmed = true;
}

Outputs BaseLogic::tick(const Inputs &in, uint32_t now)
{
    uint16_t m = faultMask;

    m = fencePower.update(in.fencePowerLostRaw, now) ? (m | F_FENCE_POWER) : (m & ~F_FENCE_POWER);
    m = wireBreak.update(in.wireBreakRaw, now) ? (m | F_WIRE_BREAK) : (m & ~F_WIRE_BREAK);

    if (!in.inaOk || in.battMv < cfg.inaMinMv || in.battMv > cfg.inaMaxMv) {
        m |= F_INA_ERROR; // keep last known mains/battery bits
    } else {
        m &= ~F_INA_ERROR;
        lastMv = in.battMv;
        if (in.battMv < cfg.mainsLostMv)
            m |= F_MAINS_LOST;
        else if (in.battMv >= cfg.mainsOkMv)
            m &= ~F_MAINS_LOST;
        if (in.battMv < cfg.battLowMv)
            m |= F_BATT_LOW;
        else if (in.battMv >= cfg.battOkMv)
            m &= ~F_BATT_LOW;
    }

    bool breach = collarBreachSeen && now - lastCollarBreach < cfg.collarLatchMs;
    bool warn = collarWarnSeen && now - lastCollarWarn < cfg.collarLatchMs;
    m = breach ? (m | F_COLLAR_BREACH) : (m & ~F_COLLAR_BREACH);
    m = warn ? (m | F_COLLAR_WARN) : (m & ~F_COLLAR_WARN);
    if (!started)
        lastCollarHeard = now; // give the collar collarSilentMs after boot
    bool silent = now - lastCollarHeard >= cfg.collarSilentMs;
    m = silent ? (m | F_COLLAR_SILENT) : (m & ~F_COLLAR_SILENT);

    bool blindLong = blind && now - blindSince >= cfg.collarBlindMs;
    if (blindLong && !(m & F_COLLAR_BLIND))
        chirp(now, cfg.chirpMs);
    m = blindLong ? (m | F_COLLAR_BLIND) : (m & ~F_COLLAR_BLIND);

    // Walk button: press to pause the collar alarms, press again or wait walkMs to re-arm.
    walkButtonSeenUp |= !in.walkButtonRaw; // a wire shorted since boot must not pause the alarms
    bool wasDown = walkButton.state;
    bool pressed = walkButton.update(in.walkButtonRaw, now) && !wasDown && walkButtonSeenUp;
    if (walk ? pressed || now - walkStart >= cfg.walkMs : pressed) {
        walk = !walk;
        walkStart = now;
        chirp(now, walk ? cfg.chirpShortMs : cfg.chirpMs);
    }
    m = walk ? (m | F_WALK) : (m & ~F_WALK);

    uint16_t old = faultMask;
    if (m != old || !started)
        pendStatus = true;
    started = true;

    uint16_t oldAlarms = alarms;
    alarms = m & SIREN_MASK & (walk ? ~WALK_MASK : 0xFFFF);
    if (alarms & ~oldAlarms) { // a new alarm, or one still active when the walk pause ends
        sirenStart = nvrStart = now;
        sirenArmed = nvrArmed = true;
    }
    if (!alarms)
        sirenArmed = false;
    faultMask = m;

    Outputs o;
    o.siren = sirenArmed && now - sirenStart < cfg.sirenMaxMs;
    if (chirpArmed && now - chirpStart < chirpLen)
        o.siren = true;
    else
        chirpArmed = false;
    o.nvr = nvrArmed && now - nvrStart < cfg.nvrPulseMs;
    if (!o.nvr)
        nvrArmed = false;
    o.txRelayCoil = false;
    return o;
}

void BaseLogic::onCollarAlert(uint8_t code, uint32_t now)
{
    if (code == collar_proto::ALERT_OUTSIDE_OUTER || code == collar_proto::ALERT_LEFT) {
        collarBreachSeen = true;
        lastCollarBreach = now;
    } else {
        collarWarnSeen = true;
        lastCollarWarn = now;
        if (code == collar_proto::ALERT_BATTERY_LOW)
            chirp(now, cfg.chirpMs); // charge it now: a flat collar goes silent and sets off the siren
    }
}

void BaseLogic::onCollarFlags(uint8_t flags, uint32_t now)
{
    if (flags & collar_proto::POS_OUTSIDE_OUTER)
        onCollarAlert(collar_proto::ALERT_OUTSIDE_OUTER, now);
    else
        collarBreachSeen = false; // back inside: don't let the latch sound the siren when a walk pause ends
    bool fault = flags & collar_proto::POS_GPS_FAULT;
    if (fault && !blind)
        blindSince = now;
    blind = fault;
}

void BaseLogic::onCollarCommand(uint8_t type, uint16_t arg)
{
    cmdType = type; // newest command wins
    cmdArg = arg;
    cmdLeft = CMD_REPEATS;
}

bool BaseLogic::nextMessage(uint32_t now, bool allowRoutine, bool allowPriority, Msg &out)
{
    if (cmdDue) {
        cmdDue = false; // only the frame right after a beacon lands in the collar's window
        if (allowPriority && cmdLeft) {
            cmdLeft--;
            out = {cmdType, true, cmdArg};
            return true;
        }
    }
    bool statusGapOk = !statusSent || now - lastStatus >= cfg.statusMinGapMs;
    bool heartbeatDue = statusSent && now - lastStatus >= cfg.heartbeatMs;
    if ((allowPriority && pendStatus && statusGapOk) || (allowRoutine && heartbeatDue)) {
        out = {collar_proto::BASE_STATUS, pendStatus};
        pendStatus = false;
        statusSent = true;
        lastStatus = now;
        return true;
    }
    if (allowRoutine && (!beaconSent || now - lastBeacon >= cfg.beaconMs)) {
        beaconSent = true;
        lastBeacon = now;
        cmdDue = cmdLeft > 0;
        out = {collar_proto::BEACON, false};
        return true;
    }
    return false;
}

} // namespace base
