#!/usr/bin/env bash
# Copy the collar module into a meshtastic/firmware checkout and wire it in.
# Usage: ./integrate_meshtastic.sh /path/to/meshtastic-firmware
# Then:  cd /path/to/meshtastic-firmware && pio run -e dog-collar-t114 -t upload
# Tested against meshtastic/firmware 1620563 (2026-12-12). Safe to re-run.
set -euo pipefail
MT=${1:?path to meshtastic firmware checkout}
HERE=$(cd "$(dirname "$0")" && pwd)
DST="$MT/src/modules/dog_collar"

mkdir -p "$DST/collar" "$DST/shared"
cp -r "$HERE/core" "$HERE/module" "$DST/collar/"
cp "$HERE/../shared/collar_proto.h" "$DST/shared/"

MOD="$MT/src/modules/Modules.cpp"
if ! grep -q DOG_COLLAR "$MOD"; then
    sed -i '0,/#include "configuration.h"/s||#include "configuration.h"\n#ifdef DOG_COLLAR\n#include "modules/dog_collar/collar/module/CollarModule.h"\n#endif|' "$MOD"
    sed -i 's|^\(\s*\)// new ReplyModule();|&\n#ifdef DOG_COLLAR\n\1collarModule = new CollarModule();\n#endif|' "$MOD"
fi

# Node-wide hard cap at 1% duty cycle (Israel), shared with the base build.
RI="$MT/src/mesh/RadioInterface.cpp"
if ! grep -q DOG_DUTY_CYCLE_PERCENT "$RI"; then
    sed -i '/^float getEffectiveDutyCycle()/{n;s|^{$|{\n#ifdef DOG_DUTY_CYCLE_PERCENT\n    return DOG_DUTY_CYCLE_PERCENT;\n#endif|}' "$RI"
fi

INI="$MT/variants/nrf52840/heltec_mesh_node_t114/platformio.ini"
if ! grep -q dog-collar-t114 "$INI"; then
    cat >>"$INI" <<'INI'

[env:dog-collar-t114]
extends = env:heltec-mesh-node-t114
build_flags = ${env:heltec-mesh-node-t114.build_flags}
  -DDOG_COLLAR
  -DDOG_DUTY_CYCLE_PERCENT=1.0f
;  -DDOG_RX_DUTY              ; radio sleeps between base beacons (battery). Needs the matching base firmware.
;  -DCOLLAR_BUZZER_PIN=<pin>   ; set once the buzzer is wired
;  -DCOLLAR_VIBE_PIN=<pin>     ; set once the vibration motor driver is wired
INI
fi
[ "$(grep -c "ifdef DOG_COLLAR" "$MOD")" = 2 ] || { echo "Modules.cpp patch failed" >&2; exit 1; }
grep -q 'return DOG_DUTY_CYCLE_PERCENT' "$RI" || { echo "RadioInterface.cpp patch failed" >&2; exit 1; }
echo "OK: collar module wired into $MT"
