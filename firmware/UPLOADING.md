# Uploading the firmware to the ESP32 boards

This guide takes you from a fresh laptop to both boards running the Nexify firmware:

- **ESP32 #1 (dock)**: `firmware/dock`
- **ESP32 #2 (control box)**: `firmware/controlbox`

It takes about 30 minutes the first time, most of it installing tools. After that, an upload
takes under a minute.

> The firmware in this repo replaces the Arduino IDE sketches (`Nexify_Dock.ino`,
> `Nexify_Control.ino`). Use PlatformIO for it, not the Arduino IDE: the project has several
> source files, its own partition table and pinned library versions, which the Arduino IDE
> does not read.

## 1. What you need

- The two **ESP32-WROOM-32 DevKit boards** (38-pin, sold as "ESP32 Dev Module"), the boards
  the wiring sheet uses. An ESP32-S3 board will **not** work unchanged: it has no GPIO 22–25,
  which the dock uses.
- A USB cable that carries **data**, not a charge-only one. If the PC never sees the board,
  try another cable first.
- A Windows, macOS or Linux laptop with internet (the first build downloads the compiler and
  libraries, about 300 MB).

## 2. Install the tools (once per laptop)

1. Install **VS Code**: https://code.visualstudio.com
2. In VS Code open **Extensions** (Ctrl+Shift+X), search **PlatformIO IDE**, press
   **Install**, and restart VS Code when it asks. An ant-head icon appears in the left bar.
3. Install the **USB driver** for the chip next to the USB socket on your board:
   - **CP2102 / CP2104** (small square chip marked "SiLabs"): the CP210x driver from
     https://www.silabs.com/developers/usb-to-uart-bridge-vcp-drivers
   - **CH340 / CH9102** (marked "WCH"): the CH340 driver from https://www.wch-ic.com/downloads/CH341SER_ZIP.html
   - Linux needs no driver. If the upload says "permission denied" on `/dev/ttyUSB0`, run
     `sudo usermod -aG dialout $USER` and log out and back in.
4. Check it: plug the board in.
   - On Windows, open Device Manager → **Ports (COM & LPT)**. A new `COM3`, `COM5` or similar
     should appear.
   - On macOS it appears as `/dev/cu.usbserial-…` or `/dev/cu.wchusbserial-…`.
   - On Linux it appears as `/dev/ttyUSB0`.

## 3. Get the code

- With Git: `git clone https://github.com/EmaadAkhter/nexify-solar.git`
- Without Git: on GitHub press **Code → Download ZIP** and unzip it somewhere with no spaces in
  the path (for example `C:\nexify\nexify-solar`). Long paths with spaces can break the
  Windows build.

## 4. Upload the dock firmware (ESP32 #1)

1. **Power: USB only.** Unplug the LM2596 **5 V → VIN** wire from the ESP32 and switch the
   12 V supply off. The board must not get 5 V from the buck converter and USB at the same
   time. The I²C sensors still work from the board's 3.3 V, so you can test them.
2. In VS Code use **File → Open Folder** and open **`firmware/dock`** itself. Don't open the
   repo root: PlatformIO looks for `platformio.ini` in the folder you open. The first time,
   PlatformIO spends a few minutes setting itself up. Wait until the status bar is quiet.
3. (Optional) To change the Wi-Fi setup hotspot password, copy
   `include/secrets.example.h` to `include/secrets.h` and edit `SETUP_AP_PASSWORD`. Without
   the file the password is `nexify2026`.
4. **First time only, if this board ever ran the Arduino sketch:** open the PlatformIO panel
   (ant icon) → **dock → Platform → Erase Flash**. This wipes the old sketch, its saved
   calibration and Wi-Fi details. Don't do it again later: it would wipe this firmware's
   calibration and pairing too.
