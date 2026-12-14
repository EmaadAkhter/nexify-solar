# Flashing and bring-up

The short version. The full step-by-step guide, with screenshots of what to expect, is
[firmware/UPLOADING.md](https://github.com/EmaadAkhter/nexify-solar/blob/main/firmware/UPLOADING.md).

## 1. Tools (once per laptop)

1. Install **VS Code** and its **PlatformIO IDE** extension.
2. Install the USB driver for the chip next to the board's USB socket: **CP210x** (SiLabs) or
   **CH340** (WCH). Linux needs none.
3. Use a USB cable that carries data. A charge-only cable is the most common reason the PC
   doesn't see the board.

## 2. Upload the dock (ESP32 #1)

1. **USB power only:** unplug the 5 V → VIN wire and switch the 12 V supply off.
2. In VS Code, **File → Open Folder → `firmware/dock`** (not the repo root).
3. **First time only**, if the board ever ran the Arduino sketch: PlatformIO → **Erase Flash**.
4. Press **Upload**. If it hangs at `Connecting....`, hold **BOOT**, tap **EN**, then release BOOT.
5. Open the **Serial Monitor** (115200). Press EN and you should see
   `=== Nexify dock firmware 0.8.0 ===`, the sensors and a `[clock]` line. Type `help`.

Command line, from `firmware/dock`: `pio run -t upload`, then `pio device monitor`.

## 3. Wi-Fi and the cloud

1. On first boot the dock opens the **Nexify-Dock** hotspot. Join it from a phone and pick your
   Wi-Fi. `wifi` opens it again later.
2. **Provision** the dock once, so it gets its own signing key. Close the serial monitor first:
   ```
   pip install pyserial
   python backend/scripts/provision.py --api https://nexify-api-89ny.onrender.com --token PROVISION_TOKEN --port COM5
   ```
   `PROVISION_TOKEN` is in Render, under nexify-api → Environment. Afterwards `id` should say
   *provisioned*.

## 4. The control box (ESP32 #2)

1. Open **`firmware/controlbox`** and press **Upload**.
2. The box is driven by its two buttons: **Clean now** (G32) does the left on-screen action and
   **Screen** (G33) moves to the next screen or cancels. The touch pins are not wired.
3. **Pair:** the dock accepts a new box for 3 minutes after power-up, or after `pair box`. On
   the box, press **Screen** until **Setup**, then **Clean now** for **Pair**. Check that the 4-digit code on the box matches the dock's.
4. **Add to the web console:** on the box, **Setup → Add to web**. Scan the QR code, or type the
   claim code at https://nexify-solar.vercel.app → Console → Add device.

## 5. Bring-up checks

| Step | Command | Expect |
|---|---|---|
| I²C | `scan` | 0x40 and 0x48 (plus 0x68 and 0x57 with a clock module) |
| Clock | `clock` | Today's date "from internet" once Wi-Fi is up. Offline: `clock set 2026-12-10 18:45` |
| Panel on the 20 Ω load | `status`, then `cal current 0.87` with the multimeter's reading | Volts and amps match the meter |
| Cells, probes, dust | `status` while covering a cell, warming a probe or adding talc | The numbers move. `probe swap` if panel and air are swapped |
| Relay | `relay on` / `relay off` | A click on `on`. If it clicks on `off`, run `relaylow 0` |
| Carriage | `out 2000`, `back 2000` (carriage lifted) | Moves away from / towards the dock and stops at the switches |
| Roller, pump | `roller 3000`, `pump 2000` | Brush turns, pump runs (nozzle away from the electronics) |
| I-V tracer | `sweep` (fingers off C1) | 150–400 points, Voc about 22 V |

## 6. Calibrate (outside, clear day, everything wiped by hand)

```
cal cells 900     # true sunlight now in W/m², from a phone app, a pyranometer or the clear-sky value in status
cal baseline      # dust sensor and twin/clean ratio on clean glass
cal panel         # sweep: learns the panel's own Isc/Voc/Imp/Vmp and its series resistance
cal pr            # makes PR read 1.00 on the clean panel
settings          # check what was saved
```

Quick version once `cal cells` is done: `cal clean` does `cal match`, `cal baseline` and `cal pr`
in one step. It needs 300 W/m² (100 in demo mode) and at least 0.2 W from the panel.

## 7. Bench demo or video

```
demo on        # fast timings, judges on the cells alone (a lamp works)
cal clean      # panel, both cells and dust window just wiped
order dry      # or: order spray
status
```

`demo off` before the dock goes on a real roof. It also switches itself off after 6 hours.

## Later updates

- **Dock over the air:** bump `FW_VERSION`, then `pio run`, then `release_fw.py`, then press
  **Update** in the console.
- **Dock over USB:** just Upload again. Calibration, Wi-Fi and pairing are kept.
- **Control box:** USB only.
