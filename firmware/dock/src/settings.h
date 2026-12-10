// settings.h — calibration values kept in flash (NVS). Each starts from
// config.h and can be changed from the serial console during bring-up.
#pragma once
#include <Arduino.h>

struct Settings {
  float shuntOhms;       // INA226 shunt
  float currentCal;      // multiply measured current by this (multimeter check)
  float cleanWm2PerV;    // clean reference cell: W/m² per volt
  float twinWm2PerV;     // twin reference cell
  float ratioBaseline;   // twin ÷ clean right after a clean (0 = not set yet)
  float dustBaseline;    // dust sensor ON−OFF volts on clean glass (0 = not set yet)
  float rsBaseline;      // series resistance from a clean-panel sweep (0 = not set)
  float prCal;           // PR calibration factor (model × prCal = clean panel)
  float impStc, vmpStc;  // panel max-power point at STC (from a clean sweep)
  uint8_t panelProbe;    // which DS18B20 (0/1) is on the panel back
  bool relayActiveLow;
  uint32_t lastCleanEpoch;
  // Added in 0.5.0. New fields go at the end: settingsLoad() reads a shorter,
  // older record and keeps the defaults for anything after it.
  bool demoMode;         // fast timings, judge on the cells alone (bench / video)
  bool sprayFirst;       // cleaning order: spray pass first (else dry first, spray if needed)
  // Added in 0.8.0: the panel's own Isc and Voc at STC, learned by "cal panel".
  float iscStc, vocStc;
};

extern Settings settings;

void settingsLoad();
void settingsSave();
void settingsReset();   // back to config.h values
void settingsPrint(Stream &s);
