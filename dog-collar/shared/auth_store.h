// Flash persistence for collar_auth counters (Meshtastic firmware only, not host tests).
#pragma once
#include "FSCommon.h"
#include "SafeFile.h"
#include <stdint.h>

namespace collar_auth
{
inline bool loadU32(const char *path, uint32_t &v)
{
    File f = FSCom.open(path, FILE_O_READ);
    if (!f)
        return false;
    uint32_t t;
    bool ok = f.read((uint8_t *)&t, 4) == 4;
    f.close();
    if (ok)
        v = t;
    return ok;
}

inline bool saveU32(const char *path, uint32_t v)
{
    SafeFile f(path, true);
    bool ok = f.write((const uint8_t *)&v, 4) == 4;
    return f.close() && ok;
}
} // namespace collar_auth
