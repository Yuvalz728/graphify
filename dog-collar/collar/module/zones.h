// Farm polygon, stored in program flash.
// This repo is PUBLIC: never put real corners here. Copy zones_private.example.h to zones_private.h (git ignores it)
// and put the real corners there. Every build uses that file when it exists.
#pragma once
#include "../core/geofence.h"

#if __has_include("zones_private.h")
#include "zones_private.h"
static_assert(sizeof(OUTER_POLYGON) / sizeof(OUTER_POLYGON[0]) >= 3, "a fence needs at least 3 corners");
static_assert(sizeof(OUTER_POLYGON) / sizeof(OUTER_POLYGON[0]) <= 32, "at most 32 corners");
#else
// Placeholder: alerts would be for the wrong place, so every build without zones_private.h warns.
#define DOG_ZONES_ARE_PLACEHOLDERS
#pragma message("no zones_private.h: using placeholder fence coordinates, geofence alerts will be wrong")
static const LatLon OUTER_POLYGON[] = {
    {32.000000, 35.000000},
    {32.000000, 35.000530}, // ~50 m east
    {32.000450, 35.000530}, // ~50 m north
    {32.000450, 35.000000},
};
#endif
