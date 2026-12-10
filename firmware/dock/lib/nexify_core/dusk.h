// dusk.h — day, night and dusk from the clean reference cell alone.
//
// For a dock with no clock (no internet, no DS3231, not set by hand): it can
// still clean at dusk, the way it would with a clock. Dusk is the cell's light
// falling under 30 W/m² and staying there for 20 minutes while it keeps
// getting darker, at least 8 hours after a morning that came after a real
// night (4 hours of dark). A storm cloud in the afternoon rarely does all of
// that, and nothing here can happen in the middle of the night: the dock must
// have seen a whole day first.
#pragma once
#include <stdint.h>

struct DuskConfig {
  float darkG = 5.0f;             // W/m²: night
  float morningG = 20.0f;         // light rising above this after a night: morning
  float brightG = 200.0f;         // the day must have had real sun at least once
  float duskG = 30.0f;            // light under this…
  uint32_t nightMinS = 4 * 3600;  // a night is at least 4 h of dark
  uint32_t morningHoldS = 300;    // above morningG for 5 min in a row
  uint32_t duskHoldS = 1200;      // …for 20 min in a row
  uint32_t minDayS = 8 * 3600;    // and no earlier than 8 h after the morning
  float fallRatio = 0.7f;         // the last 10 min average at most 70% of the first 10 (+1 W/m²)
};

enum class LightPhase : uint8_t {
  Unknown,   // since start-up: no full night seen yet, so no dusk this day
  Night,     // a real night: waiting for the morning
  Day,       // morning seen: dusk counts from minDayS after it
  Evening,   // dusk seen: waiting for the next night
};

class DuskDetector {
 public:
  // Once per reading: monotonic seconds (uptime) and the clean cell in W/m².
  // Returns true once, at dusk.
  bool update(uint32_t t, float gClean);
  LightPhase phase() const { return phase_; }
  const char *phaseName() const;
  // Seconds since the morning (Day/Evening), or 0.
  uint32_t sinceMorning(uint32_t t) const { return (phase_ == LightPhase::Day || phase_ == LightPhase::Evening) ? t - morningT_ : 0; }
  // Seconds since dusk (Evening), or 0.
  uint32_t sinceDusk(uint32_t t) const { return phase_ == LightPhase::Evening ? t - duskT_ : 0; }
  const DuskConfig &config() const { return c_; }
  void setConfig(const DuskConfig &c) { c_ = c; }
  void reset() { *this = DuskDetector(c_); }

  DuskDetector() {}
  explicit DuskDetector(const DuskConfig &c) : c_(c) {}

 private:
  DuskConfig c_;
  LightPhase phase_ = LightPhase::Unknown;
  bool dark_ = false, lit_ = false, rising_ = false, low_ = false, sawBright_ = false;
  uint32_t darkSince_ = 0, litSince_ = 0, riseSince_ = 0, morningT_ = 0, duskT_ = 0, lowSince_ = 0;
  float sumA_ = 0, sumB_ = 0;     // light in the first and second half of the low run
  uint32_t nA_ = 0, nB_ = 0;
};
