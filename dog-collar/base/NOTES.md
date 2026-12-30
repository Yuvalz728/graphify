# Base controller: overnight notes (2026-12-13)

**No open question blocks you.** Everything below was decided by me and can be changed.

## ☕ Start here

1. Read the **Guesses** table and fix any pin or threshold that's wrong (`meshtastic/base_pins.h`, `core/base_logic.h` `Config`).
2. `make -C dog-collar/base/test` → should print `all base logic tests passed`.
3. Flash: see README "Build and flash". Use the **same PSK** on base and collar.

## Done

| ✓ | What | Where |
|---|---|---|
| ✓ | Decision logic: gates, Dogtrace health, 12 V, siren/NVR timing, what to send | `core/base_logic.*` |
| ✓ | 10 host unit tests (ASan + UBSan), all passing | `test/` |
| ✓ | Meshtastic module: GPIO, INA219, relays, PRIVATE_APP send/receive | `meshtastic/BaseControllerModule.*` |
| ✓ | Install script into a Meshtastic tree + `dog-base` env | `meshtastic/apply.sh` |
| ✓ | Node-wide hard 1% airtime cap (one-line patch, same as collar) | `apply.sh` step 2 |
| ✓ | Radio setup: SG_923, 918.5 MHz, 14 dBm, 125 kHz, SF9, private PSK | `config/radio-setup.sh` |
| ✓ | Protocol identical to the collar's (`shared/collar_proto.h`, copied verbatim) | `../shared/` |

## Not verified

- **Firmware build** status is in the "Build" section below.
- Nothing has run on real hardware.

## Guesses (unconfirmed)

| Item | Guess | Why |
|---|---|---|
| Gates | 3, GPIO 4/5/6, NC reed to GND | free header pins, not strapping/USB/LoRa/OLED |
| Dogtrace power sense | opto on its adapter, GPIO 7 | d-fence 101 has no data output |
| Wire break sense | opto/LDR on its alarm LED or buzzer, GPIO 2 | same reason; filter treats a blinking LED as one alarm |
| Relays | GPIO 38 TX, 39 siren, 40 NVR, active HIGH | relay boards with "low level trigger" need inverting |
| INA219 | on 12 V battery, SDA 41 / SCL 42, 0x40 | Meshtastic's second I2C bus |
| Mains present | bus ≥ 13.2 V (charger float); lost < 13.0 V | one INA219, no separate mains input |
| Battery low | < 11.8 V, clear ≥ 12.2 V | lead-acid ~40% |
| Beacon | LoRa every 60 s + Meshtastic's normal BLE advertising | agreed with collar thread |

## Decisions I made (and why)

- **Transmitter relay is never energised in v1.** Fail-safe wiring (NC contact) keeps the Dogtrace ON; no remote "transmitter off" command until you ask for one. Smallest safe behaviour.
- **Gate open ≠ siren.** People open gates daily. It sends GPS_WAKE only. Siren + NVR are for wire break, Dogtrace power loss, and collar breach alerts.
- **Siren max 2 min per new alarm**, then silent (fault still reported). Avoids an all-night siren.
- **Airtime:** used Meshtastic's own rolling-hour TX meter instead of writing a second limiter. Forced to 1% node-wide; beacons/heartbeats stop at 0.6% so alerts keep 0.4%.
- **Watchdog:** Meshtastic already runs the ESP32 task watchdog on the main loop (90 s, panic + reboot). The module never blocks, and a crash leaves the transmitter ON by wiring.
- **Repo:** code lives in this graphify fork under `dog-collar/` on branch `claude/project-thread-bdsjon` (collar on `claude/project-thread-ipq8u7`). Moving to a dedicated repo is a copy of the folder.

## Known limits

- A send dropped by the Router's duty-cycle check is not retried; gate state still repeats in every beacon.
- If any other Meshtastic module transmits a lot, it shares the same 1% cap (radio-setup.sh turns off telemetry and slows nodeinfo).

## Build

| Check | Result |
|---|---|
| Host unit tests (`make -C test`) | ✅ 10/10 pass, ASan + UBSan clean |
| `apply.sh` on Meshtastic `develop` @ 1620563 (2026-12-12) | ✅ applies, idempotent on re-run |
| Syntax compile of `BaseControllerModule.cpp`, patched `Modules.cpp`, `RadioInterface.cpp` against real Meshtastic headers (portduino) | ✅ no errors, no warnings in our code |
| Full `pio run -e dog-base` (ESP32-S3 binary) | ❌ not run: this cloud sandbox can't reach the PlatformIO and Espressif component registries. **Run it on your PC first thing.** |

If the ESP32 build fails, it's most likely `Wire1` (ESP32-only, fine on Heltec V3) or an include path; paste the error and I'll fix it.
