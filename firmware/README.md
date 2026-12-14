# Firmware

Two ESP32-WROOM-32 boards, built with PlatformIO (Arduino framework).

| Folder | Board | Does |
|---|---|---|
| `dock/` | ESP32 #1, in the IP65 dock box | Reads the panel and sensors, runs the I–V sweep, decides the cause of lost output, drives the cleaning robot and pump, uploads to the cloud |
| `controlbox/` | ESP32 #2, indoors, 2.8" ILI9341 TFT | Shows the verdict and action, Clean now / Screen buttons (touch optional) |
| `common/` | both | The ESP-NOW radio messages (`nexify_link.h`) and the shared crypto (`nexify_crypto.h`) |

Pins follow *Team Nexify: wiring and circuit diagrams* (9 Dec 2026). They all live in
`dock/include/pins.h` and `controlbox/platformio.ini`.

## First build

**Step-by-step for beginners (drivers, upload buttons, Wi-Fi, provisioning, fixes): [UPLOADING.md](UPLOADING.md).**

1. Install VS Code + the PlatformIO extension.
2. `cp dock/include/secrets.example.h dock/include/secrets.h` (only the hotspot password matters now;
   the API address and key come from provisioning, below).
3. Open `firmware/dock` in PlatformIO → Build → Upload. **Unplug the LM2596 5 V wire from VIN while the
   USB cable is in.**
4. Open the serial monitor (115200) and type `help`.
5. Same for `firmware/controlbox`. Its two buttons drive the screen; the touch pins are not wired
   (see `docs/hardware/Team_Nexify_Control_Board_Guide.pdf`).

On first boot the dock opens a Wi-Fi hotspot **Nexify-Dock** (password in `secrets.h`, default
`nexify2026`). Join it from a phone and pick the home network. After 3 minutes it carries on offline.

## Pairing: dock → cloud, box → dock

Three steps, each proving something different.

1. **Provision the dock (once, at your bench).** With the API running and the dock on USB:
   ```
   python3 backend/scripts/provision.py --api https://YOUR-API --token $PROVISION_TOKEN --port /dev/ttyUSB0
   ```
   It reads the dock's id (`dock-` + its MAC), registers it, and writes `pair url` and `pair key` into
   the dock's flash. From then on every upload is signed: `x-sig = HMAC-SHA256(key, "<ts>.<body>")`.
   The key never travels again and the server does not store it (it re-derives it from its master key).
2. **Pair the control box with the dock (on site).** Power the dock on: for 3 minutes it accepts a new
   box (or type `pair box`). On the box: **Next** to *Setup* → **Pair**. They agree on a secret with
   X25519, and from then on the radio link is encrypted and every command carries an HMAC tag plus a
   fresh nonce from the dock, so a recorded "Clean now" cannot be replayed. The box shows a 4-digit
   check code; the console shows the same digits under the dock's devices.
3. **Add the dock to a site (web console).** On the box: *Setup* → **Add to web**. The dock asks the
   API for a claim code (valid 15 minutes) and the box shows it with a QR code. Scan it, or open
   Console → Add device and type it, then pick or create the site.

Console commands: `id`, `pair key|url|id`, `pair box`, `pair forget`, `pair claim`.
The dock also reports what is attached to it (power and ADC chips, temperature probe ROM codes, the
paired box) as an `inventory` event at boot and after pairing; the console lists it per device.

**Clean now / Stop from the web console.** The server queues the command; the dock gets it in the
reply to its next upload (`{"commands":[{"id","kind"}]}`, every 30 s) and reports back with a
`command` event (`done` or `failed` and why). While the robot moves the dock still does a short
upload every 10 s (2.5 s timeout; the robot task watches the limit switches on its own), so Stop
arrives quickly. A stopped run sends `clean_abort` and a `clean_done` with `"aborted":true`, and
does not re-baseline the dust and twin-cell references, because the glass is not clean.

## Bring-up with the console (follows §9 of the wiring sheet)

