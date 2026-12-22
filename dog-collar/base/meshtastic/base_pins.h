// Heltec WiFi LoRa 32 V3 wiring for the base controller.
// Every pin here is a GUESS proposed on 2026-12-13 and not yet confirmed by the owner.
// Pins avoided: 8-14 (SX1262), 17/18/21 (OLED), 19/20 (USB), 0/3/45/46 (strapping),
// 35 (LED), 36 (Vext), 1/37 (battery ADC).
#pragma once

// Inputs (all with internal pull-up)
#define DOG_FENCE_POWER_PIN 7   // optocoupler on the Dogtrace DC adapter: powered = LOW
#define DOG_WIRE_BREAK_PIN 2    // optocoupler on the Dogtrace alarm LED/buzzer: alarm = LOW

#define DOG_WALK_BUTTON_PIN 4   // push button to GND, indoors: pauses the collar alarms for a walk

// Outputs (active HIGH into an NPN/MOSFET relay driver; a "low-level trigger"
// relay board would need these inverted)
#define DOG_TX_RELAY_PIN 38    // transmitter power relay; transmitter is wired to the NC contact
#define DOG_SIREN_RELAY_PIN 39 // 12 V buzzer/beacon
// Held energised while all is well and released to alarm, so a dead or unpowered base alarms too.
// Wire the NVR alarm-in through COM + NC, NVR input set to "normally open".
#define DOG_NVR_RELAY_PIN 40

// INA219 on the secondary I2C bus (Meshtastic's I2C_SDA1/I2C_SCL1 = GPIO 41/42)
#define DOG_INA219_ADDR 0x40
