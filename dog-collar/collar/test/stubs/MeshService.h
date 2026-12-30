#pragma once
#include "meshstub.h"
struct MeshService { int sendToMesh(meshtastic_MeshPacket *, int = 0, bool = false) { return 0; }
    void releaseToPool(meshtastic_MeshPacket *) {} };
extern MeshService *service;
