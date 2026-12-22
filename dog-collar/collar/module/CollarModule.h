// Meshtastic module for the dog collar (Heltec Mesh Node T114).
// HARD RULE: no shock output exists in this firmware. Outputs are LoRa alerts, beep and vibration only.
#pragma once
#include "../core/airtime.h"
#include "../core/collar_fsm.h"
#include "../core/rx_window.h"
#include "../../shared/collar_auth.h"
#include "SinglePortModule.h"
#include "concurrency/OSThread.h"

// GUESS: the T114 has no buzzer or vibration motor. -1 = not fitted. Set real pins in build_flags,
// e.g. -DCOLLAR_BUZZER_PIN=... -DCOLLAR_VIBE_PIN=... (drive the motor through a transistor).
#ifndef COLLAR_BUZZER_PIN
#define COLLAR_BUZZER_PIN -1
#endif
#ifndef COLLAR_VIBE_PIN
#define COLLAR_VIBE_PIN -1
#endif

class CollarModule : public SinglePortModule, private concurrency::OSThread
{
  public:
    CollarModule();

  protected:
    ProcessMessage handleReceived(const meshtastic_MeshPacket &mp) override;
    int32_t runOnce() override;

  private:
    void applyOutputs(uint32_t now);
    void send(uint8_t type, const void *payload, uint8_t len, bool urgent);
    void fillPosition(void *pos);
    uint8_t flags() const; // collar_proto::PositionFlags
    void setAlarmPins(bool on);
    void updateRadioSleep(uint32_t now);
#ifdef DOG_READ_PROTECT
    void enableReadProtect();
#endif

    CollarFsm fsm;
    AirtimeLimiter airtime;
    uint8_t seq = 0;
    uint32_t lastFixTime = 0; // localPosition.time of the last fix fed to the FSM
    uint8_t buzzStep = 0;     // >0 while a beep/vibe pattern is running
    uint8_t pendingAlerts = 0; // alert bits held back by the airtime limiter
    uint8_t authKey[collar_auth::KEY_LEN] = {};
    bool keyOk = false;             // false = bad DOG_AUTH_KEY: obey nothing, send nothing (fail closed)
    bool ctrLoaded = false;
    collar_auth::TxCounter tx;
    collar_auth::RxGuard rxBase;    // last counter accepted from the base
    uint32_t lastTxMs = 0;          // for the heartbeat
    RxWindow rxWin;
    bool radioSlept = false; // we put the radio to sleep and must wake it for the next window
};

extern CollarModule *collarModule;
