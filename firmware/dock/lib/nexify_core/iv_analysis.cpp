#include "iv_analysis.h"
#include <math.h>

IvSummary analyseIv(const float *v, const float *i, int n, float *p) {
  IvSummary s;
  s.points = n;
  if (n < 20) return s;

  // Isc: mean current over the first few samples (capacitor near 0 V).
  float iscSum = 0; int k0 = n < 40 ? 3 : 5;
  for (int k = 0; k < k0; k++) iscSum += i[k];
  s.isc = iscSum / k0;
  s.voc = 0;
  for (int k = 0; k < n; k++) if (v[k] > s.voc) s.voc = v[k];
  if (s.isc < 0.01f || s.voc < 1.0f) return s;

  // Smoothed power curve (3-point moving average) to keep noise out of hump detection.
  for (int k = 0; k < n; k++) {
    int a = k > 0 ? k - 1 : k, b = k < n - 1 ? k + 1 : k;
    p[k] = (v[a] * i[a] + v[k] * i[k] + v[b] * i[b]) / 3.0f;
  }
  int kmax = 0;
  for (int k = 1; k < n; k++) if (p[k] > p[kmax]) kmax = k;
  s.pmax = v[kmax] * i[kmax];
  s.vmp = v[kmax]; s.imp = i[kmax];
  s.fillFactor = s.pmax / (s.voc * s.isc);

  // Humps: local maxima whose drop to the next valley on both sides is > 4% of Pmax.
  // Walk the curve: track candidate peak, confirm it once power falls far enough.
  float prom = 0.04f * p[kmax];
  float peak = p[0], valley = p[0];
  bool rising = true; int humps = 0;
  for (int k = 1; k < n; k++) {
    if (rising) {
      if (p[k] > peak) peak = p[k];
      else if (peak - p[k] > prom) { humps++; rising = false; valley = p[k]; }
    } else {
      if (p[k] < valley) valley = p[k];
      else if (p[k] - valley > prom) { rising = true; peak = p[k]; }
    }
  }
  if (rising && peak - p[n - 1] <= prom) {
    // curve ended while still near a peak: count it only if nothing counted yet
    if (humps == 0) humps = 1;
  }
  s.humps = humps;

  // Series resistance: least-squares slope -dV/dI at the Voc end of the curve
  // (current between ~1% and 12% of Isc). There the diode's own slope is almost
  // constant, so a rise means added series resistance.
  double sx = 0, sy = 0, sxx = 0, sxy = 0; int m = 0;
  for (int k = 0; k < n; k++) {
    if (i[k] <= 0.12f * s.isc && i[k] >= 0.01f * s.isc) {
      sx += i[k]; sy += v[k]; sxx += i[k] * i[k]; sxy += i[k] * v[k]; m++;
    }
  }
  if (m >= 4) {
    double den = m * sxx - sx * sx;
    if (fabs(den) > 1e-9) s.rsOhm = (float)fabs((m * sxy - sx * sy) / den);
  }
  s.valid = true;
  return s;
}

int downsampleIv(const float *v, const float *i, int n, float *ov, float *oi, int outN) {
  if (n <= 0 || outN <= 0) return 0;
  if (n <= outN) { for (int k = 0; k < n; k++) { ov[k] = v[k]; oi[k] = i[k]; } return n; }
  float vmax = 0; for (int k = 0; k < n; k++) if (v[k] > vmax) vmax = v[k];
  int out = 0, k = 0;
  for (int j = 0; j < outN && k < n; j++) {
    float target = vmax * j / (outN - 1);
    while (k < n - 1 && v[k] < target) k++;
    if (out == 0 || v[k] > ov[out - 1]) { ov[out] = v[k]; oi[out] = i[k]; out++; }
  }
  return out;
}
