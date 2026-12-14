#!/usr/bin/env bash
# One-time radio settings for a dog-collar node (base or collar), over USB, using the
# official Meshtastic CLI (pip install meshtastic).
#   ./radio-setup.sh <serial-port>        (asks for the PSK, so it stays out of shell history)
#   PSK: generate ONCE with `openssl rand -base64 32` and use the same value on both nodes.
# Israel: 915-920 MHz only, never 868. 918.5 MHz sits inside SG_923 (917-925 MHz).
set -euo pipefail
PORT=${1:?usage: radio-setup.sh <serial-port>}
PSK=${2:-}
if [ -z "$PSK" ]; then read -rsp "Channel PSK (base64): " PSK; echo; fi
[ -n "$PSK" ] || { echo "no PSK given" >&2; exit 1; }

meshtastic --port "$PORT" \
  --set lora.region SG_923 \
  --set lora.use_preset false \
  --set lora.bandwidth 125 \
  --set lora.spread_factor 9 \
  --set lora.coding_rate 5 \
  --set lora.override_frequency 918.5 \
  --set lora.tx_power 14 \
  --set lora.override_duty_cycle false \
  --set device.rebroadcast_mode LOCAL_ONLY \
  --set device.node_info_broadcast_secs 10800 \
  --set telemetry.device_update_interval 0

# Private channel 0 with a 256-bit key. Never leave the node on the default public key:
# Meshtastic refuses some sends there and anyone nearby could read alerts.
meshtastic --port "$PORT" --ch-index 0 --ch-set name dogfence --ch-set psk "base64:$PSK"

meshtastic --port "$PORT" --info | grep -E '"(region|overrideFrequency|txPower|spreadFactor|bandwidth)"' || true
