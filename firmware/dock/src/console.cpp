// console.cpp — serial commands for bring-up and calibration (115200 baud).
// Type "help" in the PlatformIO serial monitor. The commands follow the
// build-and-test order on the wiring sheet (§9).
#include "ota.h"
#include "mqtt.h"
#include <Arduino.h>
#include "console.h"
#include "app.h"
#include "settings.h"
#include "outputs.h"
#include "robot.h"
#include "cloud.h"
#include "config.h"
#include "identity.h"
#include "link.h"
#include "rtc.h"

static String line;

static void help() {
  Serial.println(F(
    "--- Nexify dock console ---\n"
    "status                 everything at a glance\n"
    "scan                   I2C scan (expect 0x40, 0x48; 0x68 if a clock module is fitted)\n"
    "read                   take one reading now\n"
    "sweep                  run an I-V sweep now (keep fingers off C1)\n"
    "clean | abort | clear  start a cleaning run / stop and go home / clear a robot fault\n"
    "relay on|off           K1 to capacitor / to load (listen for the click)\n"
    "out <ms> | back <ms>   jog the carriage (max 10 s, stops at switches)\n"
    "roller <ms>            run the brush motor\n"
    "pump <ms>              run the pump (point the nozzle away from the electronics)\n"
    "stop                   all motors and pump off\n"
    "cal current <A>        multimeter reads <A> amps now: correct the shunt\n"
    "cal cells <W/m2>       both cells clean, true sunlight now is <W/m2>\n"
    "cal match              both cells clean: make twin read the same as clean\n"
    "cal baseline           panel and coupon just cleaned by hand: set dust + ratio baselines\n"
    "cal pr                 clean panel, good sun: make PR read 1.00\n"
    "cal panel              clean panel, good sun: sweep and learn Isc/Voc/Imp/Vmp and the Rs baseline\n"
    "cal clean              panel, both cells and dust window just cleaned, good light:\n"
    "                       cal match + cal baseline + cal pr in one step\n"
    "probe swap             swap which DS18B20 is panel / air\n"
    "relaylow 0|1           relay module polarity (1 = switches on LOW)\n"
    "clock                  time, where it came from, clock module state\n"
    "clock set YYYY-MM-DD HH:MM  set the time by hand, local 24-hour (sites with no internet)\n"
    "demo on|off            fast timings and cells-only judging for the bench / video (off by itself after 6 h)\n"
    "order dry|spray        cleaning order: dry first, spray if needed (default) / spray first\n"
    "settings | factory     show calibration / reset it to config.h\n"
    "wifi                   open the Wi-Fi setup hotspot again\n"
    "mqtt | mqtt reset      MQTT link status / drop this dock's key and certificate\n"
    "id                     device id, key state, API address, paired box\n"
    "pair key <32 hex>      store the device key from provisioning\n"
    "pair url <https://..>  API address (Rust backend)\n"
    "pair id <id>           override the device id (default dock-<mac>)\n"
    "pair box | forget      accept a new control box for 3 min / forget the box\n"
    "pair claim             get a claim code for the web console\n"
    "ota                    firmware version, slot and any update waiting\n"
    "reboot"));
}

static bool startsWith(const String &s, const char *p) { return s.startsWith(p); }

