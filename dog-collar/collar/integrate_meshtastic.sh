#!/usr/bin/env bash
# Copy the collar module into a meshtastic/firmware checkout and wire it in.
# Usage: ./integrate_meshtastic.sh /path/to/meshtastic-firmware
# Then:  cd /path/to/meshtastic-firmware && pio run -e dog-collar-t114 -t upload
# Tested against meshtastic/firmware 1620563 (2026-12-12). Safe to re-run.
set -euo pipefail
sed --version 2>/dev/null | grep -q GNU || { echo 'This needs GNU sed. On a Mac: brew install gnu-sed, then PATH="$(brew --prefix)/opt/gnu-sed/libexec/gnubin:$PATH" and run again.' >&2; exit 1; }
MT=${1:?path to meshtastic firmware checkout}
HERE=$(cd "$(dirname "$0")" && pwd)
DST="$MT/src/modules/dog_collar"

rm -rf "$DST" # drop files removed or renamed since the last run
mkdir -p "$DST/collar" "$DST/shared"
cp -r "$HERE/core" "$HERE/module" "$DST/collar/"
cp "$HERE"/../shared/*.h "$DST/shared/"

MOD="$MT/src/modules/Modules.cpp"
# Each patch has its own guard, so a run that stopped halfway is finished by the next one.
# Needs GNU sed. On macOS: brew install gnu-sed, then PATH="$(brew --prefix)/opt/gnu-sed/libexec/gnubin:$PATH".
if ! grep -q "CollarModule.h" "$MOD"; then
    sed -i.bak '0,/#include "configuration.h"/s||#include "configuration.h"\n#ifdef DOG_COLLAR\n#include "modules/dog_collar/collar/module/CollarModule.h"\n#endif|' "$MOD"
fi
if ! grep -q "new CollarModule" "$MOD"; then
    sed -i.bak 's|^\(\s*\)// new ReplyModule();|&\n#ifdef DOG_COLLAR\n\1collarModule = new CollarModule();\n#endif|' "$MOD"
fi

# Node-wide hard cap at 1% duty cycle (Israel), shared with the base build.
RI="$MT/src/mesh/RadioInterface.cpp"
if ! grep -q DOG_DUTY_CYCLE_PERCENT "$RI"; then
    sed -i.bak '/^float getEffectiveDutyCycle()/{n;s|^{$|{\n#ifdef DOG_DUTY_CYCLE_PERCENT\n    return DOG_DUTY_CYCLE_PERCENT;\n#endif|}' "$RI"
fi

INI="$MT/variants/nrf52840/heltec_mesh_node_t114/platformio.ini"
# The env block is always the last thing in this file: drop it and write it fresh, so flag changes reach old checkouts.
sed -i.bak '/^\[env:dog-collar-t114\]/,$d' "$INI" && rm -f "$INI.bak"
cat >>"$INI" <<'INI'

[env:dog-collar-t114]
extends = env:heltec-mesh-node-t114
build_flags = ${env:heltec-mesh-node-t114.build_flags}
  -DDOG_COLLAR
  -DDOG_DUTY_CYCLE_PERCENT=1.0f
  '-DDOG_AUTH_KEY="${sysenv.DOG_AUTH_KEY}"'  ; signing secret, same as the base. Never commit it.
  -DDOG_BASE_NODE=${sysenv.DOG_BASE_NODE}      ; collar obeys only this node
  -DDOG_COLLAR_NODE=${sysenv.DOG_COLLAR_NODE}
  -DDOG_READ_PROTECT                          ; lock the debug port so keys can't be read out (USB updates still work)
  -DDOG_RX_DUTY                               ; radio sleeps between base beacons (battery). Needs the matching base firmware.
;  -DCOLLAR_BUZZER_PIN=<pin>   ; set once the buzzer is wired
;  -DCOLLAR_VIBE_PIN=<pin>     ; set once the vibration motor driver is wired
INI
[ "$(grep -c "ifdef DOG_COLLAR" "$MOD")" = 2 ] || { echo "Modules.cpp patch failed" >&2; exit 1; }
grep -q 'return DOG_DUTY_CYCLE_PERCENT' "$RI" || { echo "RadioInterface.cpp patch failed" >&2; exit 1; }
rm -f "$MOD.bak" "$RI.bak"
echo "OK: collar module wired into $MT"
