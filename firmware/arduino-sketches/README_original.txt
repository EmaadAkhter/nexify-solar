TEAM NEXIFY - ESP32 FIRMWARE
============================

Two sketches:
  Nexify_Dock/Nexify_Dock.ino        -> ESP32 #1 (dock box: sensors, robot, I-V, Wi-Fi + phone dashboard)
  Nexify_Control/Nexify_Control.ino  -> ESP32 #2 (indoor control box: TFT display + 2 buttons)

Keep each .ino inside a folder with the SAME name (Arduino requires this).

------------------------------------------------------------
1. LIBRARIES (Sketch > Include Library > Manage Libraries)
------------------------------------------------------------
Dock:     INA226 (by Rob Tillaart), Adafruit ADS1X15, OneWire, DallasTemperature
Control:  Adafruit GFX Library, Adafruit ILI9341
Board:    Tools > Board > esp32 > "ESP32 Dev Module"  (esp32 by Espressif, 2.x or 3.x)

------------------------------------------------------------
2. SETTINGS TO CHECK (top of Nexify_Dock.ino)
------------------------------------------------------------
DEMO_MODE        1 = fast timings for testing/video, 0 = real timings
SHUNT_OHM        0.0333  (R100 + 3 x 0.15 ohm). Calibrate (step 4).
RELAY_ON_LEVEL   HIGH or LOW - set after the relay test
OUT_IS_FORWARD   flip to false if the robot drives the wrong way
DRIVE_SPEED / DRIVE_SPEED_WET / ROLLER_SPEED   0-255
TEMP_PANEL_INDEX swap 0/1 if panel and air temperatures are reversed
WIPE_TRAVEL_MS   how far the short "wipe ref cell" pass goes (ms)

------------------------------------------------------------
3. USING IT
------------------------------------------------------------
- Upload Dock to ESP32 #1. Serial Monitor 115200 shows which sensors were found.
- Phone: join Wi-Fi "Nexify-Solar" (password nexify123), open http://192.168.4.1
  Dashboard: verdict, power, PR, sunlight, soiling, dust, temps, robot,
  buttons: Clean now / Wipe ref cell / STOP / Auto clean / I-V sweep / Calibrate.
- Upload Control to ESP32 #2. It joins the dock Wi-Fi automatically.
  BTN1 short = clean, hold 2 s = STOP.  BTN2 = next screen.
- Serial "LOG,..." lines = data log. Copy from Serial Monitor into Excel/Sheets
  for the before/after cleaning evidence.

Web addresses on the dock:
  /         dashboard          /data   JSON readings     /csv   for control box
  /clean    full clean         /wipe   wipe clean cell   /stop  stop everything
  /auto?on=1 or 0              /cal    calibrate         /iv    run I-V sweep

------------------------------------------------------------
4. CALIBRATION (do once, clean panel, clear sun near noon)
------------------------------------------------------------
a) Current: multimeter on 10 A range in series with the panel wire.
   SHUNT_OHM = 0.0333 x (dashboard amps / multimeter amps). Re-upload.
b) Clean both reference cells and the dust-sensor glass, panel clean,
   then press "Calibrate (clean)" on the dashboard. This stores:
   expected-power factor, clean dust baseline, cell match. Saved in flash.

------------------------------------------------------------
5. HOW THE DIAGNOSIS WORKS
------------------------------------------------------------
Expected power = k x sunlight(clean cell) x temperature factor
PR = measured power / expected power
  sunlight < 50 W/m2            -> Low light / night
  PR >= 0.90                    -> Normal (or Cloudy if sunlight < 400)
  PR > 1.05 three times         -> Reference cell check
  PR < 0.90 for LOW_SAMPLES:
     sudden drop, glass clean   -> Electrical fault
     soiling ratio < 0.95 AND dust sensor up -> Dust (confirmed), auto clean
     one of them                -> Dust (likely), auto clean
     neither                    -> Shade / obstruction
After a clean: PR before vs after is reported as "recovery".

------------------------------------------------------------
6. CLEANING SEQUENCE
------------------------------------------------------------
Robot must start at the park switch (SW1). Full clean = 4 passes:
  1 out with spray + rollers (slow), 2 back, 3 out, 4 back (rollers only).
Each pass ends at a limit switch. Safety stop after 20 s without a switch,
or if both switches read pressed.

------------------------------------------------------------
7. FIRST TESTS (in order)
------------------------------------------------------------
- Upload Dock with nothing connected: Serial shows "NOT FOUND" for sensors,
  Wi-Fi page still opens.
- Add INA226 + ADS1115: both "OK".
- Add DS18B20: "probes found: 2".
- Limit switches: press each, check robot stops (use STOP button on phone).
- Motors: test with the robot lifted off the rails first.
- I-V sweep last, with the multimeter on the capacitors.

Not yet tested on hardware - report any compile error or odd reading.
