// Farm polygons, stored in program flash. GUESS: placeholder coordinates, replace with the real
// fence and house corners (walk them with a phone GPS, clockwise or counter-clockwise, max 32 points).
#pragma once
#include "../core/geofence.h"

// Delete this line once the real coordinates are in. Until then every build warns: alerts would be for the wrong place.
#define DOG_ZONES_ARE_PLACEHOLDERS
#ifdef DOG_ZONES_ARE_PLACEHOLDERS
#pragma message("zones.h still has placeholder fence/house coordinates: geofence alerts will be wrong")
#endif

static const LatLon OUTER_POLYGON[] = {
    {32.000000, 35.000000}, // TODO real corner 1
    {32.000000, 35.000530}, // TODO real corner 2  (~50 m east)
    {32.000450, 35.000530}, // TODO real corner 3  (~50 m north)
    {32.000450, 35.000000}, // TODO real corner 4
};
static const LatLon HOUSE_POLYGON[] = {
    {32.000180, 35.000210}, // TODO real house corners (inner exclusion loop)
    {32.000180, 35.000320},
    {32.000270, 35.000320},
    {32.000270, 35.000210},
};
