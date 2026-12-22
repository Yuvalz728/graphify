// Base controller decision logic. Pure C++, no Arduino or Meshtastic headers,
// so it runs under host unit tests (see ../test).
//
// HARD RULE: nothing here (or anywhere in this firmware) generates or triggers
// static correction. The only outputs are a siren relay, an NVR dry contact and
// the Dogtrace transmitter power relay, which is held de-energised (transmitter ON).
#pragma once
#include <stdint.h>

namespace base
{

// Debounce with separate assert/release times. A blinking LED on an opto input
// (on 200 ms, release 3000 ms) reads as steadily active.
struct InputFilter {
    uint32_t onMs, offMs;
    bool state = false;
    bool lastRaw = false;
    uint32_t rawSince = 0;

    bool update(bool rawActive, uint32_t now)
    {
        if (rawActive != lastRaw) {
            lastRaw = rawActive;
            rawSince = now;
        }
        uint32_t held = now - rawSince;
        if (rawActive && !state && held >= onMs)
            state = true;
        else if (!rawActive && state && held >= offMs)
            state = false;
        return state;
    }
};

enum Fault : uint16_t {
    F_WIRE_BREAK = 1 << 0,    // Dogtrace boundary wire broken
    F_FENCE_POWER = 1 << 1,   // Dogtrace transmitter has no power
    F_INA_ERROR = 1 << 2,     // INA219 unreadable or out of range (sensor error = fault)
    F_MAINS_LOST = 1 << 3,    // 12 V bus below float voltage: running on battery
    F_BATT_LOW = 1 << 4,      // 12 V battery low
    F_COLLAR_BREACH = 1 << 5, // collar said it is outside in the last collarLatchMs
    F_COLLAR_WARN = 1 << 6,   // collar ALERT 3/4 (GPS fault, battery low)
    F_COLLAR_SILENT = 1 << 7, // no signed frame from the collar for collarSilentMs (jammed, flat, or off the dog)
    // bits 8..11 retired (gate sensors dropped 2026-12-18)
    F_WALK = 1 << 12,         // walk button: collar alarms paused (not a fault, shown in BASE_STATUS)
    F_COLLAR_BLIND = 1 << 13, // collar has had no GPS fix for collarBlindMs
};
constexpr uint16_t SIREN_MASK = F_WIRE_BREAK | F_FENCE_POWER | F_COLLAR_BREACH | F_COLLAR_SILENT;
constexpr uint16_t WALK_MASK = F_COLLAR_BREACH | F_COLLAR_SILENT; // the alarms the walk button pauses

struct Config {
    uint32_t beaconMs = 60000;          // collar listens every 30-60 s
    uint32_t heartbeatMs = 15 * 60000;  // routine BASE_STATUS
    uint32_t statusMinGapMs = 30000;    // change-triggered status at most this often
    uint32_t sirenMaxMs = 120000;       // siren runs at most 2 min per new alarm
    uint32_t nvrPulseMs = 1000;         // NVR alarm-in pulse length
    uint32_t collarLatchMs = 10 * 60000;
    uint32_t collarSilentMs = 330000;     // siren: 5 collar messages missed in a row (it sends at least every 65 s)
    uint32_t collarBlindMs = 60 * 60000;  // chirp once when the collar has had no GPS this long
    uint32_t walkMs = 60 * 60000;         // walk button pause, then the alarms re-arm by themselves
    uint32_t chirpMs = 1000, chirpShortMs = 200; // siren chirps: long = armed again or a warning, short = paused
    uint16_t mainsOkMv = 13200, mainsLostMv = 13000; // GUESS: charger float vs battery-only
    uint16_t battLowMv = 11800, battOkMv = 12200;
    uint16_t inaMinMv = 9000, inaMaxMv = 16000;      // outside = sensor fault
};

struct Inputs {
    bool fencePowerLostRaw = false;
    bool wireBreakRaw = false;
    bool walkButtonRaw = false; // pressed
    bool inaOk = false;          // false on I2C error
    uint16_t battMv = 0;
};

struct Outputs {
    bool siren = false;      // 12 V buzzer/beacon relay
    bool nvr = false;        // NVR alarm (the module releases the relay, see base_pins.h)
    bool txRelayCoil = false; // always false: NC contact keeps the transmitter powered
};

struct Msg {
    uint8_t type = 0;      // collar_proto::MsgType
    bool priority = false; // priority may use the full 1% budget, routine stops at 60%
    uint16_t arg = 0;      // GPS_ON: timeout_min
};

class BaseLogic
{
  public:
    explicit BaseLogic(const Config &c = Config()) : cfg(c) {}

    // Call every poll (~50 ms). Returns the outputs to drive.
    Outputs tick(const Inputs &in, uint32_t now);

    // A collar ALERT frame arrived.
    void onCollarAlert(uint8_t code, uint32_t now);

    // PositionFlags from a collar POSITION or HEARTBEAT: repeats the news if the one ALERT frame was lost.
    void onCollarFlags(uint8_t flags, uint32_t now);

    // Any verified frame from the collar arrived (alert, position, heartbeat).
    void onCollarHeard(uint32_t now) { lastCollarHeard = now; }

    // GPS_ON / GPS_OFF for the collar heard from the phone or another node. The collar's radio
    // sleeps between beacons, so it is re-sent right after each of the next CMD_REPEATS beacons.
    void onCollarCommand(uint8_t type, uint16_t arg);
    static constexpr uint8_t CMD_REPEATS = 3;

    // Next frame to send, highest priority first. allowRoutine/allowPriority say
    // whether airtime is available for each class. Returns false if nothing to send.
    // The pending flag clears on return: shortcut: a send dropped later by the Router
    // is not retried until the next trigger.
    bool nextMessage(uint32_t now, bool allowRoutine, bool allowPriority, Msg &out);

    uint16_t faults() const { return faultMask; }
    uint16_t battMv() const { return lastMv; }

  private:
    void chirp(uint32_t now, uint32_t ms);
    Config cfg;
    InputFilter fencePower{2000, 2000};
    InputFilter wireBreak{200, 3000};
    InputFilter walkButton{50, 50};
    bool walkButtonSeenUp = false, walk = false;
    uint32_t walkStart = 0;
    uint16_t alarms = 0; // siren-class faults, without the ones the walk button pauses
    bool blind = false;
    uint32_t blindSince = 0;
    uint16_t faultMask = 0;
    uint16_t lastMv = 0;
    bool started = false;
    uint32_t lastCollarBreach = 0, lastCollarWarn = 0;
    bool collarBreachSeen = false, collarWarnSeen = false;
    uint32_t sirenStart = 0, nvrStart = 0;
    uint32_t lastCollarHeard = 0, chirpStart = 0, chirpLen = 0;
    bool chirpArmed = false;
    bool sirenArmed = false, nvrArmed = false;
    bool pendStatus = false;
    uint32_t lastBeacon = 0, lastStatus = 0;
    bool beaconSent = false, statusSent = false;
    uint8_t cmdType = 0, cmdLeft = 0;
    uint16_t cmdArg = 0;
    bool cmdDue = false; // a beacon just went out: the collar is listening
};

} // namespace base
