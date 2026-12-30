# Collar node firmware (Heltec Mesh Node T114)

> **Questions for you (nothing blocked tonight):**
> 1. **Battery:** Meshtastic keeps the receiver on all the time (~5 mA), about a week per charge. The build uses `-DDOG_RX_DUTY`, so the radio sleeps between base beacons (on ~10% of the time while idle, always on while tracking). Measure it with [../BENCH_TEST.md](../BENCH_TEST.md) step 4.
> 2. **Repo:** this lives in `graphify` under `dog-collar/` only because I can't create a repo unless you ask. Say "create dog-collar-firmware" and it moves.
> 3. **Buzzer and vibration pins:** the T114 has neither, so both are disabled (`-1`) until you wire them.

**Hard rule:** this firmware has no shock output, no pin, and no code path to one. Its only outputs are LoRa alerts, beeps and vibration.

## State machine

```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE: IDLE (GPS power off)
    CHECK: Spot check (GPS on ≤ 30 s, every 3 min, 1 min if last fix within 20 m of the wire)
    TRACKING: TRACKING (GPS on, fix needs HDOP ≤ 2.5 and ≥ 5 sats)
    IDLE --> CHECK: timer
    CHECK --> IDLE: fix inside the alarm line (fence + 30 m), or no fix in 30 s (3 in a row → GPS_FAULT)
    CHECK --> TRACKING: 2 fixes ≥ 10 s apart both past the alarm line → ALERT LEFT + beep/vibe
    IDLE --> TRACKING: GPS_ON [timeout min]
    IDLE --> TRACKING: 3 missed beacons, or 3 beacons < -110 dBm
    TRACKING --> TRACKING: good fix → geofence → ALERT + beep/vibe on breach; POSITION every 60 s (15 min if battery < 30%)
    TRACKING --> IDLE: no GPS_ON lock AND back inside the wire AND 5 steady beacons
```

## Files

| Path | What |
|---|---|
| `../shared/collar_proto.h` | Wire format shared with the base (port 256) |
| `core/` | Plain C++ logic: `geofence` (leaves at 30 m out, back at 5 m in), `airtime` (rolling 1 h, 1%), `collar_fsm`, `config.h` |
| `module/CollarModule.*` | Meshtastic glue: packets, GPS power, battery, buzzer, airtime |
| `module/zones.h` | Fence polygon in flash. Uses `zones_private.h` (your real corners, never in Git) when it exists, placeholders otherwise |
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
  --set device.role CLIENT_MUTE --set position.position_broadcast_smart_enabled false \
  --set position.gps_update_interval 5   # fixes must reach the module within the 30 s spot check
../base/config/radio-setup.sh <port> collar   # same PSK as the base; turns Bluetooth off and locks remote access
```

## Decisions I made (and why)

| Decision | Why |
|---|---|
| LoRa beacon every 60 s from the base, BLE not used yet | Agreed with the base thread. It's simpler to start with, and the base's BLE stays on, so a BLE scan can be added later |
| Only **direct** beacons count (no relays, no MQTT) | A relayed beacon doesn't prove the dog is near the base |
| `GPS_OFF` only releases the manual lock | A left or lost-base wake must not be cancelled by a stale command |
| Spot check uses a looser fix (HDOP ≤ 5, ≥ 4 sats) | The 30 m margin is bigger than that error; a strict fix would waste battery waiting |
| One fix outside, then no second fix → track anyway | Unsure is treated as "maybe left", never as "inside" |
| Alarm line is fence + 30 m while tracking too | A 5 m line gave false sirens from normal GPS wander |
| Message at least every 65 s | The base treats silence as an alarm. ~16 s of airtime an hour while idle |
| A fix more than 10 km from the farm counts as no fix | GPS spoofing (e.g. "you are in Beirut") must read as a GPS fault, not an escape. A spoof closer than 10 km still alarms |
| No house zone | It was only checked while tracking, and it is about as small as the GPS error. Dogtrace's inner loop covers the house |
| No fix within 5 min → `ALERT_GPS_FAULT`, keep trying | Sensor errors are faults (your rule) |
| Two airtime limits: app-level 36 s/h, and Meshtastic capped node-wide at 1% (`DOG_DUTY_CYCLE_PERCENT`) | The app limit keeps alerts ahead of positions. The node-wide cap covers everything else Meshtastic sends |
| Watchdog: Meshtastic's nRF52 hardware WDT (90 s) | Already in `main-nrf52.cpp`, so no second watchdog |
| GPS power through `gps->enable()/disable()` (VEXT, P0.21) | The T114 variant gates the L76K through VEXT, so no extra MOSFET needed |

## Not verified

- **Not built for the board.** The PlatformIO registry is blocked here. The core is tested, and the module only compile-checks against stubs that copy Meshtastic's names.
- Meshtastic's own GPS scheduler could still switch the GPS back on, or hold fixes back. Check on the bench (BENCH_TEST step 5).
- Spot-check battery cost (~35 mAh/day) assumes a few-second warm start, which needs the L76K's backup supply to stay up while VEXT is off. Unchecked on the T114.
- The HDOP unit (1/100) and the RSSI threshold need checking on site.