5. Press **Upload** (the → arrow in the blue status bar at the bottom, or PlatformIO panel →
   **dock → General → Upload**). It builds first. The first build takes a few minutes while
   the libraries download, and it ends with:
   ```
   Writing at 0x00010000... (100 %)
   Hard resetting via RTS pin...
   ========== [SUCCESS] ==========
   ```
   This first USB upload also writes the partition table that over-the-air updates need.
6. If it stops at `Connecting........_____`, the board didn't go into upload mode. Press and
   hold the **BOOT** button, tap **EN** (reset), release BOOT and the upload carries on. See
   *If something goes wrong* below.
7. Open the **Serial Monitor** (the plug icon in the status bar). It runs at 115200 baud. Press
   **EN** on the board and you should see:
   ```
   === Nexify dock firmware 0.8.0 ===
   device id dock-246f28aabbcc
   [sensors] INA226 ok, ADS1115 ok, DS18B20 x2
   [clock] no DS3231 at 0x68: waiting for internet time or 'clock set'
   Ready. Type 'help' for commands.
   ```
   Type `help` and press Enter to list the commands. With nothing wired, the sensors show
   "MISSING", which is fine for now.

Using the command line instead (from `firmware/dock`):
```
pio run -t erase        # first time only, see step 4
pio run -t upload       # build and upload
pio device monitor      # serial monitor, Ctrl+C to quit
```
If more than one board is plugged in, add `--upload-port COM5` (or `/dev/ttyUSB0`) to the upload
and `--port COM5` to the monitor.

## 5. Connect the dock to Wi-Fi and the cloud

1. On first boot the dock opens a hotspot called **Nexify-Dock** (password `nexify2026`, or the
   one in `secrets.h`). Join it from a phone. A setup page opens (if it doesn't, browse to
   `192.168.4.1`). Pick your Wi-Fi network and enter its password. If nobody connects within
   3 minutes the dock carries on offline. Type `wifi` in the serial monitor to open the
   hotspot again.
2. **Provision the dock** (once per dock). This gives it its own signing key. Do it with the dock
   on USB and the serial monitor **closed**:
   ```
   pip install pyserial
   python backend/scripts/provision.py --api https://nexify-api-89ny.onrender.com --token PROVISION_TOKEN --port COM5
   ```
   Replace `PROVISION_TOKEN` with the value from Render (nexify-api → Environment). It's also in
   `deploy/backend-secrets.json` in the project files. Use your own COM port, or
   `/dev/ttyUSB0` / `/dev/cu.usbserial-…` on Linux or macOS. Type `id` in the serial monitor
   afterwards: it should say *provisioned (HMAC-signed uploads)*.

## 6. Upload the control box firmware (ESP32 #2)

1. Open **`firmware/controlbox`** with File → Open Folder, the same way as the dock.
2. Press **Upload**, exactly as in step 4.5. The control box needs no secrets file.
3. **Buttons:** wired as in `docs/hardware/Team_Nexify_Control_Board_Guide.pdf`. Button 1
   **Clean now** (GPIO 32) does whatever the left on-screen button says (Clean now, Start,
   Stop, Pair, Add to web, Close). Button 2 **Screen** (GPIO 33) goes to the next screen or
   cancels. The touch pins are not wired on this board, so there is no touch calibration.
   The serial monitor shows `=== Nexify control box 0.3.0 ===` at power-up.
4. **Pair it with the dock:** power the dock on. It accepts a new box for 3 minutes, or type
   `pair box` in the dock's serial monitor. On the box, press **Screen** until you reach
   **Setup**, then **Clean now** for **Pair**. The box shows a 4-digit check code, and the dock's serial monitor
   and the web console show the same digits. If they differ, unpair and try again.
5. **Add the dock to the web console:** on the box, go to **Setup → Add to web**. It shows a
   claim code and a QR code. Scan it, or go to https://nexify-solar.vercel.app → Console →
   Add device and type the code. Then pick or create the site.

## 7. Check it works

