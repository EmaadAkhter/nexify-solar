// diagnosis.h — the decision engine from the Stage 2 deck (decision table),
// adapted to the parts actually bought:
//   Layer 1  clean reference cell  (ADS1115 A0)  → true sunlight
//   Layer 2  twin reference cell   (ADS1115 A1)  → sunlight through dust
//   Layer 3  optical dust sensor   (ADS1115 A2)  → the dust itself
//   Layer 4  sky data: Open-Meteo when online, clear-sky model offline
//
// Rules:
//   * Two-source rule: the panel is blamed only when two independent sunlight
//     sources agree sunlight is normal.
//   * Impossible-reading check: PR above 1.05 means a reference is wrong.
//   * Persistence filter: output must stay low for 10 minutes (clouds pass).
//   * Sudden-step path: a big drop with steady sunlight skips the filter, so
//     wiring faults are flagged in under 2 minutes.
//   * Fail-safe default: when sources disagree, the verdict is "uncertain" and
//     no cleaning is ever started on one sensor's word.
// Pure C++, so the same code runs in the host tests.
#pragma once
#include <stdint.h>
#include <math.h>
#include "iv_analysis.h"
#include "../../../common/nexify_link.h"

struct DiagConfig {
  float gJudgeMin = 300;        // W/m²: below this, don't judge the panel
  float prLow = 0.94f;          // PR below this is a loss worth acting on (≈5% after noise)
  uint32_t persistS = 600;      // 10-minute persistence filter
  float prImpossible = 1.05f;   // panel beats the clean reference → reference fault
  float stepDrop = 0.30f;       // PR falls by this much in one 10 s step…
  float stepMaxGChange = 0.10f; // …while sunlight changed less than 10% → wiring path
  float skyAgree = 0.35f;       // two sunlight sources "agree" within ±35%
  float cloudFraction = 0.60f;  // clean cell below 60% of clear sky → cloudy
  float soilingRatioDusty = 0.95f;  // twin ÷ clean (re-baselined after each clean)
  float dustIndexDusty = 15.0f;     // % above clean-glass baseline
  float rsRiseFault = 1.5f;     // series resistance 1.5× the clean baseline…
  float rsRiseMinOhm = 0.5f;    // …and at least 0.5 Ω more (a corroded connector adds ohms) → wiring
  uint32_t ivMaxAgeS = 1800;    // an I–V sweep older than 30 min is not used
  uint32_t wiringClearS = 300;  // a wiring verdict holds until 5 min of normal output
  bool trustCleanCell = false;  // demo/bench: the clean cell alone may say sunlight is normal
                                // (a lamp indoors has no sky data or clear-sky curve to agree with)
  bool aloneNeedsBothLayers = true;  // no clock and no internet: nothing can confirm the sunlight,
                                     // so dust is called only if the twin cell AND the dust sensor see it
};

struct DiagInputs {
  uint32_t t = 0;            // seconds (monotonic or unix)
  float sunElevation = 0;    // degrees
  float gClean = 0, gTwin = 0;   // W/m²
  float gSky = NAN;          // Open-Meteo tilted irradiance; NaN when unknown/stale
  float gClearSky = 0;       // clear-sky model on the panel plane
  float pMeas = 0, pExp = 0; // W
  float panelV = 0, panelI = 0;
  float soilingRatio = NAN;  // NaN when the twin/clean ratio has no baseline yet
  float dustIndex = NAN;     // NaN when the dust sensor failed its self-test
  bool  ivFresh = false;     // a sweep within ivMaxAgeS
  IvSummary iv;
  float rsBaseline = 0;      // series resistance from the last clean-panel sweep
};

struct DiagResult {
  NxVerdict verdict = NX_V_STARTING;
  uint8_t confidence = 0;
  float pr = NAN;
  float lossPct = 0;
  uint8_t layersOk = 0;      // bitmask 1 clean, 2 twin, 4 dust, 8 sky
  const char *reason = "";   // one plain sentence for logs and the dashboard
};

class Diagnosis {
 public:
  explicit Diagnosis(const DiagConfig &c = DiagConfig()) : c_(c) {}
  void setConfig(const DiagConfig &c) { c_ = c; }
  const DiagConfig &config() const { return c_; }
  DiagResult update(const DiagInputs &in);
  void reset();
 private:
  DiagConfig c_;
  uint32_t lowSince_ = 0;
  bool haveLast_ = false;
  float lastPr_ = 0, lastG_ = 0;
  int stepCount_ = 0;
  int highPrCount_ = 0;
  bool wiringLatched_ = false;
  uint32_t normalSince_ = 0;
  DiagResult last_;
};
