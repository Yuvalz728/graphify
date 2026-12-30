# Security: who can command the base and collar

Chosen by the owner on 2026-12-16 (questionnaire). Secure boot (#8) was declined: it can never be undone.
Our firmware has no shock output at all. Only the Dogtrace kit can correct.

| # | Protection | Where |
|---|---|---|
| 1 | Collar obeys only the base's node number | `collar/module/CollarModule.cpp` `handleReceived` |
| 2 | Base takes alerts only from the collar, and GPS ON/OFF only from the phone connected to it (Bluetooth/USB), never over the air | `base/meshtastic/BaseControllerModule.cpp` `handleReceived` |
| 3 | Every frame is signed (HMAC-SHA256, 8-byte tag) with a counter that only goes up; old or replayed frames are dropped | `shared/collar_auth.h`, tests in `shared/test` |
| 4 | No remote admin over the radio | `base/config/radio-setup.sh` |
| 5 | Collar Bluetooth off; base Bluetooth uses a random PIN shown on its screen | `base/config/radio-setup.sh` |
| 6 | Base Wi-Fi and MQTT off (Wi-Fi's API has no password) | `base/config/radio-setup.sh` |
| 7 | Collar debug port locked (nRF52840 APPROTECT) so keys can't be read out | `-DDOG_READ_PROTECT`, `CollarModule::enableReadProtect` |
| 9 | Collar sends a signed message at least every 65 s; after 5.5 min of silence (5 missed) the base raises `F_COLLAR_SILENT` and sounds the siren + NVR. The walk button (inside the house, GPIO 4) pauses collar alarms for 60 min: anyone who can press it can do that | `CollarModule::runOnce`, `base/core/base_logic.cpp` |

## Setup (once, on your PC)

1. Read both node numbers. Flash stock Meshtastic on each board (or any build), then
   `meshtastic --port <port> --info` and note `myNodeNum` (hex like `0xa1b2c3d4`; the `!a1b2c3d4` id is the same number).
2. Make the signing secret and keep it in your password manager, next to the channel PSK:
   ```bash
   export DOG_AUTH_KEY=$(openssl rand -hex 32)   # same value for both boards
   export DOG_BASE_NODE=0x........  DOG_COLLAR_NODE=0x........
   ```
   The build stops with an error if any of these is missing. Never commit them.
3. Build and flash both boards (see `base/README.md` and `collar/README.md`).
4. Lock each board over USB:
   ```bash
   dog-collar/base/config/radio-setup.sh /dev/ttyUSB0 base
   dog-collar/base/config/radio-setup.sh /dev/ttyACM0 collar
   ```
   It stops with `NOT LOCKED` if a setting didn't stick.

The first boot of the collar locks its debug port and reboots once. USB updates keep working.

## Good to know

- Replacing a board changes its node number: rebuild the other board with the new number.
- Reflashing one board with a new `DOG_AUTH_KEY` means reflashing the other with the same key.
- **Collar lost or stolen:** make a new channel PSK and a new `DOG_AUTH_KEY`, then reflash the base and the replacement collar.
  The debug-port lock stops a plug-in debugger, but older nRF52840 chips (build codes AAB0-AAF0) can still be glitched in a lab.
- Changing collar settings needs a USB cable (Bluetooth is off).
- Remote GPS ON/OFF from a phone paired to *another* node is refused by design. Pair the phone with the base.
- `F_COLLAR_SILENT` shows in the `BASE_STATUS` fault mask like the other faults. It doesn't send the phone a readable text yet.
- After a collar reboot, up to 32 recent base beacons could be replayed once each (counters are saved every 32 beacons to spare the flash). Commands and alerts are saved every time.
