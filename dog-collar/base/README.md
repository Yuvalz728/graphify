# Dog containment base controller (Heltec WiFi LoRa 32 V3)

A custom Meshtastic module that watches the Dogtrace d-fence 101 and the 12 V
supply, and talks to the collar over the private LoRa channel.

> **Hard rule:** this firmware never generates or triggers static correction. Only the
> Dogtrace kit does that. The base can only sound a siren, pulse the NVR, and hold the
> Dogtrace transmitter relay in its fail-safe (transmitter ON) position.

## What it does

```mermaid
flowchart LR
  P[Dogtrace power opto] --> L{BaseLogic}
  W[Wire-break opto] --> L
  I[INA219 12 V bus] --> L
  C[Collar outside or silent] --> L
  L -->|every 60 s| BEACON[BEACON]
  L -->|fault change / 15 min| STATUS[BASE_STATUS]
  L -->|wire break, fence power lost, collar breach| SIREN[Siren max 2 min + NVR 1 s pulse]
```

| Event | Radio | Siren | NVR pulse |
|---|---|---|---|
| Wire break (Dogtrace alarm LED/buzzer) | BASE_STATUS | yes | yes |
| Dogtrace transmitter power lost | BASE_STATUS | yes | yes |
| Collar says it is outside (ALERT, POSITION or HEARTBEAT) | (heard) | yes | yes |
| No collar message for 5.5 min (5 missed) | BASE_STATUS | yes | yes |
| Walk button pressed | BASE_STATUS | short chirp; collar alarms paused 60 min | no |
| Pressed again, or 60 min over | BASE_STATUS | 1 s chirp, then siren if he is still away | then yes |
| Collar has had no GPS for 1 h | BASE_STATUS | 1 s chirp | no |
| Base dead or without power | - | - | yes (relay releases) |
| Collar ALERT GPS fault | BASE_STATUS | no | no |
| Collar ALERT battery low | BASE_STATUS | 1 s chirp | no |
| Mains lost, battery low, INA219 error | BASE_STATUS | no | no |

Airtime: a node-wide hard cap of 1% per rolling hour (Meshtastic's own `Router::send`
check, forced to 1% by `-DDOG_DUTY_CYCLE_PERCENT=1.0f`). Beacons and heartbeats stop at
0.6% so alerts always have the remaining 0.4%. A beacon is ~0.26 s on air at SF9/125 kHz,
so 60 beacons an hour use about 43% of the 36 s budget.

## Wiring (all pins are guesses, see `meshtastic/base_pins.h`)

| Function | GPIO | Notes |
|---|---|---|
| Dogtrace power sense | 7 | opto on the Dogtrace adapter output, LOW = powered |
| Wire-break sense | 2 | opto/LDR on the Dogtrace alarm LED or buzzer, LOW = alarm |
| Transmitter relay | 38 | Dogtrace power through the **NC** contact. Never energised in v1 |
| Walk button | 4 | push button to GND, indoors |
| Siren relay (12 V buzzer/beacon) | 39 | active HIGH |
| NVR alarm-in relay | 40 | energised = OK, released 1 s = alarm. Wire COM + NC to the NVR, input set to normally open |
| INA219 | SDA 41 / SCL 42, 0x40 | Meshtastic's second I2C bus |

## Build and flash

```bash
git clone https://github.com/meshtastic/firmware.git && cd firmware
git submodule update --init
<this repo>/dog-collar/base/meshtastic/apply.sh .
# DOG_AUTH_KEY, DOG_BASE_NODE, DOG_COLLAR_NODE must be exported first: see ../SECURITY.md
pio run -e dog-base -t upload
openssl rand -base64 32   # channel PSK, once; keep it in your password manager, the collar needs the same key
<this repo>/dog-collar/base/config/radio-setup.sh /dev/ttyUSB0 base   # paste the PSK when asked; also locks remote access
```

## Tests

```bash
make -C dog-collar/base/test   # host unit tests of the decision logic
```

## Layout

| Path | What |
|---|---|
| `core/base_logic.*` | All decisions: debounce, faults, siren/NVR timing, what to send next. No hardware |
| `meshtastic/BaseControllerModule.*` | Reads pins and INA219, drives relays, sends/receives on PRIVATE_APP |
| `meshtastic/apply.sh` | Copies the module into a Meshtastic tree and adds the `dog-base` env |
| `config/radio-setup.sh` | Region, frequency, power, SF, private PSK, remote-access lock (base or collar) |
| `../shared/collar_proto.h` | Wire format shared with the collar |