Plug the 5 V wire back into VIN, switch the 12 V supply on and follow the bring-up table in
[README.md](README.md#bring-up-with-the-console-follows-9-of-the-wiring-sheet). The usual
order is `scan`, `status`, `relay on` / `relay off` (listen for the click), `out 2000` /
`back 2000` with the carriage lifted, `roller 3000`, `pump 2000`, then `sweep`.

Then type `clock`. Once Wi-Fi is up it should show today's date and time "from internet". If
a DS3231 clock module is fitted, it also says "fitted", and after a power cut with no Wi-Fi
the time still comes back "from clock module". With no internet and no module, set it by
hand: `clock set 2026-12-10 18:45` (local time, 24-hour). It then holds until the next power
cut. With no clock at all, the dock cleans at dusk as its cells see it, from the second
evening on (see [Clock](README.md#clock-why-the-dock-never-cleans-at-night)).

For a bench demo or a video:
```
demo on        # fast timings, judges on the cells alone (a lamp works)
cal clean      # panel, both cells and dust window just wiped: calibrate in one step
order dry      # or: order spray (spray first on every run)
status
```
Type `demo off` before the dock goes on a real roof. If you forget, demo mode switches itself
off after 6 hours.

## 8. Later updates

- **Dock, over the air** (no cable once it's online): bump `FW_VERSION` in
  `firmware/dock/src/version.h`, then:
  ```
  cd firmware/dock && pio run
  python backend/scripts/release_fw.py --api https://nexify-api-89ny.onrender.com --token PROVISION_TOKEN --notes "what changed"
  ```
  Then open the console → **Firmware** and press **Update** on the dock. If the new version
  can't reach the server within 15 minutes of Wi-Fi time, it rolls itself back.
- **Dock over USB** still works anytime: just **Upload** again. Calibration, Wi-Fi and pairing
  are kept, because they are only erased by Erase Flash.
- **Control box**: USB only. Open `firmware/controlbox` and press **Upload**.

## If something goes wrong

| What you see | What to do |
|---|---|
| No COM port appears / "Could not open port" | Try a data cable, install the driver from step 2.3, or try another USB port. On Windows, check Device Manager. |
| `Connecting........_____` then "Failed to connect" | Hold **BOOT**, tap **EN**, and release BOOT when it says Connecting. If you always need this, a 10 µF capacitor between EN and GND fixes it for good. |
| "Port is busy" / "Access is denied" | Close the serial monitor, the Arduino IDE or any other program using the port, then upload again. |
| Garbage characters in the monitor | Set the speed to 115200 (it's already set in `platformio.ini`), then press EN. |
| "Brownout detector was triggered", or the board keeps restarting | Too little power: use a short cable straight into the laptop (not a hub). Keep motors and 12 V off while on USB. |
| `[sensors] INA226 MISSING` or `ADS1115 MISSING` | Type `scan`. You should see 0x40 and 0x48. If not, check SDA = 21, SCL = 22, 3.3 V and GND. |
| `clock` says "lost power" or "holds no valid date" | The coin cell on the clock module is flat or missing. Fit a new one (see the note on ZS-042 boards in [README.md](README.md#clock-why-the-dock-never-cleans-at-night)), then connect Wi-Fi or use `clock set`. |
| `status` says the clock is "NOT TRUSTED" | The clock says night while the cells see full sun. Check the time with `clock`, and check `SITE_LAT`, `SITE_LON` and `TZ_INFO` in `dock/include/config.h`. A bright lamp on the cells at night (not in demo mode) also does this: it clears on the next sunny day or when the time is set. |
| The first build fails while downloading | It needs internet. Run it again on a better connection. The libraries are cached after that. |
| `provision.py` says "No module named serial" | Run `pip install pyserial` (with `py -m pip install pyserial` on Windows if `pip` isn't found). |
| Carriage drives the wrong way | Swap the motor wires, or flip `DRIVE_OUT_IS_IA` in `dock/include/config.h` and upload again. |
| Relay doesn't click on `relay on` | Type `relaylow 0` (or `relaylow 1`) and try again. It's saved; no re-upload needed. |
