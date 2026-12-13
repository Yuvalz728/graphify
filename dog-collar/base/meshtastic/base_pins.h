// Heltec WiFi LoRa 32 V3 wiring for the base controller.
// Every pin here is a GUESS proposed on 2026-12-13 and not yet confirmed by the owner.
// Pins avoided: 8-14 (SX1262), 17/18/21 (OLED), 19/20 (USB), 0/3/45/46 (strapping),
// 35 (LED), 36 (Vext), 1/37 (battery ADC).
#pragma once

// Inputs (all with internal pull-up)
#define DOG_GATE_PINS {4, 5, 6} // NC reed to GND: closed = LOW, open or cut wire = HIGH
#define DOG_GATE_COUNT 3        // GUESS: 3 gates
#define DOG_FENCE_POWER_PIN 7   // optocoupler on the Dogtrace DC adapter: powered = LOW
#define DOG_WIRE_BREAK_PIN 2    // optocoupler on the Dogtrace alarm LED/buzzer: alarm = LOW

// Outputs (active HIGH into an NPN/MOSFET relay driver; a "low-level trigger"
// relay board would need these inverted)
#define DOG_TX_RELAY_PIN 38    // transmitter power relay; transmitter is wired to the NC contact
#define DOG_SIREN_RELAY_PIN 39 // 12 V buzzer/beacon
#define DOG_NVR_RELAY_PIN 40   // dry contact to NVR alarm-in

// INA219 on the secondary I2C bus (Meshtastic's I2C_SDA1/I2C_SCL1 = GPIO 41/42)
#define DOG_INA219_ADDR 0x40
