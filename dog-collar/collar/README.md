# Collar node firmware (Heltec Mesh Node T114)

> **Questions for you (nothing blocked tonight):**
> 1. **Battery:** Meshtastic keeps the receiver on all the time (~5 mA), about a week per charge. Build with `-DDOG_RX_DUTY` and the radio sleeps between base beacons (on ~10% of the time while idle, always on while tracking). Measure it with [../BENCH_TEST.md](../BENCH_TEST.md) step 4.
> 2. **Repo:** this lives in `graphify` under `dog-collar/` only because I can't create a repo unless you ask. Say "create dog-collar-firmware" and it moves.
> 3. **Buzzer and vibration pins:** the T114 has neither, so both are disabled (`-1`) until you wire them.

**Hard rule:** this firmware has no shock output, no pin, and no code path to one. Its only outputs are LoRa alerts, beeps and vibration.

## State machine

```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE: IDLE (GPS power off)
    TRACKING: TRACKING (GPS on, fix needs HDOP ≤ 2.5 and ≥ 5 sats)
    IDLE --> TRACKING: GPS_ON [timeout min]
    IDLE --> TRACKING: GPS_WAKE, or beacon gate mask ≠ 0
    IDLE --> TRACKING: 3 missed beacons, or 3 beacons < -110 dBm
    TRACKING --> TRACKING: good fix → geofence → ALERT + beep/vibe on breach; POSITION every 60 s (15 min if battery < 30%)
    TRACKING --> IDLE: no GPS_ON lock AND gate closed + 2 min in range AND inside outer, not in house AND 5 steady beacons
```

## Files

| Path | What |
|---|---|
| `../shared/collar_proto.h` | Wire format shared with the base (port 256) |
| `core/` | Plain C++ logic: `geofence` (5 m hysteresis), `airtime` (rolling 1 h, 1%), `collar_fsm`, `config.h` |
| `module/CollarModule.*` | Meshtastic glue: packets, GPS power, battery, buzzer, airtime |
| `module/zones.h` | Fence and house polygons in flash. **Placeholder coordinates** |
| `test/` | `make` runs 11 logic tests and compile-checks the module against stubs |
| `integrate_meshtastic.sh` | Wires the module into a meshtastic/firmware checkout and adds env `dog-collar-t114` |

## Build and flash (on your PC)

```bash
git clone --recursive https://github.com/meshtastic/firmware.git mt
./integrate_meshtastic.sh mt
# DOG_AUTH_KEY, DOG_BASE_NODE, DOG_COLLAR_NODE must be exported first: see ../SECURITY.md
cd mt && pio run -e dog-collar-t114 -t upload
```

Then configure the radio once over USB with the [Meshtastic CLI](https://meshtastic.org/docs/software/python/cli/):

```bash
meshtastic --set lora.region SG_923 --set lora.use_preset false --set lora.bandwidth 125 \
  --set lora.spread_factor 9 --set lora.coding_rate 5 --set lora.tx_power 14 \
  --set lora.override_frequency 918.5 --set lora.override_duty_cycle false \
  --set device.role CLIENT_MUTE --set position.position_broadcast_smart_enabled false
../base/config/radio-setup.sh <port> collar   # same PSK as the base; turns Bluetooth off and locks remote access
```

## Decisions I made (and why)

| Decision | Why |
|---|---|
| LoRa beacon every 60 s from the base, BLE not used yet | Agreed with the base thread. It's simpler to start with, and the base's BLE stays on, so a BLE scan can be added later |
| Only **direct** beacons count (no relays, no MQTT) | A relayed beacon doesn't prove the dog is near the base |
| `GPS_OFF` only releases the manual lock | A gate or lost-base wake must not be cancelled by a stale command |
| Return to idle also requires "not in the house zone" | Safer than the spec's "inside outer" alone |
| No fix within 5 min → `ALERT_GPS_FAULT`, keep trying | Sensor errors are faults (your rule) |
| Two airtime limits: app-level 36 s/h, and Meshtastic capped node-wide at 1% (`DOG_DUTY_CYCLE_PERCENT`) | The app limit keeps alerts ahead of positions. The node-wide cap covers everything else Meshtastic sends |
| Watchdog: Meshtastic's nRF52 hardware WDT (90 s) | Already in `main-nrf52.cpp`, so no second watchdog |
| GPS power through `gps->enable()/disable()` (VEXT, P0.21) | The T114 variant gates the L76K through VEXT, so no extra MOSFET needed |

## Not verified

- **Not built for the board.** The PlatformIO registry is blocked here. The core is tested, and the module only compile-checks against stubs that copy Meshtastic's names.
- Meshtastic's own GPS scheduler could still switch the GPS back on. Check on the bench.
- The HDOP unit (1/100) and the RSSI threshold need checking on site.
