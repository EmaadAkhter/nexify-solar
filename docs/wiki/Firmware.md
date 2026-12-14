# Firmware

Both boards are **ESP32-WROOM-32 DevKits** programmed with PlatformIO (Arduino framework,
`espressif32@^6.9`). How to upload: [[Flashing and bring-up]].

| Folder | Board | What it does |
|---|---|---|
| [firmware/dock](https://github.com/EmaadAkhter/nexify-solar/tree/main/firmware/dock) | ESP32 #1 | Sensors, I-V tracer, decision engine, robot, Wi-Fi uploads, OTA, MQTT, clock |
| [firmware/controlbox](https://github.com/EmaadAkhter/nexify-solar/tree/main/firmware/controlbox) | ESP32 #2 | Indoor screen with two buttons: verdict, Clean now, Stop, pairing, claim QR |
| [firmware/common](https://github.com/EmaadAkhter/nexify-solar/tree/main/firmware/common) | both | Radio messages and crypto (X25519 pairing, HMAC signing) |
| [firmware/arduino-sketches](https://github.com/EmaadAkhter/nexify-solar/tree/main/firmware/arduino-sketches) | — | The team's original standalone Arduino IDE sketches, for comparison |

## How the dock firmware is organised

- **`lib/nexify_core/`**: plain C++ with no Arduino code, tested on a PC. It holds the panel model,
  sun position and clear-sky model, I-V analysis, the decision engine (`diagnosis.cpp`),
  the DS3231 date maths, the clock-vs-daylight check and dusk detection.
- **`src/`**: the board code.
  - `app.cpp`: sense, decide, record.
  - `robot.cpp`: the robot, as its own FreeRTOS task.
  - `cloud.cpp`: signed HTTPS uploads with an offline queue on LittleFS.
  - `ota.cpp`: over-the-air updates with rollback.
  - `mqtt.cpp`, `link.cpp` (ESP-NOW to the box), `rtc.cpp` (the clock) and `console.cpp`.
- **`include/`**: `pins.h` (wiring), `config.h` (site position, time zone, thresholds and timings).

Settings and calibration are kept in flash (NVS, namespace `nexify`). They survive uploads
and OTA updates. Only **Erase Flash** wipes them.

**Site settings to check** in `config.h`:
- `SITE_LAT`, `SITE_LON`: where the panel is (default Mumbai).
- `TZ_INFO`: the time zone (default `IST-5:30`).
- `PANEL_TILT_DEG`, `PANEL_AZIMUTH_DEG`: how the panel is tilted and which way it faces.

## Dock console (USB, 115200 baud)

Type `help` in the serial monitor.

| Command | What it does |
|---|---|
| `status` | Everything at a glance: mode, time, light phase, sun, panel, cells, dust, verdict, robot, cloud |
| `scan` | I²C scan (0x40 INA226, 0x48 ADS1115, 0x68/0x57 clock module if fitted) |
| `read` | Take one reading now |
| `sweep` | Run an I-V sweep now (fingers off C1) |
| `clean` / `abort` / `clear` | Start a cleaning run / stop and go home / clear a robot fault |
| `relay on` / `relay off` | K1 to the capacitor / to the load (listen for the click) |
| `out <ms>` / `back <ms>` | Jog the carriage (max 10 s, stops at the switches) |
| `roller <ms>`, `pump <ms>`, `stop` | Run the brush, run the pump, everything off |
| `cal current <A>` | Correct the shunt to a multimeter reading |
| `cal cells <W/m2>` | Both cells clean, true sunlight now is this |
| `cal match`, `cal baseline`, `cal pr`, `cal panel` | Calibration steps, see [[Flashing and bring-up]] |
| `cal clean` | Everything just wiped, good light: `cal match` + `cal baseline` + `cal pr` in one step |
| `probe swap` | Swap which DS18B20 is panel and which is air |
| `relaylow 0\|1` | Relay module polarity |
| `clock`, `clock set YYYY-MM-DD HH:MM` | Time and its source / set it by hand. See [[Night safety and the clock]] |
| `demo on\|off` | Fast timings and cells-only judging for the bench or a video. Off by itself after 6 h |
| `order dry\|spray` | Cleaning order: dry first, spray if needed (default) / spray first |
| `settings`, `factory` | Show calibration / reset it to `config.h` |
| `wifi` | Open the Wi-Fi setup hotspot again |
| `mqtt`, `mqtt reset` | MQTT link status / drop this dock's key and certificate |
| `id` | Device id, key state, API address, paired box |
| `pair key <hex>`, `pair url <url>`, `pair id <id>` | Set the device key, API address or device id by hand (`provision.py` does this) |
| `pair box`, `pair forget` | Accept a new control box for 3 minutes / forget the box |
| `pair claim` | Get a claim code for the web console |
| `ota` | Firmware version, slot and any update waiting |
| `reboot` | Restart |

## Demo mode

For the bench and filming:
- readings every 2 s;
- low output acted on after 6 s instead of 10 minutes;
- dust starts a clean straight away, at most every 2 minutes;
- sunlight judged on the clean cell alone (100 W/m² is enough, so a lamp works).

Uploads still go out every 10 s. It switches itself off after 6 hours.

## Over-the-air updates

Bump `FW_VERSION` in [version.h](https://github.com/EmaadAkhter/nexify-solar/blob/main/firmware/dock/src/version.h). Build, run
`backend/scripts/release_fw.py`, then press **Update** in the console. A new build must reach
the server within 15 minutes of Wi-Fi time, or within 6 hours in total. If it doesn't, the
dock rolls back to the previous one.

## Tests without a board

```
cd firmware/dock
g++ -std=c++17 -Ilib/nexify_core test/host/test_core.cpp lib/nexify_core/*.cpp -o t && ./t
g++ -std=c++17 -Itest/host/robot_sim/stub -Iinclude -Isrc -Ilib/nexify_core \
  test/host/robot_sim/robot_sim.cpp src/robot.cpp -o robot_sim && ./robot_sim
test/sim/run.sh      # the whole dock, simulated (after pio run has fetched ArduinoJson)
```

`test/sim` runs the real firmware, unchanged, on simulated chips (register by register),
relay, tracer capacitor, carriage, panel, sun, clouds, dust, Wi-Fi and cloud API. Its
scenarios bring the dock up and calibrate it the way [[Flashing and bring-up]] says, then
put it through days of sun, cloud, dust storms, shade, wiring faults, a jammed carriage,
power cuts and no internet, checking that it never cleans at night, never calls dust in the
dark, stops at its switches and never trips its watchdog. More in
[test/sim/README.md](https://github.com/EmaadAkhter/nexify-solar/blob/main/firmware/dock/test/sim/README.md).

CI runs these and both PlatformIO builds on every pull request.

## Versions

| Version | What changed |
|---|---|
| 0.8.0 | Found by the whole-device simulation: the I–V sweep now always reaches Voc; the carriage stops the moment a limit switch closes; `cal panel` learns the panel's own Isc and Voc; no false reference-fault calls under passing clouds or false wiring calls from dim-light sweeps; the recovery check uses the PR seen in daylight; a stopped run is reported; boot and inventory events wait for the clock; no uploads before the time is set |
| 0.7.0 | The ESP32's clock is kept through restarts and updates. With no clock the dock cleans at dusk seen by the cells, and dust needs both dust layers to agree |
| 0.6.0 | Optional DS3231 clock module, `clock` commands, clock-vs-daylight check, demo mode switches itself off after 6 h |
| 0.5.0 | Demo mode, `cal clean`, choice of cleaning order (`order dry\|spray`) |

Older versions: see the [commit history](https://github.com/EmaadAkhter/nexify-solar/commits/main/firmware).
Full firmware notes: [firmware/README.md](https://github.com/EmaadAkhter/nexify-solar/blob/main/firmware/README.md).
