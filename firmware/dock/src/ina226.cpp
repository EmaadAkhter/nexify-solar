#include "ina226.h"

// Registers
static const uint8_t REG_CONFIG = 0x00, REG_SHUNT = 0x01, REG_BUS = 0x02, REG_DIE_ID = 0xFF;
// Config: AVG[11:9] VBUSCT[8:6] VSHCT[5:3] MODE[2:0]; bit 14 is always 1.
// Normal: AVG=16 (010), VBUSCT=1.1ms (100), VSHCT=1.1ms (100), MODE=shunt+bus continuous (111)
static const uint16_t CFG_NORMAL = 0x4000 | (0b010 << 9) | (0b100 << 6) | (0b100 << 3) | 0b111;
// Fast:   AVG=1  (000), VBUSCT=140us (000), VSHCT=140us (000), continuous
static const uint16_t CFG_FAST   = 0x4000 | 0b111;

bool Ina226::begin(TwoWire &w, uint8_t addr) {
  w_ = &w; addr_ = addr;
  if (!present()) return false;
  writeReg(REG_CONFIG, 0x8000);  // reset
  delay(2);
  setNormalMode();
  return true;
}

bool Ina226::present() {
  uint16_t id;
  return readReg(REG_DIE_ID, id) && id == 0x2260;
}

void Ina226::setNormalMode() { writeReg(REG_CONFIG, CFG_NORMAL); }
void Ina226::setFastMode() { writeReg(REG_CONFIG, CFG_FAST); }

bool Ina226::readShuntVolts(float &v) {
  uint16_t raw;
  if (!readReg(REG_SHUNT, raw)) return false;
  v = (int16_t)raw * 2.5e-6f;   // 2.5 µV per bit
  return true;
}

bool Ina226::readBusVolts(float &v) {
  uint16_t raw;
  if (!readReg(REG_BUS, raw)) return false;
  v = raw * 1.25e-3f;           // 1.25 mV per bit
  return true;
}

bool Ina226::read(float &busV, float &amps, float shuntOhms, float cal) {
  float vs;
  if (!readShuntVolts(vs) || !readBusVolts(busV)) return false;
  amps = vs / shuntOhms * cal;
  // Bus voltage is measured at IN− (after the shunt); add the shunt drop back.
  busV += vs;
  return true;
}

bool Ina226::readReg(uint8_t reg, uint16_t &val) {
  w_->beginTransmission(addr_);
  w_->write(reg);
  if (w_->endTransmission(false) != 0) return false;
  if (w_->requestFrom((int)addr_, 2) != 2) return false;
  val = ((uint16_t)w_->read() << 8) | w_->read();
  return true;
}

bool Ina226::writeReg(uint8_t reg, uint16_t val) {
  w_->beginTransmission(addr_);
  w_->write(reg);
  w_->write(val >> 8);
  w_->write(val & 0xFF);
  return w_->endTransmission() == 0;
}
