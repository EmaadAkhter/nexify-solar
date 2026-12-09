// sensors.h — everything the dock measures, in one reading.
#pragma once
#include <Arduino.h>
#include "ina226.h"
#include "ads1115.h"

struct Reading {
  uint32_t epoch = 0;          // unix time, 0 if the clock is not set yet
  uint32_t ms = 0;             // millis() when taken
  bool panelOk = false, refOk = false, dustOk = false, tempOk = false;
  float panelV = 0, panelI = 0, panelP = 0;
  float vClean = 0, vTwin = 0;       // reference cell volts
  float gClean = 0, gTwin = 0;       // W/m²
  float soilingRatio = NAN;          // (twin/clean) / baseline; NaN without baseline or light
  float dustRaw = NAN;               // LED-on minus LED-off photo signal, volts
  float dustIndex = NAN;             // % above clean baseline
  float tPanel = NAN, tAir = NAN;
};

class Sensors {
 public:
  bool begin();                // returns false if the I²C chips are missing
  Reading read();              // ~0.3 s: panel, cells, dust, temperatures
  bool readPanelFast(float &v, float &i);   // single fast INA226 read for the sweep
  float readDustRaw();         // pulsed IR measurement, NaN on error
  Ina226 &ina() { return ina_; }
  Ads1115 &ads() { return ads_; }
  int tempProbeCount() const { return probes_; }
  bool inaOk() const { return inaOk_; }
  bool adsOk() const { return adsOk_; }
  // ROM code of probe k as 16 hex characters (empty if not found).
  String probeRom(int k);
  void i2cScan(Stream &s);
 private:
  Ina226 ina_;
  Ads1115 ads_;
  bool inaOk_ = false, adsOk_ = false;
  int probes_ = 0;
  bool tempRequested_ = false;
};

extern Sensors sensors;
