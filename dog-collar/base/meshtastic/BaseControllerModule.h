#pragma once
#include "SinglePortModule.h"
#include "concurrency/OSThread.h"
#include "../core/base_logic.h"
#include "../../shared/collar_auth.h"

// Dog containment base controller: gates, Dogtrace health, 12 V power, siren/NVR
// relays, GPS_WAKE and proximity beacons. Never generates or triggers correction.
class BaseControllerModule : public SinglePortModule, private concurrency::OSThread
{
  public:
    BaseControllerModule();

  protected:
    int32_t runOnce() override;
    ProcessMessage handleReceived(const meshtastic_MeshPacket &mp) override;

  private:
    base::BaseLogic logic;
    bool firstTime = true;
    uint8_t seq = 0;
    uint32_t lastInaRead = 0;
    bool inaOk = false;
    uint16_t inaMv = 0;
    uint8_t authKey[collar_auth::KEY_LEN] = {};
    bool keyOk = false;              // false = bad DOG_AUTH_KEY: send and accept nothing (fail closed)
    collar_auth::TxCounter tx;       // our signed-frame counter
    collar_auth::RxGuard rxCollar;   // last counter accepted from the collar
    uint32_t sentIds[4] = {}; // our own frames come back through loopback: never relay them again
    uint8_t sentIdx = 0;
    void send(const base::Msg &m);
};

extern BaseControllerModule *baseControllerModule;
