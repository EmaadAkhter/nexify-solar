// ina226.h — minimal INA226 driver. We do the current maths ourselves from
// the raw shunt voltage, so the calibration register is not needed, and the
// fast mode used by the I–V sweep is just a different config word.
#pragma once
#include <Arduino.h>
#include <Wire.h>

class Ina226 {
 public:
  bool begin(TwoWire &w, uint8_t addr);
  bool present();
  // Normal mode: 1.1 ms conversions, 16-sample average → quiet readings (~35 ms).
  void setNormalMode();
  // Sweep mode: 140 µs conversions, no averaging → a new V,I pair every ~0.3 ms.
  void setFastMode();
  // Raw readings
  bool readShuntVolts(float &v);
  bool readBusVolts(float &v);
  // Both at once (two register reads). Returns false on an I²C error.
  bool read(float &busV, float &amps, float shuntOhms, float calFactor);

 private:
  bool readReg(uint8_t reg, uint16_t &val);
  bool writeReg(uint8_t reg, uint16_t val);
  TwoWire *w_ = nullptr;
  uint8_t addr_ = 0x40;
};
