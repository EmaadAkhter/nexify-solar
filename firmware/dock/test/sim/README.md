# Whole-device simulation

The real dock firmware (everything in `src/` and `lib/` except OTA and MQTT) runs unchanged on
a PC. Underneath it, everything it touches is simulated:

| Part | Simulated as |
|---|---|
| ESP32 | `millis()`, `delay()`, the robot and watchdog FreeRTOS tasks (coroutines), pins, PWM, the serial console, `ESP.restart()`, reset reasons, RTC memory, the clock `time()` reads |
| INA226 | Register by register: config, shunt (2.5 µV LSB), bus at IN− (1.25 mV LSB), die ID, conversion times and averaging, noise. A shunt 2% off its marked value, so `cal current` matters |
| ADS1115 | Single-shot conversions with the OS bit, gains, data rates, noise. A0 clean cell (3% gain error), A1 twin cell (5% low), A2 the dust photodiode, seen only while the IR LED (pin 25) is on |
| DS18B20 | Two probes, ROM codes, 750 ms conversions, 85 °C before the first one. The panel probe follows the sun with a 5-minute lag |
| DS3231 | BCD time registers in UTC, control and status (OSF, EOSC). Keeps time on its coin cell, or starts again at 2000-01-01 without one |
| Relay K1, tracer | Active-low relay board (or active-high) with 6 ms contact travel, Q1, Q2, 9400 µF C1, R3 10 Ω, 10 kΩ bleeder. C1 charges from the panel's real I–V curve |
| Panel | Two 18-cell substrings with bypass diodes, single-diode model with series and shunt resistance, temperature. Its parameters differ from `config.h` on purpose |
| Carriage | 1.37 m rail, speed from the PWM duty, motor lag, both limit switches, end stops 12 mm past them, a jam anywhere along the rail. Brush and pump clean (and wet) whatever they pass over |
| Sun and sky | NOAA sun position for Mumbai, hazy clear sky, passing clouds, overcast days, a pole shadow |
| Dust | Builds up on the panel, the twin cell and the dust coupon; loose dust brushes off, sticky dust needs water |
| Network | Wi-Fi and the setup hotspot, internet time, the Nexify API (checks every HMAC signature and timestamp, like the real backend; sends web-console commands back), Open-Meteo, NVS, LittleFS |

The physics is written from datasheets and the wiring sheet, not from the firmware, so the
firmware is checked against something independent.

Each scenario brings up a correctly wired dock the way `UPLOADING.md` says (scan, relay click,
jogs, brush, pump, probe check, provisioning, `cal current`, `cal cells`, `cal panel`,
`cal clean`), then lives through days of sun, cloud, dust and faults. Throughout, it checks that
the dock never cleans at night, never calls dust in the dark, never drives both motor inputs at
once, stops at its switches without hitting the end stops, never runs the pump more than 30 s,
and that the loop watchdog never fires.

## Run it

From `firmware/dock`, after `pio run` has fetched ArduinoJson (or set `ARDUINOJSON`):

```
test/sim/run.sh             # all scenarios, in parallel (about 1.5 min on 8 cores)
test/sim/run.sh -l          # list them
test/sim/run.sh -v shade    # one scenario, printing what the dock prints on its serial port
```

Needs g++ (C++17) and `libmbedtls-dev` (mbedTLS 2.28, as on Ubuntu 24.04).

## Files

- `sim.h`: what scenarios can see and change (the world, the server, running, checks)
- `sim_core.cpp`: time, tasks, pins, PWM, serial, ESP32 system calls
- `sim_world.cpp`: the physics and the I²C chips
- `sim_net.cpp`: Wi-Fi, internet time, the API, Open-Meteo, NVS, LittleFS
- `harness.cpp`: boots (each in its own process, so a restart starts every static fresh) and the runner
- `scenarios.cpp`: the scenarios
- `stub/`: the Arduino and ESP-IDF headers the firmware includes

What it doesn't cover: the control box and ESP-NOW, MQTT and over-the-air updates (stubbed),
and real hardware timing beyond the I²C bus. Passing here says the firmware is right if the
wiring is right and the parts behave like their datasheets; it does not replace a test on the
real dock.
