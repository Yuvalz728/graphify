#pragma once
#include "meshstub.h"
struct NodeDB { NodeNum getNodeNum() { return 1; } };
extern NodeDB *nodeDB;
extern meshtastic_Position localPosition;
