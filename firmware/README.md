# Firmware

Two ESP32-WROOM-32 boards, built with PlatformIO (Arduino framework).

| Folder | Board | Does |
|---|---|---|
| `dock/` | ESP32 #1, in the IP65 dock box | Reads the panel and sensors, runs the I–V sweep, decides the cause of lost output, drives the cleaning robot and pump, uploads to the cloud |
| `controlbox/` | ESP32 #2, indoors, 2.8" touch TFT | Shows the verdict and action, Clean now / Mode buttons |
| `common/` | both | The ESP-NOW radio messages (`nexify_link.h`) |

Pins follow *Team Nexify: wiring and circuit diagrams* (9 Dec 2026). They all live in
`dock/include/pins.h` and `controlbox/platformio.ini`.

## First build

1. Install VS Code + the PlatformIO extension.
2. `cp dock/include/secrets.example.h dock/include/secrets.h` and fill in the ingest URL and device key
   (leave the placeholders to run offline; uploads are then skipped).
3. Open `firmware/dock` in PlatformIO → Build → Upload. **Unplug the LM2596 5 V wire from VIN while the
   USB cable is in.**
4. Open the serial monitor (115200) and type `help`.
5. Same for `firmware/controlbox`. Hold the Mode button while powering on to calibrate touch.

On first boot the dock opens a Wi-Fi hotspot **Nexify-Dock** (password in `secrets.h`, default
`nexify2026`). Join it from a phone and pick the home network. After 3 minutes it carries on offline.

## Bring-up with the console (follows §9 of the wiring sheet)

| Step | Command | Expect |
|---|---|---|
| 3. I²C | `scan` | 0x40 and 0x48 |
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
cal panel         # sweep: stores the panel's Imp/Vmp and the series-resistance baseline
cal pr            # makes PR read 1.00 on the clean panel
settings          # check what was saved
```

## How the dock decides (see `dock/lib/nexify_core/diagnosis.cpp`)

Every 10 s: measured power vs what the clean reference cell says the panel should make (PR).
Low PR for 10 minutes → look at the evidence: twin/clean ratio and the dust sensor (dust),
humps in the last I–V curve (shade), series resistance rise (wiring). A sudden step with
steady sunlight skips the 10 minutes (wiring in under 2 min). The panel is blamed only when
two sunlight sources agree (clean cell + Open-Meteo, or the clear-sky model on a clear day).
When sources disagree the verdict is "uncertain" and nothing is cleaned.

Dust with ≥ 5% loss → cleaning is planned for the next dawn/dusk window (sun 12° to −4°),
never twice within 12 h. Dry pass, then a mist pass only if the dust sensor still sees dust.
After each clean the layers re-baseline, and the next 5 bright readings check that the output
came back. If it didn't, the cause was not dust and a `recovery` event says so.

## Safety built into the code

- All MOSFET gates, the pump and motors are driven off before anything else at boot.
- The robot runs in its own task and checks the limit switches every 5 ms; every move has a
  time limit; both switches pressed at once = fault.
- The pump only runs during the mist pass and never longer than 30 s.
- The I–V sweep always finishes by putting the panel back on the load and emptying C1.
- A loop guard switches everything off and restarts the board if the main loop stalls for 30 s.
- Uploads pause while the robot moves or a sweep runs.

## Tests without a board

The decision engine, panel model, sun position and I–V analysis are plain C++:

```
cd firmware/dock
g++ -std=c++17 -Ilib/nexify_core test/host/test_core.cpp lib/nexify_core/*.cpp -o t && ./t
```
