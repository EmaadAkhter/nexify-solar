// Host tests for the pure logic (no ESP32 needed):
//   g++ -std=c++17 -O1 -I../../lib/nexify_core test_core.cpp ../../lib/nexify_core/*.cpp -o t && ./t
#include <cstdio>
#include <cmath>
#include <vector>
#include "pv_model.h"
#include "solar.h"
#include "iv_analysis.h"
#include "diagnosis.h"
#include "rtc_codec.h"
#include "clock_check.h"

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void testModel() {
  PvModel m;
  PvPoint mp = m.mpp(1000, 25);
  CHECK(fabsf(mp.v - 18.0f) < 0.6f && fabsf(mp.i - 1.17f) < 0.06f, "mpp at STC %.2fV %.3fA", mp.v, mp.i);
  CHECK(fabsf(m.current(0, 1000, 25) - 1.30f) < 0.01f, "isc");
  CHECK(m.current(m.voc(1000, 25), 1000, 25) < 0.02f, "i(voc)");
  PvPoint ld = m.onLoad(1000, 25, 20.0f);
  CHECK(ld.v > 17 && ld.v < 22.5f, "load point %.2fV", ld.v);
  PvPoint ld5 = m.onLoad(500, 25, 20.0f);
  CHECK(ld5.p < ld.p && ld5.p > 0.2f * ld.p, "half sun load power %.2f vs %.2f", ld5.p, ld.p);
  printf("model: Pmax(STC)=%.2fW  P(20ohm, 1000)=%.2fW  P(20ohm, 500)=%.2fW  P(20ohm, 300)=%.2fW\n",
         mp.p, ld.p, ld5.p, m.onLoad(300, 25, 20).p);
}

static void testSolar() {
  // Mumbai, 21 June 2026 ~12:35 IST (07:05 UTC): sun high, near north of zenith.
  uint32_t t = 1781939100; // 2026-06-20T07:05:00Z
  SunPosition s = sunPosition(t, 19.07f, 72.88f);
  CHECK(s.elevationDeg > 80, "noon elevation %.1f", s.elevationDeg);
  // Midnight IST → sun below horizon
  SunPosition n = sunPosition(t + 12 * 3600, 19.07f, 72.88f);
  CHECK(n.elevationDeg < -40, "midnight elevation %.1f", n.elevationDeg);
  // 9 Dec 2026 12:30 IST (07:00 UTC): winter, elevation ~ 90-19-22.8 = ~48
  uint32_t w = 1796799600;
  SunPosition ws = sunPosition(w, 19.07f, 72.88f);
  CHECK(ws.elevationDeg > 44 && ws.elevationDeg < 52, "winter noon elevation %.1f", ws.elevationDeg);
  CHECK(ws.azimuthDeg > 160 && ws.azimuthDeg < 200, "winter noon azimuth %.1f", ws.azimuthDeg);
  float poa = clearSkyPoa(w, 19.07f, 72.88f, 18, 180);
  CHECK(poa > 800 && poa < 1150, "clear-sky POA %.0f", poa);
  printf("solar: winter noon el=%.1f az=%.1f POA=%.0f W/m2\n", ws.elevationDeg, ws.azimuthDeg, poa);
}

static std::vector<float> V, I;
// Voltage of one half of the panel (18 cells) carrying current i at sunlight g.
static float halfV(const PvModel &m, float i, float g) {
  if (i >= m.isc(g, 35)) return -0.6f;          // bypass diode conducts
  float lo = 0, hi = m.voc(g, 35);
  for (int k = 0; k < 50; k++) { float mid = (lo + hi) / 2; if (m.current(mid, g, 35) > i) lo = mid; else hi = mid; }
  return (lo + hi) / 4;                          // full-panel model → half the cells
}
static void makeSweep(float g, bool shaded, float extraRs) {
  PvModel m; V.clear(); I.clear();
  float isc = m.isc(g, 35);
  for (int k = 299; k >= 0; k--) {               // capacitor charge: i falls, v rises
    float i = isc * k / 300.0f;
    float v = halfV(m, i, g) + halfV(m, i, shaded ? g * 0.4f : g) - i * extraRs;
    if (v < 0) v = 0;
    V.push_back(v); I.push_back(i);
  }
}

