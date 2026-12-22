#!/usr/bin/env bash
# One-time radio settings for a dog-collar node (base or collar), over USB, using the
# official Meshtastic CLI (pip install meshtastic).
#   ./radio-setup.sh <serial-port> base|collar   (asks for the PSK, so it stays out of shell history)
#   PSK: generate ONCE with `openssl rand -base64 32` and use the same value on both nodes.
# Israel: 915-920 MHz only, never 868. 918.5 MHz sits inside SG_923 (917-925 MHz).
set -euo pipefail
PORT=${1:?usage: radio-setup.sh <serial-port> base|collar}
ROLE=${2:?usage: radio-setup.sh <serial-port> base|collar}
[ "$ROLE" = base ] || [ "$ROLE" = collar ] || { echo "role must be base or collar" >&2; exit 1; }
PSK=${3:-}
if [ -z "$PSK" ]; then read -rsp "Channel PSK (base64): " PSK; echo; fi
[ -n "$PSK" ] || { echo "no PSK given" >&2; exit 1; }

# CLIENT_MUTE: neither node repeats the other's packets. A repeating base would spend its 1% airtime on the
# collar's positions, stop its beacons, and leave the collar tracking until it is flat.
meshtastic --port "$PORT" \
  --set lora.region SG_923 \
  --set lora.use_preset false \
  --set lora.bandwidth 125 \
  --set lora.spread_factor 9 \
  --set lora.coding_rate 5 \
  --set lora.override_frequency 918.5 \
  --set lora.tx_power 14 \
  --set lora.override_duty_cycle false \
  --set device.role CLIENT_MUTE \
  --set device.rebroadcast_mode LOCAL_ONLY \
  --set device.node_info_broadcast_secs 10800 \
  --set telemetry.device_update_interval 0

# Private channel 0 with a 256-bit key. Never leave the node on the default public key:
# Meshtastic refuses some sends there and anyone nearby could read alerts.
meshtastic --port "$PORT" --ch-index 0 --ch-set name dogfence --ch-set psk "base64:$PSK"

# Lock remote access. Settings change only over USB, or over Bluetooth on the base.
#  - no remote admin over the radio: legacy admin channel off (admin keys stay empty, the default)
#  - Wi-Fi off: its API (TCP 4403) and web page have no password; MQTT off: no internet bridge
#  - collar: Bluetooth off (also saves battery); base: new random PIN on the OLED for each pairing
if [ "$ROLE" = collar ]; then BT=(--set bluetooth.enabled false); else BT=(--set bluetooth.enabled true --set bluetooth.mode RANDOM_PIN); fi
meshtastic --port "$PORT" \
  --set security.admin_channel_enabled false \
  --set security.is_managed false \
  --set network.wifi_enabled false \
  --set mqtt.enabled false \
  "${BT[@]}"
meshtastic --port "$PORT" --ch-index 0 --ch-set uplink_enabled false --ch-set downlink_enabled false

# Read back and refuse to finish if anything is still open.
want=('device.role=(CLIENT_MUTE|: 1)$' 'network.wifi_enabled=: False' 'mqtt.enabled=: False' 'security.admin_channel_enabled=: False')
if [ "$ROLE" = collar ]; then want+=('bluetooth.enabled=: False'); else want+=('bluetooth.enabled=: True' 'bluetooth.mode=(RANDOM_PIN|: 0)$'); fi
for kv in "${want[@]}"; do
  got=$(meshtastic --port "$PORT" --get "${kv%%=*}" | tail -1) || got="(read failed)"
  echo "$got" | grep -qiE "${kv#*=}" || { echo "NOT LOCKED: ${kv%%=*} -> $got" >&2; exit 1; }
done
echo "Remote access locked ($ROLE)."

meshtastic --port "$PORT" --info | grep -E '"(region|overrideFrequency|txPower|spreadFactor|bandwidth)"' || true
