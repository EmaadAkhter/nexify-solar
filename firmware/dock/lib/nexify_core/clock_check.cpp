#include "clock_check.h"

void ClockCheck::update(float elev, float g) {
  if (elev != elev || g != g) return;                 // NaN: no clock or no cell reading
  bool strong = g >= c_.strongG;
  if (strong && elev < c_.nightElevDeg) {
    good_ = 0;
    if (bad_ < 255) bad_++;
    if (bad_ >= c_.readings) suspect_ = true;         // bright "night": the clock is wrong
  } else if (strong && elev > c_.dayElevDeg) {
    bad_ = 0;
    if (good_ < 255) good_++;
    if (good_ >= c_.readings) suspect_ = false;       // sun up by the clock and by the cells
  } else {
    bad_ = good_ = 0;                                 // dusk, dawn or cloud: proves nothing
  }
}
