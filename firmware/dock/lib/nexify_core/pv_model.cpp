#include "pv_model.h"
#include <math.h>

static float thermalVoltage(float tC) { return 8.617333e-5f * (tC + 273.15f); }

float PvModel::isc(float g, float t) const {
  if (g <= 0) return 0;
  return p_.iscStc * (g / 1000.0f) * (1.0f + p_.alphaIsc * (t - 25.0f));
}

float PvModel::voc(float g, float t) const {
  if (g <= 1.0f) return 0;
  float v = p_.vocStc * (1.0f + p_.betaVoc * (t - 25.0f)) +
            p_.cellsInSeries * p_.ideality * thermalVoltage(t) * logf(g / 1000.0f);
  return v > 0 ? v : 0;
}

float PvModel::current(float v, float g, float t) const {
  float is = isc(g, t), vo = voc(g, t);
  if (is <= 0 || vo <= 0) return 0;
  // Shape constants come from the STC ratios, which change little with g and t.
  float ri = p_.impStc / p_.iscStc, rv = p_.vmpStc / p_.vocStc;
  float c2 = (rv - 1.0f) / logf(1.0f - ri);
  float c1 = (1.0f - ri) * expf(-rv / c2);
  float i = is * (1.0f - c1 * (expf(v / (c2 * vo)) - 1.0f));
  return i > 0 ? i : 0;
}

PvPoint PvModel::onLoad(float g, float t, float r) const {
  PvPoint pt{0, 0, 0};
  float vo = voc(g, t);
  if (vo <= 0 || r <= 0) return pt;
  float lo = 0, hi = vo;  // f(lo) = Isc > 0, f(hi) = -Voc/R < 0
  for (int k = 0; k < 40; k++) {
    float mid = 0.5f * (lo + hi);
    if (current(mid, g, t) - mid / r > 0) lo = mid; else hi = mid;
  }
  pt.v = 0.5f * (lo + hi);
  pt.i = pt.v / r;
  pt.p = pt.v * pt.i;
  return pt;
}

PvPoint PvModel::mpp(float g, float t) const {
  PvPoint pt{0, 0, 0};
  float vo = voc(g, t);
  if (vo <= 0) return pt;
  const float gr = 0.6180339887f;
  float a = 0, b = vo;
  float c = b - gr * (b - a), d = a + gr * (b - a);
  for (int k = 0; k < 40; k++) {
    if (c * current(c, g, t) > d * current(d, g, t)) b = d; else a = c;
    c = b - gr * (b - a); d = a + gr * (b - a);
  }
  pt.v = 0.5f * (a + b);
  pt.i = current(pt.v, g, t);
  pt.p = pt.v * pt.i;
  return pt;
}
