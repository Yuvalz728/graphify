# Bench test: base + collar

Flash both from this branch. Same PSK on both. The collar is built with `-DDOG_RX_DUTY` (on by default). The base must run this branch too: it relays GPS_ON/GPS_OFF after its beacons.
**Siren unplugged** until the relay polarity is checked (step 2).

| # | Do | Expect | ✓ |
|---|---|---|---|
| 1 | Power the base, watch its serial log | `DogBase: init`, then a beacon every 60 s | ☐ |
| 2 | Meter on the siren relay output | Off at boot. If it is on, the relay is "low level trigger": tell me | ☐ |
| 3 | Power the collar on USB, idle 5 min next to the base | Log shows beacons heard; GPS stays off | ☐ |
| 4 | Collar on battery through a USB power meter, idle 30 min | Write the number down. Expect roughly 3-9 mA with GPS checks (1 per minute near the wire), so about 12-36 days on 3000 mAh | ☐ |
| 5 | Collar idle outdoors, watch its log | GPS on every **3 min**, off again within ~30 s once it has a fix | ☐ |
| 6 | Walk the collar 40 m past the wire (or move the fence in `zones_private.h`) | Within ~3 min: `ALERT` code 5 (LEFT), base siren + NVR, collar starts streaming positions | ☐ |
| 7 | Send GPS_ON 1 min from the phone (below) | Base log: `relaying 0x10`; collar GPS on within 70 s, off ~1 min later | ☐ |
| 8 | Unplug the base | Collar GPS on after 3 missed beacons (~3–4 min) | ☐ |
| 9 | Short the wire-break input | Siren relay on for 2 min, NVR pulse 1 s | ☐ |
| 9a | Collar off for 6 min | Siren 2 min + NVR after ~5.5 min; both stop when it is back on | ☐ |
| 9b | Press the walk button, then repeat 9a | Short chirp, no siren. Press again: long chirp, siren if the collar is still off | ☐ |
| 9c | Unplug the base completely | NVR alarm (relay releases). Check it also clears on power-up | ☐ |
| 10 | Pull mains (12 V on battery) | BASE_STATUS with the mains-lost fault | ☐ |

## Sending GPS_ON / GPS_OFF from a computer

With the [Meshtastic Python CLI](https://meshtastic.org/docs/software/python/cli/) installed and the phone or laptop connected to the **base** node:

```bash
# GPS_ON for 60 minutes (bytes: type 0x10, seq 0, timeout 60 as 3C 00); use 0 for "until GPS_OFF"
python3 -c "import meshtastic.serial_interface as s; i=s.SerialInterface(); i.sendData(bytes([0x10,0,0x3C,0]), portNum=256); i.close()"
# GPS_OFF
python3 -c "import meshtastic.serial_interface as s; i=s.SerialInterface(); i.sendData(bytes([0x11,0]), portNum=256); i.close()"
```

The base re-sends the command right after each of its next 3 beacons, when the sleeping collar is listening.

## If something fails

- **Step 4 too high:** paste the number. Check the log for `SX126x entering sleep mode` every second while idle.
- **Step 5: no fix in 30 s:** check the log for GPS sentences; raise `CHECK_FIX_TIMEOUT_MS`. Tell me how long the fix took.
- **Step 7 slow or missed:** widen `RX_LEAD_MS` / `RX_TAIL_MS` in `collar/core/config.h`.
- **Anything odd:** rebuild the collar without `-DDOG_RX_DUTY`, which is the old always-listening behaviour.
