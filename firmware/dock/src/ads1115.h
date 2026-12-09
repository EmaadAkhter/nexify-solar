// ads1115.h — minimal ADS1115 driver: single-shot, single-ended reads.
#pragma once
#include <Arduino.h>
#include <Wire.h>

enum class AdsGain : uint16_t {   // full-scale range
  FS_6V144 = 0, FS_4V096 = 1, FS_2V048 = 2, FS_1V024 = 3, FS_0V512 = 4, FS_0V256 = 5,
};
enum class AdsRate : uint16_t {   // samples per second
  SPS_8 = 0, SPS_16 = 1, SPS_32 = 2, SPS_64 = 3, SPS_128 = 4, SPS_250 = 5, SPS_475 = 6, SPS_860 = 7,
};

class Ads1115 {
 public:
  bool begin(TwoWire &w, uint8_t addr);
  bool present();
  // Volts on channel 0..3 (against GND). Returns false on I²C error or timeout.
  bool readVolts(uint8_t channel, AdsGain gain, AdsRate rate, float &volts);
  // Average of n readings.
  bool readAverage(uint8_t channel, AdsGain gain, AdsRate rate, uint8_t n, float &volts);
 private:
  bool readReg(uint8_t reg, uint16_t &val);
  bool writeReg(uint8_t reg, uint16_t val);
  TwoWire *w_ = nullptr;
  uint8_t addr_ = 0x48;
};
