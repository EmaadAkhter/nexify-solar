// pv_model.h — how much power the panel *should* be making right now.
//
// Uses the explicit single-exponential I–V model built from the four
// datasheet points (Isc, Voc, Imp, Vmp), corrected for sunlight and cell
// temperature. Pure C++, no Arduino: also built by the host tests.
//
// Our prototype panel does not run at its maximum power point. In normal
// running it feeds a fixed 20 Ω load, so the expected power is found where
// the model's I–V curve crosses the load line I = V / R. The I–V sweep gives
// the true maximum, which is compared with expectedPmax().
#pragma once

struct PvParams {
  float iscStc = 1.30f;    // A at 1000 W/m², 25 °C (measured 1.13–1.30 A)
  float vocStc = 22.5f;    // V
  float impStc = 1.17f;    // A  (estimate: ~0.9 × Isc; set from a clean sweep)
  float vmpStc = 18.0f;    // V  (estimate: ~0.8 × Voc; set from a clean sweep)
  float alphaIsc = 0.0005f;   // 1/°C, Isc temperature coefficient
  float betaVoc = -0.0032f;   // 1/°C, Voc temperature coefficient
  int   cellsInSeries = 36;
  float ideality = 1.3f;
  float calFactor = 1.0f;     // learned once on a clean panel so PR reads 1.00
};

struct PvPoint { float v, i, p; };

class PvModel {
 public:
  explicit PvModel(const PvParams &p = PvParams()) : p_(p) {}
  void setParams(const PvParams &p) { p_ = p; }
  const PvParams &params() const { return p_; }

  // Panel current at voltage v for sunlight g (W/m²) and cell temperature t (°C).
  float current(float v, float g, float t) const;
  float voc(float g, float t) const;
  float isc(float g, float t) const;

  // Where the panel sits on a resistive load of rLoad ohms.
  PvPoint onLoad(float g, float t, float rLoad) const;
  // Maximum power point.
  PvPoint mpp(float g, float t) const;

  float expectedLoadPower(float g, float t, float rLoad) const { return onLoad(g, t, rLoad).p * p_.calFactor; }
  float expectedPmax(float g, float t) const { return mpp(g, t).p * p_.calFactor; }

 private:
  PvParams p_;
};

// Cell temperature from the back-of-panel probe. The cell runs a few degrees
// hotter than the back sheet; ~3 °C per 1000 W/m² (Sandia model).
inline float cellTempFromBack(float tBack, float g) { return tBack + 3.0f * g / 1000.0f; }
