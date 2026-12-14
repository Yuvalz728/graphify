#pragma once
#include "meshstub.h"
struct MeshService { int sendToMesh(meshtastic_MeshPacket *, int = 0, bool = false) { return 0; } };
extern MeshService *service;
