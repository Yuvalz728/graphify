// Build-time security settings, passed as build flags from environment variables (see the README):
//   DOG_AUTH_KEY     64 hex chars, the signing secret. Same on base and collar. Never commit it.
//   DOG_BASE_NODE    the base's Meshtastic node number, e.g. 0xa1b2c3d4 (collar accepts only this sender)
//   DOG_COLLAR_NODE  the collar's node number (base accepts alerts only from this sender)
#pragma once
#include "collar_auth.h"
#ifndef DOG_AUTH_KEY
#error "DOG_AUTH_KEY is not set: export DOG_AUTH_KEY=$(openssl rand -hex 32) before building (same value for both boards)"
#endif
static_assert(sizeof(DOG_AUTH_KEY) == 65 && collar_auth::isHex(DOG_AUTH_KEY), "DOG_AUTH_KEY must be exactly 64 hex characters");
#if !defined(DOG_BASE_NODE) || !defined(DOG_COLLAR_NODE)
#error "Set DOG_BASE_NODE and DOG_COLLAR_NODE (node numbers from `meshtastic --info`, myNodeNum)"
#endif
static_assert(DOG_BASE_NODE != 0 && DOG_COLLAR_NODE != 0 && DOG_BASE_NODE != DOG_COLLAR_NODE,
              "DOG_BASE_NODE / DOG_COLLAR_NODE are missing or equal");
