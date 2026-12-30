#!/usr/bin/env bash
# Adds the dog base controller to a Meshtastic firmware checkout.
#   ./apply.sh /path/to/meshtastic/firmware
#   cd /path/to/meshtastic/firmware && pio run -e dog-base -t upload
# Re-running is safe: files are re-copied, patches are applied once.
set -euo pipefail
sed --version 2>/dev/null | grep -q GNU || { echo 'This needs GNU sed. On a Mac: brew install gnu-sed, then PATH="$(brew --prefix)/opt/gnu-sed/libexec/gnubin:$PATH" and run again.' >&2; exit 1; }
MFW=${1:?usage: apply.sh <meshtastic-firmware-dir>}
HERE=$(cd "$(dirname "$0")" && pwd)
DC=$(cd "$HERE/../.." && pwd) # dog-collar/

test -f "$MFW/src/modules/Modules.cpp" || { echo "not a Meshtastic firmware tree: $MFW" >&2; exit 1; }

dst="$MFW/src/dog-collar"
rm -rf "$dst/base" "$dst/shared" # drop files removed or renamed since the last run
mkdir -p "$dst/shared" "$dst/base/core" "$dst/base/meshtastic"
cp "$DC"/shared/*.h "$dst/shared/"
cp "$DC/base/core/base_logic."* "$DC/base/core/frame.h" "$dst/base/core/"
cp "$HERE/BaseControllerModule."* "$HERE/base_pins.h" "$dst/base/meshtastic/"

# 1. Register the module (only in builds with -DDOG_BASE_CONTROLLER).
mods="$MFW/src/modules/Modules.cpp"
# Each patch has its own guard, so a run that stopped halfway is finished by the next one.
# Needs GNU sed. On macOS: brew install gnu-sed, then PATH="$(brew --prefix)/opt/gnu-sed/libexec/gnubin:$PATH".
if ! grep -q "BaseControllerModule.h" "$mods"; then
    sed -i.bak '0,/^#include "configuration.h"/s//#include "configuration.h"\n#ifdef DOG_BASE_CONTROLLER\n#include "dog-collar\/base\/meshtastic\/BaseControllerModule.h"\n#endif/' "$mods"
fi
if ! grep -q "new BaseControllerModule" "$mods"; then
    sed -i.bak 's|^    // new ReplyModule();|    // new ReplyModule();\n#ifdef DOG_BASE_CONTROLLER\n    baseControllerModule = new BaseControllerModule();\n#endif|' "$mods"
fi
grep -q "BaseControllerModule.h" "$mods" && grep -q "new BaseControllerModule" "$mods" || { echo "Modules.cpp patch failed" >&2; exit 1; }

# 2. Node-wide hard duty-cycle cap: Router::send refuses any packet once the
#    rolling-hour TX share passes this, whatever module sent it.
radio="$MFW/src/mesh/RadioInterface.cpp"
if ! grep -q DOG_DUTY_CYCLE_PERCENT "$radio"; then
    sed -i.bak '/^float getEffectiveDutyCycle()$/{n;s|^{$|{\n#ifdef DOG_DUTY_CYCLE_PERCENT\n    return DOG_DUTY_CYCLE_PERCENT;\n#endif|}' "$radio"
fi
grep -q "return DOG_DUTY_CYCLE_PERCENT" "$radio" || { echo "RadioInterface.cpp patch failed" >&2; exit 1; }

# 3. Build environment.
ini="$MFW/variants/esp32s3/heltec_v3/platformio.ini"
# The env block is always the last thing in this file: drop it and write it fresh, so flag changes reach old checkouts.
sed -i.bak '/^\[env:dog-base\]/,$d' "$ini" && rm -f "$ini.bak"
if ! grep -q "env:dog-base" "$ini"; then
    cat >>"$ini" <<'EOF'

[env:dog-base]
extends = env:heltec-v3
build_flags =
  ${env:heltec-v3.build_flags}
  -D DOG_BASE_CONTROLLER
  -D DOG_DUTY_CYCLE_PERCENT=1.0f
  '-DDOG_AUTH_KEY="${sysenv.DOG_AUTH_KEY}"'
  -D DOG_BASE_NODE=${sysenv.DOG_BASE_NODE}
  -D DOG_COLLAR_NODE=${sysenv.DOG_COLLAR_NODE}
EOF
fi
rm -f "$mods.bak" "$radio.bak"
echo "dog base controller applied to $MFW. Build: pio run -e dog-base"
