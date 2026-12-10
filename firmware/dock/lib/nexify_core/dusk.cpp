#include "dusk.h"

const char *DuskDetector::phaseName() const {
  switch (phase_) {
    case LightPhase::Night: return "night";
    case LightPhase::Day: return "day";
    case LightPhase::Evening: return "evening";
    default: return "waiting for a full night";
  }
}

bool DuskDetector::update(uint32_t t, float g) {
  if (g != g) return false;                          // NaN: no reading

  // A long enough dark spell is a night, whatever came before it. Car lights
  // or a torch for a minute or two don't break it: only light that lasts
  // morningHoldS does.
  if (g < c_.darkG) {
    lit_ = false;
    if (!dark_) { dark_ = true; darkSince_ = t; }
    if (t - darkSince_ >= c_.nightMinS && phase_ != LightPhase::Night) {
      phase_ = LightPhase::Night;
      rising_ = false;
    }
  } else {
    if (!lit_) { lit_ = true; litSince_ = t; }
    if (t - litSince_ >= c_.morningHoldS) dark_ = false;
  }

  switch (phase_) {
    case LightPhase::Night:
      // Morning: the light stays above morningG for morningHoldS.
      if (g >= c_.morningG) {
        if (!rising_) { rising_ = true; riseSince_ = t; }
        if (t - riseSince_ >= c_.morningHoldS) {
          phase_ = LightPhase::Day;
          morningT_ = riseSince_;
          sawBright_ = false; low_ = false;
        }
      } else {
        rising_ = false;                             // a torch or a car's lights: not the morning
      }
      return false;

    case LightPhase::Day: {
      if (g >= c_.brightG) sawBright_ = true;
      if (t - morningT_ < c_.minDayS || !sawBright_ || g >= c_.duskG) {
        low_ = false;
        return false;
      }
      if (!low_) { low_ = true; lowSince_ = t; sumA_ = sumB_ = 0; nA_ = nB_ = 0; }
      uint32_t inRun = t - lowSince_;
      if (inRun < c_.duskHoldS / 2) { sumA_ += g; nA_++; }
      else { sumB_ += g; nB_++; }
      if (inRun < c_.duskHoldS || !nA_ || !nB_) return false;
      float a = sumA_ / nA_, b = sumB_ / nB_;
      if (b <= a * c_.fallRatio + 1.0f) {            // still getting darker: dusk
        phase_ = LightPhase::Evening;
        duskT_ = t;
        low_ = false;
        return true;
      }
      low_ = false;                                  // dim but steady: a storm, look again
      return false;
    }

    default:                                         // Unknown, Evening: wait for a night
      return false;
  }
}
