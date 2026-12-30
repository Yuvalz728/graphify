#include "base_logic.h"
#include "../../shared/collar_proto.h"

namespace base
{

Outputs BaseLogic::tick(const Inputs &in, uint32_t now)
{
    uint16_t m = faultMask;

    for (int i = 0; i < MAX_GATES; i++) {
        bool open = i < cfg.numGates && gates[i].update(in.gateOpenRaw & (1 << i), now);
        uint16_t bit = 1 << (F_GATE_SHIFT + i);
        m = open ? (m | bit) : (m & ~bit);
    }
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

    uint16_t old = faultMask;
    uint8_t oldGates = (old >> F_GATE_SHIFT) & 0x0F, newGates = (m >> F_GATE_SHIFT) & 0x0F;
    if (newGates & ~oldGates)
        pendWake = true;
    if (oldGates && !newGates) {
        pendClosed = true;
        pendWake = false;
    }
    if (m != old || !started)
        pendStatus = true;
    started = true;

    if (m & SIREN_MASK & ~old) { // a new siren-class alarm
        sirenStart = nvrStart = now;
        sirenArmed = nvrArmed = true;
    }
    if (!(m & SIREN_MASK))
        sirenArmed = false;
    if (m & F_COLLAR_SILENT & ~old) {
        chirpStart = now;
        chirpArmed = true;
    }
    faultMask = m;

    Outputs o;
    o.siren = sirenArmed && now - sirenStart < cfg.sirenMaxMs;
    if (chirpArmed && (m & F_COLLAR_SILENT) && now - chirpStart < cfg.chirpMs)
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
    if (code == collar_proto::ALERT_OUTSIDE_OUTER || code == collar_proto::ALERT_INSIDE_HOUSE) {
        collarBreachSeen = true;
        lastCollarBreach = now;
    } else {
        collarWarnSeen = true;
        lastCollarWarn = now;
    }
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
    if (allowPriority && pendWake) {
        pendWake = false;
        out = {collar_proto::GPS_WAKE, true};
        return true;
    }
    if (allowPriority && pendClosed) {
        pendClosed = false;
        out = {collar_proto::GATE_CLOSED, true};
        return true;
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