static void testIv() {
  std::vector<float> work(400);
  makeSweep(1000, false, 0);
  IvSummary a = analyseIv(V.data(), I.data(), V.size(), work.data());
  CHECK(a.valid && a.humps == 1, "clean humps=%d", a.humps);
  CHECK(a.fillFactor > 0.6f && a.fillFactor < 0.85f, "ff %.2f", a.fillFactor);
  float rs0 = a.rsOhm;
  makeSweep(1000, true, 0);
  IvSummary b = analyseIv(V.data(), I.data(), V.size(), work.data());
  CHECK(b.valid && b.humps >= 2, "shaded humps=%d pmax %.2f vs %.2f", b.humps, b.pmax, a.pmax);
  makeSweep(1000, false, 3.0f);
  IvSummary c = analyseIv(V.data(), I.data(), V.size(), work.data());
  CHECK(c.rsOhm > rs0 * 1.5f, "rs %.2f vs %.2f", c.rsOhm, rs0);
  printf("iv: clean Pmax=%.2f FF=%.2f Rs=%.2f | shaded humps=%d Pmax=%.2f | +3ohm Rs=%.2f\n",
         a.pmax, a.fillFactor, rs0, b.humps, b.pmax, c.rsOhm);
  float ov[100], oi[100];
  makeSweep(1000, false, 0);
  int n = downsampleIv(V.data(), I.data(), V.size(), ov, oi, 100);
  CHECK(n >= 30 && n <= 100, "downsample %d", n);
}

static DiagInputs base(uint32_t t, float pr) {
  DiagInputs in; in.t = t; in.sunElevation = 50; in.gClean = 850; in.gTwin = 850;
  in.gSky = 870; in.gClearSky = 950; in.pExp = 15; in.pMeas = 15 * pr;
  in.panelV = 17; in.panelI = 0.85f; in.soilingRatio = 1.0f; in.dustIndex = 2;
  return in;
}

