# Hardware

There are two versions of the hardware. The **bench rig** is what the firmware runs on today.
The **CAD design** in Fusion 360 is where the product is going.

## Bench rig: the dock (ESP32 #1, ESP32-WROOM-32 DevKit)

Pins as wired on the team's wiring sheet (section 7). The single source of truth is
[pins.h](https://github.com/EmaadAkhter/nexify-solar/blob/main/firmware/dock/include/pins.h): change a wire, change it there.

| Function | GPIO | Notes |
|---|---|---|
| I²C SDA / SCL | 21 / 22 | INA226 (0x40), ADS1115 (0x48), optional DS3231 clock (0x68) |
| 1-Wire | 4 | Both DS18B20 probes (panel back and air), 4.7 kΩ to 3.3 V |
| Dust sensor IR LED | 25 | Through a BC547, 1 kΩ base resistor. HIGH = LED on |
| Relay K1 | 26 | Panel to the 20 Ω load (NC) or to the tracer capacitor C1 (NO) |
| Tracer charge (Q1) / discharge (Q2) | 27 / 13 | MOSFET gates via 100 Ω, 10 kΩ pull-downs |
| Pump (Q3, IRLZ44N) | 16 | 1N4007 across the pump |
| Roller motor (L298N channel A) | 17 (PWM), 18, 19 | ENA jumper removed |
| Carriage drive (HG7881) | 23 (IA), 14 (IB) | All four IA joined, all four IB joined. GPIO 14 may twitch at boot (harmless) |
| Limit switch, park end / far end | 32 / 33 | COM → GND, NO → pin, internal pull-up. LOW = pressed |

ADS1115 channels: **A0** clean cell, **A1** twin cell, **A2** dust sensor, A3 spare.

Power: 12 V supply for the motors and pump, an LM2596 buck to 5 V for the ESP32's VIN. When
the board is on USB, disconnect the 5 V → VIN wire.

## Bench rig: the control box (ESP32 #2)

| Function | GPIO |
|---|---|
| 2.8" ILI9341 TFT (SPI) | MISO 19, MOSI 23, SCLK 18, CS 15, DC 2, RST 4 |
| Touch (XPT2046) | CS 5 |
| "Clean now" button | 32 (to GND, internal pull-up) |
| "Mode / screen" button | 33 (to GND, internal pull-up). Hold at power-up for touch calibration |

The box talks to the dock over **ESP-NOW**, paired with X25519 and with every command signed.
It needs no Wi-Fi of its own.

## Optional: DS3231 clock module

About ₹150, on the dock's I²C wires (3.3 V, GND, SDA 21, SCL 22). It keeps the time through
power cuts when there's no internet. See [[Night safety and the clock]] for the coin-cell note.

## The CAD design

From the team's Fusion 360 work (`SolarRobotCAD_All`, version 8):

| | |
|---|---|
| Panel | 1 module, 1000 × 670 mm, tilted 18° |
| Rails | 2 × 2040 aluminium, 1595 mm |
| Carriage | 780 mm 2040 beam, drive wheels and V-guide rollers, 6.07 kg (target ≤ 7 kg) |
| Brush | Ø 70 mm, 71 bristle discs |
| Water | 0.47 L tank on the carriage, 5 L reservoir under the dock with a refill pump |
| Reference zone | Twin cell, clean cell under a servo flip lid, dust coupon with optics |
| Stress check | 36 N wind load on the reference plate: 2.48 MPa peak, safety factor about 111 |

What the CAD adds over the bench rig (and still needs firmware for): a battery-powered
carriage with its own ESP32, charged through dock contacts; the servo lid on the clean cell;
water on the carriage with refill at the dock; a drip tray with leak probes.

## Files

| What | Where |
|---|---|
| Fusion 360 and STEP assembly, parametric build script | [hardware/cad](https://github.com/EmaadAkhter/nexify-solar/tree/main/hardware/cad) |
| Electronics schematic | [hardware/electronics](https://github.com/EmaadAkhter/nexify-solar/tree/main/hardware/electronics) |
| FEA, mass and interference reports | [hardware/analysis](https://github.com/EmaadAkhter/nexify-solar/tree/main/hardware/analysis) |
| Renders, videos, 33 bench photos | [hardware/renders](https://github.com/EmaadAkhter/nexify-solar/tree/main/hardware/renders), [hardware/media](https://github.com/EmaadAkhter/nexify-solar/tree/main/hardware/media), [hardware/bench-photos](https://github.com/EmaadAkhter/nexify-solar/tree/main/hardware/bench-photos) |
| Wiring diagrams and purchase list (PDF) | [docs/hardware](https://github.com/EmaadAkhter/nexify-solar/tree/main/docs/hardware) |
| Full notes | [hardware/README.md](https://github.com/EmaadAkhter/nexify-solar/blob/main/hardware/README.md) |
