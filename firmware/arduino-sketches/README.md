# Arduino IDE sketches (standalone bench version)

These are the team's original single-file sketches for the Stage 3 bench prototype, kept for
reference. They run on their own, with no cloud:

- `Nexify_Dock/Nexify_Dock.ino`: ESP32 #1. Reads the sensors, diagnoses, runs the robot and
  makes its own Wi-Fi hotspot with a phone dashboard at `http://192.168.4.1`.
- `Nexify_Control/Nexify_Control.ino`: ESP32 #2. Joins that hotspot and shows the readings
  on the TFT.

`README_original.txt` is the team's original setup notes (libraries, calibration, first tests).

> **Use the PlatformIO firmware in [`../dock`](../dock) and [`../controlbox`](../controlbox)
> for the real system.** It uses the same pins and replaces these sketches. Flashing one
> overwrites the other. To move a board from a sketch to the PlatformIO firmware, run
> **Erase Flash** once first (see [`../UPLOADING.md`](../UPLOADING.md)).

## What the PlatformIO firmware adds or does differently

| | Sketches | PlatformIO firmware |
|---|---|---|
| Pins, shunt (0.0333 Ω), cell scaling, dust reading | Same | Same |
| Link to the control box | Wi-Fi hotspot with a fixed password, open HTTP links | Paired ESP-NOW radio, encrypted, every command signed |
| Cloud, web console, alerts, OTA updates | None | Signed HTTPS or MQTT to the backend |
| Sunlight check before blaming the panel | Clean cell only | Clean cell plus weather data or the clear-sky model, and the I-V curve for shade (`demo on` uses the cell alone) |
| Cleaning order | Spray first, 4 passes | Dry first, spray if needed (default), or spray first with `order spray` |
| Calibration | Dashboard button | `cal clean` (same job), or the step-by-step `cal …` commands |
| Fast timings for demos | `DEMO_MODE 1` at compile time | `demo on` from the serial console |
| Travel timeout | 20 s | 45 s (60 s homing): the CAD's 1.4 m rail at 5 cm/s needs about 27 s |
| Relay polarity | Compile-time `RELAY_ON_LEVEL` | `relaylow 0|1` at run time |
