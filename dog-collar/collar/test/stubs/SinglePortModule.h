#pragma once
#include "meshstub.h"
enum class ProcessMessage { CONTINUE = 0, STOP = 1 };
class SinglePortModule {
  public:
    SinglePortModule(const char *, meshtastic_PortNum) {}
  protected:
    virtual ProcessMessage handleReceived(const meshtastic_MeshPacket &) { return ProcessMessage::CONTINUE; }
    meshtastic_MeshPacket *allocDataPacket() { static meshtastic_MeshPacket p; return &p; }
};