| Step | Command | Expect |
|---|---|---|
| 3. I²C | `scan` | 0x40 and 0x48 (and 0x68 + 0x57 if the clock module is fitted) |
| 4. Panel on 20 Ω load | `status`, then `cal current 0.87` with the multimeter's reading | volts and amps match the meter |
| 5. Cells, probes, dust | `status` while covering a cell / warming a probe / adding talc | the numbers move; `probe swap` if panel and air are swapped |
| — Relay polarity | `relay on` / `relay off` | a click on `on`. If it clicks on `off`, run `relaylow 0` |
| 6. Carriage | `out 2000`, `back 2000` | moves away from / towards the dock; stops at the switches. If reversed, flip `DRIVE_OUT_IS_IA` in `config.h` |
| 7. Roller, pump | `roller 3000`, `pump 2000` | brush turns, pump runs (nozzle away from electronics) |
| 9. I–V tracer | `sweep` (meter on C1, fingers off) | ~150–400 points, Voc ≈ 22 V, Pmax a little above the load power |

Calibration once the rig is outside on a clear day, with panel, cells and dust coupon wiped by hand:

```
cal cells 900     # true sunlight now, W/m² (from a phone app/pyranometer or the clear-sky value in `status`)
cal baseline      # dust sensor and twin/clean ratio on clean glass
cal panel         # sweep: learns the panel's own Isc/Voc/Imp/Vmp and the series-resistance baseline
cal pr            # makes PR read 1.00 on the clean panel
settings          # check what was saved
```

Quick version, once `cal cells` is done: `cal clean` with everything freshly wiped does
`cal match`, `cal baseline` and `cal pr` in one step (it needs 300 W/m², or 100 in demo mode,
and the panel making at least 0.2 W on its load).

## Demo mode and cleaning order

`demo on` is for the bench and for filming. Readings come every 2 s, low output is acted on
after 6 s instead of 10 minutes, dust starts a clean straight away (at most every 2 minutes)
instead of waiting for dawn or dusk, and sunlight is judged on the clean cell alone (100 W/m²
is enough), so a lamp indoors works with no internet and no clock. Uploads still go out once
every 10 s. `demo off` puts the real-site rules back. Both settings are kept in flash.
Demo mode switches itself off after 6 hours (`DEMO_MAX_MS`), so a dock left in demo mode
by mistake goes back to the real-site rules on its own; `status` shows the time left.

`order dry` (default): brush out and back, then spray out and back only if the dust sensor
still sees dust. `order spray`: spray out and back first, then brush out and back, every run.
Passes with the pump on run slower (`DRIVE_DUTY_WET`).

## Clock: why the dock never cleans at night

Night can't be mistaken for dust, with or without a clock: the dock only judges dust when the
clean reference cell sees at least 300 W/m², and at night it reads about 0. The clock decides
*when* to clean: the dock starts a clean by itself only in the dawn/dusk window (sun 12° to
−4°), when the glass is cool and the panel makes little.

The time comes from, best first:

1. **The internet (NTP)**, whenever Wi-Fi is up. Re-checked every hour.
2. **The ESP32's own clock.** Once the internet or `clock set` has set it, it keeps counting
   (crystal-accurate, under a second a day) for as long as the board has power, through
   software restarts, crashes, watchdog resets and firmware updates. A power cut, a brownout
   or the EN button clears it, because the clock may have stopped.
3. **A DS3231 clock module (optional, about ₹150)** on the same I²C wires as the INA226 and
   ADS1115: VCC → 3.3 V, GND → GND, SDA → GPIO 21, SCL → GPIO 22. No code library needed.
   It keeps time through power cuts on its coin cell and is set from the internet whenever
   Wi-Fi is up.
4. **By hand**: `clock set 2026-12-10 18:45` (local time, 24-hour), for a site that never goes
   online. It then holds as in 2, and is saved in the DS3231 if one is fitted.

### With no clock at all: dusk seen by the cells

No internet, no module, not set by hand (or a power cut cleared it): the dock still works.

- **Sunlight** is judged on the clean cell alone. With nothing to cross-check it against,
  dust is called only when the twin cell **and** the dust sensor both see it. The dust sensor
  has its own light and doesn't depend on the clean cell, so one faulty sensor still can't
  start a clean (`aloneNeedsBothLayers` in `DiagConfig`).
- **Cleaning** happens at dusk as the cells see it (`lib/nexify_core/dusk.cpp`): after a real
  night (4 h of dark) and a morning, at least 8 h later, the clean cell's light falls under
  30 W/m² and stays there for 20 minutes while it keeps getting darker. A flat, dim spell
  (a storm) doesn't count, and car lights or a torch at night don't break the night.
- Because it needs to see a whole day first, a dock started in daylight cleans at the *next*
  day's dusk at the earliest. `status` shows the light phase (`waiting for a full night`,
  `night`, `day, morning … ago`, `evening`).

