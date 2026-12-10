# Troubleshooting

## Uploading

| What you see | What to do |
|---|---|
| No COM port appears / "Could not open port" | Try a data cable, install the CP210x or CH340 driver, or try another USB port. On Windows, check Device Manager |
| `Connecting........_____` then "Failed to connect" | Hold **BOOT**, tap **EN**, and release BOOT when it says Connecting. A 10 µF capacitor between EN and GND fixes it for good |
| "Port is busy" / "Access is denied" | Close the serial monitor, the Arduino IDE or anything else using the port |
| Garbage characters in the monitor | Set 115200 baud, then press EN |
| "Brownout detector was triggered", or constant restarts | Too little power: use a short cable straight into the laptop, with the motors and 12 V off |
| The first build fails while downloading | It needs internet. Run it again; the libraries are cached after that |
| `provision.py`: "No module named serial" | `pip install pyserial` (`py -m pip install pyserial` on Windows) |

## Sensors and robot

| What you see | What to do |
|---|---|
| `[sensors] INA226 MISSING` or `ADS1115 MISSING` | `scan` should show 0x40 and 0x48. If not, check SDA 21, SCL 22, 3.3 V and GND |
| Carriage drives the wrong way | Swap the motor wires, or flip `DRIVE_OUT_IS_IA` in `config.h` |
| Relay doesn't click on `relay on` | `relaylow 0` (or `relaylow 1`). It's saved |
| Panel and air temperatures swapped | `probe swap` |
| Verdict is always "uncertain" | No second sunlight source agrees. Check Wi-Fi (sky data) and the clock. Offline with no clock, both the twin cell and the dust sensor must see dust |

## Clock and cleaning

| What you see | What to do |
|---|---|
| `clock` says "lost power" or "holds no valid date" | The clock module's coin cell is flat or missing. Fit a new one (LIR2032 on a ZS-042 board), then connect Wi-Fi or use `clock set` |
| `status` says the clock is **NOT TRUSTED** | The clock says night while the cells see full sun. Check the time with `clock`, and `SITE_LAT`, `SITE_LON`, `TZ_INFO` in `config.h`. A bright lamp on the cells at night (outside demo mode) also does this; it clears on the next sunny day or when the time is set |
| No clock and it hasn't cleaned yet | It needs to see a full night first, so the earliest is the second evening. `status` → `light` shows the phase |
| It cleans "too often" on the bench | Demo mode is on (`status` → mode). `demo off`, or wait: it switches off after 6 h |

More detail: [[Night safety and the clock]] and the
[full flashing guide](https://github.com/EmaadAkhter/nexify-solar/blob/main/firmware/UPLOADING.md#if-something-goes-wrong).
