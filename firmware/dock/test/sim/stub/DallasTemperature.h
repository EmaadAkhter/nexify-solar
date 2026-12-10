// DS18B20 stand-in: the simulated probes on the 1-Wire pin (sim_world.cpp).
#pragma once
#include <Arduino.h>
#include <OneWire.h>
typedef uint8_t DeviceAddress[8];
class DallasTemperature {
 public:
  explicit DallasTemperature(OneWire *w) : w_(w) {}
  void begin();
  void setWaitForConversion(bool) {}
  bool getAddress(uint8_t *addr, uint8_t index);
  bool setResolution(const uint8_t *, uint8_t) { return true; }
  void requestTemperatures();
  float getTempC(const uint8_t *addr);
 private:
  OneWire *w_;
};