In tests with the sun model for Mumbai (December and June, clear and overcast), dusk is seen
with the sun between about 10° and −1°: inside the same window the clock uses.

`clock` shows the time, where it came from and the module's state. The dock also checks the
clock against the cells: if the clock says the sun is below the horizon while the clean cell
sees at least 200 W/m² for 5 readings in a row, the clock is wrong (or `SITE_LAT`, `SITE_LON`
or `TZ_INFO` in `config.h` are). It then stops using the clock for cleaning, sends a `clock`
event, and says so in `status` until the time is set again or the clock and the daylight agree
for 5 readings.

Most DS3231 boards sold in India are the "ZS-042" with an AT24C32 memory (it shows up as 0x57
in `scan`). That board tries to charge its coin cell: fit a rechargeable LIR2032, or remove
the 200 Ω resistor (or the diode) next to the cell holder before using a plain CR2032.

## How the dock decides (see `dock/lib/nexify_core/diagnosis.cpp`)

Every 10 s: measured power vs what the clean reference cell says the panel should make (PR).
Low PR for 10 minutes → look at the evidence: twin/clean ratio and the dust sensor (dust),
humps in the last I–V curve (shade), series resistance rise (wiring). A sudden step with
steady sunlight skips the 10 minutes (wiring in under 2 min). The panel is blamed only when
two sunlight sources agree (clean cell + Open-Meteo, or the clear-sky model on a clear day).
When sources disagree the verdict is "uncertain" and nothing is cleaned. With no clock and no
internet there is no second source: then both dust layers must agree (see Clock above).

Dust with ≥ 5% loss → cleaning is planned for the next dawn/dusk window (sun 12° to −4°),
or for dusk seen by the cells when there is no clock, never twice within 12 h. Dry pass, then a mist pass only if the dust sensor still sees dust
(or spray first, with `order spray`).
After each clean the layers re-baseline, and the next 5 bright readings check that the output
came back. If it didn't, the cause was not dust and a `recovery` event says so.

## Safety built into the code

- All MOSFET gates, the pump and motors are driven off before anything else at boot.
- The robot runs in its own task and checks the limit switches every 5 ms; every move has a
  time limit; both switches pressed at once = fault.
- The pump only runs during the spray (mist) pass and never longer than 30 s.
- The I–V sweep always finishes by putting the panel back on the load and emptying C1.
- A loop guard switches everything off and restarts the board if the main loop stalls for 30 s.
- Uploads pause while a sweep runs. While the robot moves only a short upload every 10 s (2.5 s
  timeout) goes out, so a Stop from the console can arrive; the robot task does not depend on it.

## Tests without a board

The decision engine, panel model, sun position, I–V analysis, clock-chip date maths, the
clock-vs-daylight check and dusk detection are plain C++:

```
cd firmware/dock
g++ -std=c++17 -Ilib/nexify_core test/host/test_core.cpp lib/nexify_core/*.cpp -o t && ./t
```

The robot state machine (`src/robot.cpp`) also runs on a PC against a simulated rail, checking
both cleaning orders, homing and Stop:

```
cd firmware/dock
g++ -std=c++17 -Itest/host/robot_sim/stub -Iinclude -Isrc -Ilib/nexify_core test/host/robot_sim/robot_sim.cpp src/robot.cpp -o robot_sim && ./robot_sim
```

The whole dock also runs on a PC: the real firmware, unchanged, on top of simulated chips
(INA226, ADS1115, DS3231, DS18B20 register by register), relay and tracer capacitor, carriage
and limit switches, panel I–V curve, sun, clouds, dust, Wi-Fi and the cloud API. Scenarios bring
it up and calibrate it as this README says, then run it through days of sun, cloud, dust storms,
shade, wiring faults, a jammed carriage, power cuts and no internet. See
[test/sim/README.md](dock/test/sim/README.md):

```
cd firmware/dock
test/sim/run.sh
```

All of these run in CI on every pull request (`.github/workflows/ci.yml`).

The pairing and signing crypto (RFC 7748 X25519 vectors, and the same upload-signature vector the
Rust backend tests) needs mbedTLS on the PC (`apt install libmbedtls-dev`):

```
cd firmware/common/test
g++ -std=c++17 -I.. test_crypto.cpp -lmbedcrypto -o t && ./t
```
