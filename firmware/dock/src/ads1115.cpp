#include "ads1115.h"

static const uint8_t REG_CONV = 0x00, REG_CONFIG = 0x01;
static const float FS_VOLTS[] = {6.144f, 4.096f, 2.048f, 1.024f, 0.512f, 0.256f};
static const uint16_t RATE_MS[] = {130, 65, 33, 17, 9, 5, 3, 2};

bool Ads1115::begin(TwoWire &w, uint8_t addr) {
  w_ = &w; addr_ = addr;
  return present();
}

bool Ads1115::present() {
  uint16_t v;
  return readReg(REG_CONFIG, v);
}

bool Ads1115::readVolts(uint8_t ch, AdsGain gain, AdsRate rate, float &volts) {
  if (ch > 3) return false;
  uint16_t cfg = 0x8000                          // start single conversion
               | ((0b100 + ch) << 12)            // MUX: AINx vs GND
               | ((uint16_t)gain << 9)
               | 0x0100                          // single-shot mode
               | ((uint16_t)rate << 5)
               | 0x0003;                         // comparator off
  if (!writeReg(REG_CONFIG, cfg)) return false;
  delay(RATE_MS[(uint16_t)rate]);
  uint16_t status = 0;
  uint32_t t0 = millis();
  do {
    if (!readReg(REG_CONFIG, status)) return false;
    if (millis() - t0 > 200) return false;
  } while (!(status & 0x8000));                  // OS bit set = conversion done
  uint16_t raw;
  if (!readReg(REG_CONV, raw)) return false;
  volts = (int16_t)raw * FS_VOLTS[(uint16_t)gain] / 32768.0f;
  return true;
}

bool Ads1115::readAverage(uint8_t ch, AdsGain gain, AdsRate rate, uint8_t n, float &volts) {
  float sum = 0;
  for (uint8_t k = 0; k < n; k++) {
    float v;
    if (!readVolts(ch, gain, rate, v)) return false;
    sum += v;
  }
  volts = sum / n;
  return true;
}

bool Ads1115::readReg(uint8_t reg, uint16_t &val) {
  w_->beginTransmission(addr_);
  w_->write(reg);
  if (w_->endTransmission(false) != 0) return false;
  if (w_->requestFrom((int)addr_, 2) != 2) return false;
  val = ((uint16_t)w_->read() << 8) | w_->read();
  return true;
}

bool Ads1115::writeReg(uint8_t reg, uint16_t val) {
  w_->beginTransmission(addr_);
  w_->write(reg);
  w_->write(val >> 8);
  w_->write(val & 0xFF);
  return w_->endTransmission() == 0;
}
