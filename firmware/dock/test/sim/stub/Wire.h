// I²C bus stand-in: transactions go to the simulated chips (sim_world.cpp) and
// take the time they would at the bus speed.
#pragma once
#include <Arduino.h>
#include <vector>

class TwoWire {
 public:
  bool begin(int sda = -1, int scl = -1, uint32_t freq = 100000);
  void setClock(uint32_t f) { freq_ = f; }
  void beginTransmission(uint8_t addr) { addr_ = addr; tx_.clear(); }
  void beginTransmission(int addr) { beginTransmission((uint8_t)addr); }
  size_t write(uint8_t b) { tx_.push_back(b); return 1; }
  size_t write(const uint8_t *b, size_t n) { tx_.insert(tx_.end(), b, b + n); return n; }
  uint8_t endTransmission(bool stop = true);
  uint8_t requestFrom(uint8_t addr, uint8_t n) { return requestFromImpl(addr, n); }
  uint8_t requestFrom(int addr, int n) { return requestFromImpl((uint8_t)addr, (uint8_t)n); }
  int available() { return (int)(rx_.size() - rxPos_); }
  int read() { return rxPos_ < rx_.size() ? rx_[rxPos_++] : -1; }
 private:
  uint8_t requestFromImpl(uint8_t addr, uint8_t n);
  uint8_t addr_ = 0;
  uint32_t freq_ = 100000;
  bool started_ = false;
  std::vector<uint8_t> tx_, rx_;
  size_t rxPos_ = 0;
};
extern TwoWire Wire;