static void run(String cmd) {
  cmd.trim();
  if (!cmd.length()) return;
  String arg = "";
  int sp = cmd.indexOf(' ');
  if (sp > 0) { arg = cmd.substring(sp + 1); arg.trim(); }
  const char *why = "";

  if (cmd == "help" || cmd == "?") help();
  else if (cmd == "status") appPrintStatus(Serial);
  else if (cmd == "ota") otaPrint(Serial);
  else if (cmd == "mqtt") mqttPrint(Serial);
  else if (cmd == "mqtt reset") mqttForget();
  else if (cmd == "scan") sensors.i2cScan(Serial);
  else if (cmd == "read") { app.last = sensors.read(); appPrintStatus(Serial); }
  else if (cmd == "sweep") appRunSweep(true);
  else if (cmd == "clean") { appRequestClean("manual_console", &why); Serial.println(why); }
  else if (cmd == "abort") { appAbortClean("Stopped from the serial console"); Serial.println("aborting"); }
  else if (cmd == "clear") { robotClearFault(); Serial.println("fault cleared"); }
  else if (cmd == "relay on") { relayToCapacitor(true); Serial.println("K1 → capacitor side (NO)"); }
  else if (cmd == "relay off") { relayToCapacitor(false); Serial.println("K1 → load (NC)"); }
  else if (startsWith(cmd, "out ")) Serial.println(robotManual(+DRIVE_DUTY, 0, false, arg.toInt()) ? "jog out" : "busy");
  else if (startsWith(cmd, "back ")) Serial.println(robotManual(-DRIVE_DUTY, 0, false, arg.toInt()) ? "jog back" : "busy");
  else if (startsWith(cmd, "roller ")) Serial.println(robotManual(0, ROLLER_DUTY, false, arg.toInt()) ? "roller on" : "busy");
  else if (startsWith(cmd, "pump ")) Serial.println(robotManual(0, 0, true, arg.toInt()) ? "pump on" : "busy");
  else if (cmd == "stop") { robotManual(0, 0, false, 1); outputsAllOff(); Serial.println("stopped"); }
  else if (startsWith(cmd, "cal current ")) {
    float meter = String(cmd.substring(12)).toFloat();
    float i; float v;
    if (sensors.readPanelFast(v, i) && i > 0.05f && meter > 0.05f) {
      settings.currentCal *= meter / i; settingsSave();
      Serial.printf("current_cal = %.4f\n", settings.currentCal);
    } else Serial.println("need at least 50 mA flowing");
  }
  else if (startsWith(cmd, "cal cells ")) {
    float g = String(cmd.substring(10)).toFloat();
    Reading r = sensors.read();
    if (g > 100 && r.vClean > 0.02f && r.vTwin > 0.02f) {
      settings.cleanWm2PerV = g / r.vClean; settings.twinWm2PerV = g / r.vTwin; settingsSave();
      Serial.printf("clean %.1f, twin %.1f W/m2 per V\n", settings.cleanWm2PerV, settings.twinWm2PerV);
    } else Serial.println("need sunlight on both cells and a value above 100");
  }
  else if (cmd == "cal match") {
    Reading r = sensors.read();
    if (r.vTwin > 0.02f) { settings.twinWm2PerV = r.gClean / r.vTwin; settingsSave(); Serial.println("twin matched to clean"); }
    else Serial.println("no light on the twin cell");
  }
  else if (cmd == "cal baseline") {
    Reading r = sensors.read();
    if (!isnan(r.dustRaw) && r.dustRaw > 0.005f) settings.dustBaseline = r.dustRaw;
    if (r.gClean > 150) settings.ratioBaseline = r.gTwin / r.gClean;
    settingsSave();
    Serial.printf("dust baseline %.4f V, ratio baseline %.4f\n", settings.dustBaseline, settings.ratioBaseline);
  }
  else if (cmd == "cal pr") {
    Reading r = sensors.read();
    float tCell = cellTempFromBack(isnan(r.tPanel) ? 30 : r.tPanel, r.gClean);
    settings.prCal = 1.0f; appApplySettings();
    float pe = pvModel.expectedLoadPower(r.gClean, tCell, LOAD_OHMS);
    if (r.gClean > 300 && pe > 0.5f && r.panelP > 0.5f) {
      settings.prCal = r.panelP / pe; settingsSave(); appApplySettings();
      Serial.printf("pr_cal = %.4f\n", settings.prCal);
    } else Serial.println("need > 300 W/m2 and the panel on its load");
  }
  else if (cmd == "cal panel") {
    if (app.last.gClean < 300) Serial.println("need > 300 W/m2 on the clean cell");
    else if (appRunSweep(true)) {
      // This panel's own Isc and Voc at STC, from the sweep and the light and
      // temperature it was taken in, so the model fits it in dim light as well as bright.
      const IvSummary &s = app.sweep.summary;
      PvParams p = pvModel.params();
      p.iscStc = 1; p.vocStc = 1;
      PvModel unit(p);
      float isc1 = unit.isc(app.sweep.g, app.sweep.tCell), voc1 = unit.voc(app.sweep.g, app.sweep.tCell);
      if (isc1 > 0.1f && voc1 > 0.5f) {
        p.vocStc = PANEL_VOC_STC; p.iscStc = PANEL_ISC_STC;
        PvModel def(p);   // Voc's log term doesn't scale: solve with the config value, then correct the offset
        settings.iscStc = s.isc / isc1;
        settings.vocStc = PANEL_VOC_STC + (s.voc - def.voc(app.sweep.g, app.sweep.tCell)) / (1.0f + p.betaVoc * (app.sweep.tCell - 25.0f));
      }
      settings.impStc = settings.iscStc * s.imp / s.isc;
      settings.vmpStc = settings.vocStc * s.vmp / s.voc;
      settings.rsBaseline = s.rsOhm;
      settingsSave(); appApplySettings();
      Serial.printf("Isc_stc %.3f A, Voc_stc %.2f V, Imp_stc %.3f A, Vmp_stc %.2f V, Rs baseline %.3f ohm\n",
                    settings.iscStc, settings.vocStc, settings.impStc, settings.vmpStc, settings.rsBaseline);
    }
  }
  else if (cmd == "cal clean") { String m; appCalibrateClean(m); Serial.println(m); }
  else if (cmd == "clock") {
    rtcPrint(Serial);
    if (app.clockSuspect) Serial.println("check      the clock says night while the cells see full sun: not trusted for cleaning.\n"
                                         "           Fix the time (Wi-Fi or 'clock set') or SITE_LAT/LON/TZ_INFO in config.h.");
    else if (rtcSource() == CLOCK_NONE) Serial.println("check      no clock: sunlight judged on the cells (dust needs both dust layers),\n"
                                                       "           cleaning at dusk as the cells see it");
    else Serial.println("check      clock agrees with the daylight");
  }
  else if (startsWith(cmd, "clock set ")) {
    int y, mo, d, h, mi;
    String m;
    if (sscanf(arg.c_str() + 4, "%d-%d-%d %d:%d", &y, &mo, &d, &h, &mi) == 5) rtcSetLocal(y, mo, d, h, mi, m);
    else m = "use clock set YYYY-MM-DD HH:MM (24-hour, local time), e.g. clock set 2026-12-10 18:45";
    Serial.println(m);
  }
  else if (cmd == "demo on" || cmd == "demo off") {
    appSetDemo(cmd == "demo on");
    Serial.println(settings.demoMode ? "demo mode ON: readings every 2 s, acts after 6 s, cleans any time (2 min apart), off by itself in 6 h"
                                     : "demo mode OFF: real-site timings");
  }
  else if (cmd == "demo") Serial.printf("demo mode %s\n", settings.demoMode ? "ON" : "OFF");
  else if (cmd == "order dry" || cmd == "order spray") {
    settings.sprayFirst = cmd == "order spray"; settingsSave();
    Serial.println(settings.sprayFirst ? "spray first: wet pass out and back, then a dry pass out and back"
                                       : "dry first: brush out and back, spray only if the dust sensor still sees dust");
  }
  else if (cmd == "order") Serial.println(settings.sprayFirst ? "spray first" : "dry first, spray if needed");
  else if (cmd == "probe swap") { settings.panelProbe = settings.panelProbe ? 0 : 1; settingsSave(); Serial.printf("panel probe = %u\n", settings.panelProbe); }
  else if (startsWith(cmd, "relaylow ")) { settings.relayActiveLow = arg.toInt() != 0; settingsSave(); relayToCapacitor(false); Serial.println("saved"); }
  else if (cmd == "settings") settingsPrint(Serial);
  else if (cmd == "factory") { settingsReset(); appApplySettings(); Serial.println("calibration reset"); }
  else if (cmd == "wifi") cloudStartPortal();
  else if (cmd == "id") { identityPrint(Serial); Serial.printf("box        %s\n", linkPaired() ? linkBoxMac().c_str() : "not paired"); }
  else if (startsWith(cmd, "pair key ")) {
    String key = cmd.substring(9); key.trim(); key.toLowerCase();
    bool hex = key.length() == 32;
    for (unsigned k = 0; hex && k < key.length(); k++) hex = isxdigit(key[k]);
    if (hex) { identitySetKey(key); Serial.println("key saved: uploads are now signed"); }
    else Serial.println("the key is 32 hex characters (from provision.py)");
  }
  else if (startsWith(cmd, "pair url ")) {
    String u = cmd.substring(9); u.trim();
    if (u.startsWith("https://") || u.startsWith("http://")) { identitySetApiBase(u); Serial.println("API address saved"); }
    else Serial.println("give a full address, e.g. pair url https://api.example.com");
  }
  else if (startsWith(cmd, "pair id ")) {
    String id = cmd.substring(8); id.trim();
    bool ok = id.length() >= 3 && id.length() <= 32;
    for (unsigned k = 0; ok && k < id.length(); k++) ok = isalnum(id[k]) || id[k] == '-' || id[k] == '_';
    if (ok) { identitySetId(id); Serial.println("device id saved"); } else Serial.println("3-32 letters, digits, - or _");
  }
  else if (cmd == "pair box") linkOpenPairing();
  else if (cmd == "pair forget") linkForget();
  else if (cmd == "pair claim") {
    String code, url, msg; uint16_t exp;
    if (cloudRequestClaimCode(code, url, exp, msg)) Serial.printf("claim code %s (valid %u min)\n%s\n", code.c_str(), exp / 60, url.c_str());
    else Serial.println(msg);
  }
  else if (cmd == "reboot") { outputsAllOff(); delay(100); ESP.restart(); }
  else Serial.printf("unknown: %s (type help)\n", cmd.c_str());
}

void consolePoll() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') { if (line.length()) { Serial.printf("> %s\n", line.c_str()); run(line); } line = ""; }
    else if (line.length() < 80) line += c;
  }
}