static void testDiagnosis() {
  Diagnosis d;
  DiagResult r = d.update(base(0, 1.0f));
  CHECK(r.verdict == NX_V_HEALTHY, "healthy %d", r.verdict);

  // Dust: PR 0.9 for 11 minutes, twin low and dust sensor high
  d.reset();
  for (uint32_t t = 0; t <= 660; t += 10) {
    DiagInputs in = base(t, 0.90f); in.soilingRatio = 0.90f; in.dustIndex = 40;
    r = d.update(in);
    if (t < 600) CHECK(r.verdict == NX_V_WATCHING, "watching at %u: %d", t, r.verdict);
  }
  CHECK(r.verdict == NX_V_DUST && r.confidence >= 90, "dust %d", r.verdict);

  // Cloud: sunlight low on cell and sky
  d.reset();
  DiagInputs c = base(0, 1.0f); c.gClean = 200; c.gSky = 180; r = d.update(c);
  CHECK(r.verdict == NX_V_CLOUD, "cloud %d", r.verdict);

  // Wiring: sudden step with steady sun → flagged within ~20 s
  d.reset();
  d.update(base(0, 1.0f)); d.update(base(10, 1.0f));
  r = d.update(base(20, 0.55f));
  r = d.update(base(30, 0.55f));
  CHECK(r.verdict == NX_V_WIRING, "wiring step %d", r.verdict);
  // Clears after 5 min of normal output
  for (uint32_t t = 40; t <= 400; t += 10) r = d.update(base(t, 1.0f));
  CHECK(r.verdict == NX_V_HEALTHY, "wiring cleared %d", r.verdict);

  // Open circuit
  d.reset();
  DiagInputs o = base(0, 0.0f); o.panelV = 0; o.panelI = 0; r = d.update(o);
  CHECK(r.verdict == NX_V_WIRING, "open %d", r.verdict);

  // Impossible reading: PR 1.2 three times
  d.reset();
  for (int k = 0; k < 3; k++) r = d.update(base(k * 10, 1.2f));
  CHECK(r.verdict == NX_V_REF_FAULT, "ref fault %d", r.verdict);

  // Shade: low PR, no dust, I–V humps
  d.reset();
  for (uint32_t t = 0; t <= 610; t += 10) {
    DiagInputs in = base(t, 0.80f); in.ivFresh = true; in.iv.valid = true; in.iv.humps = 2;
    r = d.update(in);
  }
  CHECK(r.verdict == NX_V_SHADE, "shade %d", r.verdict);

  // Two-source rule: sky disagrees (much brighter) → uncertain, never dust
  d.reset();
  for (uint32_t t = 0; t <= 610; t += 10) {
    DiagInputs in = base(t, 0.85f); in.gSky = 1300; in.soilingRatio = 0.9f; in.dustIndex = 40;
    r = d.update(in);
  }
  CHECK(r.verdict == NX_V_UNCERTAIN, "two-source uncertain %d", r.verdict);

  // Offline (no sky): clear day lets the clear-sky model be the second source
  d.reset();
  for (uint32_t t = 0; t <= 610; t += 10) {
    DiagInputs in = base(t, 0.88f); in.gSky = NAN; in.soilingRatio = 0.9f; in.dustIndex = 30;
    r = d.update(in);
  }
  CHECK(r.verdict == NX_V_DUST, "offline dust %d", r.verdict);

  // Bench lamp, no internet, no clock: one sunlight source only → uncertain by default…
  d.reset();
  for (uint32_t t = 0; t <= 610; t += 10) {
    DiagInputs in = base(t, 0.80f); in.gClean = 180; in.gTwin = 160; in.gSky = NAN; in.gClearSky = 0;
    in.sunElevation = 45; in.soilingRatio = 0.88f; in.dustIndex = 30;
    r = d.update(in);
  }
  CHECK(r.verdict == NX_V_LOW_LIGHT, "lamp below the real-site threshold %d", r.verdict);
  // …and with the demo settings it calls dust after 6 s on the clean cell alone.
  DiagConfig demo; demo.persistS = 6; demo.wiringClearS = 20; demo.gJudgeMin = 100; demo.trustCleanCell = true;
  Diagnosis dd(demo);
  for (uint32_t t = 0; t <= 8; t += 2) {
    DiagInputs in = base(t, 0.80f); in.gClean = 180; in.gTwin = 160; in.gSky = NAN; in.gClearSky = 0;
    in.sunElevation = 45; in.soilingRatio = 0.88f; in.dustIndex = 30;
    r = dd.update(in);
    if (t < 6) CHECK(r.verdict == NX_V_WATCHING, "demo watching at %u: %d", t, r.verdict);
  }
  CHECK(r.verdict == NX_V_DUST && r.confidence >= 90, "demo dust %d", r.verdict);
  // Demo still refuses when the panel and the clean cell are fine (no dust signs): uncertain, no clean.
  dd.reset();
  for (uint32_t t = 0; t <= 8; t += 2) {
    DiagInputs in = base(t, 0.80f); in.gClean = 180; in.gTwin = 180; in.gSky = NAN; in.gClearSky = 0;
    in.sunElevation = 45; in.soilingRatio = 1.0f; in.dustIndex = 2;
    r = dd.update(in);
  }
  CHECK(r.verdict == NX_V_UNCERTAIN, "demo no dust signs %d", r.verdict);
  // Same lamp at 180 W/m² with the default rules but enough light: still one source → uncertain.
  Diagnosis d2;
  for (uint32_t t = 0; t <= 610; t += 10) {
    DiagInputs in = base(t, 0.80f); in.gSky = NAN; in.gClearSky = 0; in.sunElevation = 45;
    in.soilingRatio = 0.88f; in.dustIndex = 30;
    r = d2.update(in);
  }
  CHECK(r.verdict == NX_V_UNCERTAIN, "one source, real-site rules %d", r.verdict);

  // Night
  d.reset();
  DiagInputs n = base(0, 0); n.sunElevation = -20; n.gClean = 0; n.gClearSky = 0; n.gSky = 0;
  r = d.update(n);
  CHECK(r.verdict == NX_V_LOW_LIGHT, "night %d", r.verdict);
}

