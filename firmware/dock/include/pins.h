// pins.h — ESP32 #1 (dock), ESP32-WROOM-32 DevKit.
// Every pin here matches section 7 of "Team Nexify: wiring and circuit
// diagrams" (9 Dec 2026) and the "Dock Board Hole by Hole" guide (the 9 × 15 cm
// board, docs/hardware). Change a wire → change it here, nowhere else.
#pragma once

// I²C bus: INA226 (0x40) + ADS1115 (0x48) + optional DS3231 clock (0x68)
#define PIN_I2C_SDA        21
#define PIN_I2C_SCL        22
#define I2C_ADDR_INA226    0x40
#define I2C_ADDR_ADS1115   0x48   // ADDR tied to GND
#define I2C_ADDR_DS3231    0x68   // clock module, on the same four wires (VCC 3.3 V)

// 1-Wire: both DS18B20 probes (panel back + air), 4.7 kΩ to 3.3 V
#define PIN_ONEWIRE        4

// Dust sensor IR LED, through BC547 base 1 kΩ (HIGH = LED on). LED+ via 100 Ω from 5 V;
// the phototransistor SIG goes to ADS1115 A2 with a 10 kΩ pull-up to 3.3 V.
#define PIN_DUST_LED       25

// I–V tracer
#define PIN_RELAY_K1       26   // J3 IN; relay module on 5 V. panel → load (NC) or → C1 (NO)
#define PIN_TRACER_CHARGE  27   // Q1 gate via 100 Ω, 10 kΩ pull-down
#define PIN_TRACER_DISCH   13   // Q2 gate via 100 Ω, 10 kΩ pull-down

// Pump through Q3 (IRLZ44N), 1N4007 across the pump
#define PIN_PUMP           16

// Roller (brush) motor on L298N channel A (J-header to the off-board L298N). ENA jumper removed.
#define PIN_ROLLER_EN      17   // PWM speed
#define PIN_ROLLER_IN1     18
#define PIN_ROLLER_IN2     19

// Carriage drive: L9110S (same chip as the HG7881) on J9, all four IA joined, all four IB joined
#define PIN_DRIVE_IA       23
#define PIN_DRIVE_IB       14   // may twitch at boot (harmless, per wiring notes)

// Limit switches on J7: COM → GND, NO → pin, internal pull-up. LOW = pressed.
#define PIN_LIMIT_PARK     32   // SW1, home / park end (dock)
#define PIN_LIMIT_FAR      33   // SW2, far end

// ADS1115 channels
#define ADS_CH_CLEAN_CELL  0
#define ADS_CH_TWIN_CELL   1
#define ADS_CH_DUST        2
// A3 spare

// LEDC (PWM) channels, used on Arduino-ESP32 2.x
#define LEDC_CH_DRIVE_IA   0
#define LEDC_CH_DRIVE_IB   1
#define LEDC_CH_ROLLER     2
