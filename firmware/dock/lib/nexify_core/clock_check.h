// clock_check.h — does the clock agree with the daylight?
//
// Strong light on the clean reference cell while the clock puts the sun below
// the horizon can't happen outdoors: the clock is wrong (a flat coin cell, a
// 12-hour mix-up) or so is the site's position or time zone in config.h.
// While the clock disagrees, the dock stops trusting it: no automatic
// cleaning, and it judges sunlight on the cells alone.
#pragma once
#include <stdint.h>

struct ClockCheckConfig {
  float nightElevDeg = -2.0f;   // the clock says the sun is below this…
  float dayElevDeg = 15.0f;     // …or well up, above this
  float strongG = 200.0f;       // W/m² on the clean cell: daylight, not a street lamp
  uint8_t readings = 5;         // in a row before it changes its mind
};

class ClockCheck {
 public:
  // Once per reading: the sun elevation from the clock, and the clean cell.
  void update(float clockElevDeg, float gClean);
  bool suspect() const { return suspect_; }
  void reset() { suspect_ = false; bad_ = good_ = 0; }   // after the clock is set again
  const ClockCheckConfig &config() const { return c_; }

 private:
  ClockCheckConfig c_;
  bool suspect_ = false;
  uint8_t bad_ = 0, good_ = 0;
};