static void testRtc() {
  // Known instants: 2026-12-10 08:30:15 UTC, a leap day, a year end, the last DS3231 year.
  const uint32_t cases[] = {1796891415UL, 1709164800UL + 3661, 1735689599UL, 4102444799UL - 86400UL * 366};
  for (uint32_t t : cases) {
    uint8_t r[7]; uint32_t back = 0;
    rtcEncode(t, r);
    CHECK(rtcDecode(r, back) && back == t, "rtc round trip %u -> %u", (unsigned)t, (unsigned)back);
  }
  uint8_t r[7]; rtcEncode(1796891415UL, r);   // Thursday 10 Dec 2026, 08:30:15
  CHECK(r[0] == 0x15 && r[1] == 0x30 && r[2] == 0x08 && r[4] == 0x10 && r[5] == 0x12 && r[6] == 0x26 && r[3] == 4,
        "rtc registers %02x %02x %02x %u %02x %02x %02x", r[0], r[1], r[2], r[3], r[4], r[5], r[6]);
  // 12-hour mode, 2:05:00 PM on 1 Jan 2025
  const uint8_t pm[7] = {0x00, 0x05, 0x40 | 0x20 | 0x02, 3, 0x01, 0x01, 0x25};
  uint32_t t = 0;
  CHECK(rtcDecode(pm, t) && t == 1735740300UL, "12-hour PM %u", (unsigned)t);
  // A chip that was never set (reads 2000-01-01) or holds nonsense is rejected.
  const uint8_t unset[7] = {0, 0, 0, 1, 0x01, 0x01, 0x00};
  const uint8_t feb30[7] = {0, 0, 0, 1, 0x30, 0x02, 0x26};
  CHECK(!rtcDecode(unset, t) && !rtcDecode(feb30, t), "bad times rejected");
  // Every day for 75 years: civil ⇄ days agree
  bool ok = true;
  for (int32_t z = daysFromCivil(2024, 1, 1); z < daysFromCivil(2099, 12, 31); z++) {
    int32_t y; uint32_t m, d; civilFromDays(z, y, m, d);
    if (daysFromCivil(y, m, d) != z) { ok = false; break; }
  }
  CHECK(ok, "civil date round trip");
}

static void testClockCheck() {
  ClockCheck c;
  for (int k = 0; k < 20; k++) c.update(-30, 0);            // real night, dark
  CHECK(!c.suspect(), "dark night is fine");
  for (int k = 0; k < 20; k++) c.update(40, 800);           // real day, bright
  CHECK(!c.suspect(), "bright day is fine");
  for (int k = 0; k < 20; k++) c.update(3, 120);            // dusk
  CHECK(!c.suspect(), "dusk is fine");
  for (int k = 0; k < 4; k++) c.update(-40, 900);           // clock says night, cells see the sun
  CHECK(!c.suspect(), "four bright-night readings are not enough");
  c.update(-40, 900);
  CHECK(c.suspect(), "five in a row: clock is wrong");
  for (int k = 0; k < 10; k++) c.update(-40, 0);            // dark again: still not trusted
  CHECK(c.suspect(), "stays suspect at night");
  for (int k = 0; k < 4; k++) c.update(30, 700);
  CHECK(c.suspect(), "needs five good readings to trust it again");
  c.update(30, 700);
  CHECK(!c.suspect(), "clock and cells agree again");
  // A cloud between two bright readings starts the count again.
  for (int k = 0; k < 4; k++) c.update(-40, 900);
  c.update(-40, 50);
  for (int k = 0; k < 4; k++) c.update(-40, 900);
  CHECK(!c.suspect(), "count restarts after a dim reading");
  c.update(-40, 900);
  CHECK(c.suspect(), "then trips");
  c.reset();
  CHECK(!c.suspect(), "reset after the clock is set");
  c.update(NAN, 900); c.update(-40, NAN);
  CHECK(!c.suspect(), "NaN ignored");
}

int main() {
  testModel(); testSolar(); testIv(); testDiagnosis(); testRtc(); testClockCheck();
  printf(fails ? "%d FAILED\n" : "all host tests passed\n", fails);
  return fails ? 1 : 0;
}
