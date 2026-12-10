#include "settings.h"
#include <Preferences.h>
#include <stddef.h>
#include "config.h"

Settings settings;
static Preferences prefs;
static const uint16_t SETTINGS_VERSION = 1;

static void defaults() {
  settings.shuntOhms = SHUNT_OHMS;
  settings.currentCal = 1.0f;
  settings.cleanWm2PerV = REFCELL_WM2_PER_V;
  settings.twinWm2PerV = REFCELL_WM2_PER_V;
  settings.ratioBaseline = 0;
  settings.dustBaseline = 0;
  settings.rsBaseline = 0;
  settings.prCal = 1.0f;
  settings.impStc = PANEL_IMP_STC;
  settings.vmpStc = PANEL_VMP_STC;
  settings.panelProbe = 0;
  settings.relayActiveLow = RELAY_ACTIVE_LOW;
  settings.lastCleanEpoch = 0;
  settings.demoMode = false;
  settings.sprayFirst = false;
  settings.iscStc = PANEL_ISC_STC;
  settings.vocStc = PANEL_VOC_STC;
}

// Lengths of the records written by older firmware: before 0.5.0 (everything up
// to demoMode) and 0.5.0–0.7.x (everything up to iscStc).
static const size_t V1_LEN = offsetof(Settings, demoMode);
static const size_t V2_LEN = offsetof(Settings, iscStc);

void settingsLoad() {
  defaults();
  prefs.begin("nexify", true);
  size_t n = prefs.getBytesLength("s");
  bool ok = prefs.getUShort("ver", 0) == SETTINGS_VERSION && (n == sizeof(Settings) || n == V1_LEN || n == V2_LEN);
  if (ok) prefs.getBytes("s", &settings, n);   // an older, shorter record keeps the new defaults
  prefs.end();
}

void settingsSave() {
  prefs.begin("nexify", false);
  prefs.putUShort("ver", SETTINGS_VERSION);
  prefs.putBytes("s", &settings, sizeof(Settings));
  prefs.end();
}

void settingsReset() {
  defaults();
  settingsSave();
}

void settingsPrint(Stream &s) {
  s.printf("shunt_ohms      %.5f\n", settings.shuntOhms);
  s.printf("current_cal     %.4f\n", settings.currentCal);
  s.printf("clean_wm2_per_v %.1f\n", settings.cleanWm2PerV);
  s.printf("twin_wm2_per_v  %.1f\n", settings.twinWm2PerV);
  s.printf("ratio_baseline  %.4f\n", settings.ratioBaseline);
  s.printf("dust_baseline   %.4f V\n", settings.dustBaseline);
  s.printf("rs_baseline     %.3f ohm\n", settings.rsBaseline);
  s.printf("pr_cal          %.4f\n", settings.prCal);
  s.printf("isc/voc stc     %.3f A / %.2f V\n", settings.iscStc, settings.vocStc);
  s.printf("imp/vmp stc     %.3f A / %.2f V\n", settings.impStc, settings.vmpStc);
  s.printf("panel_probe     %u\n", settings.panelProbe);
  s.printf("relay_active_low %d\n", settings.relayActiveLow);
  s.printf("last_clean      %lu\n", (unsigned long)settings.lastCleanEpoch);
  s.printf("demo_mode       %d\n", settings.demoMode);
  s.printf("clean_order     %s\n", settings.sprayFirst ? "spray first" : "dry first, spray if needed");
}
