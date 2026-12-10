// sim_world.cpp — the physical dock: sun, clouds, dust, the panel's I–V curve,
// the reference cells, the dust sensor, the temperature probes, the relay and
// tracer capacitor, the carriage on its rail, and the I²C chips register by
// register. Written from the datasheets and the wiring sheet, not from the
// firmware, so the firmware is checked against something independent.
#include "sim.h"
#include "sim_internal.h"
#include <Wire.h>
#include <DallasTemperature.h>
#include "pins.h"
#include "config.h"

namespace sim {
WorldCfg cfg;
WorldState W;
std::vector<RunRec> runs;
double lastManualCmd = -1e18;
bool nightGuard = true;

static const double RAIL = 1.37;           // m between the switch actuation points
static const double HARD_STOP = 0.012;     // m of travel past a switch before the end stop
static const double C1 = 0.0094, R3 = 10.0, BLEED = 10000.0, RQ1 = 0.03;
static const double D2R = M_PI / 180.0;

// ------------------------------------------------------------------ sun and sky
void sunPos(double t, double &elDeg, double &azDeg);
double sunElevation(double t) { double el, az; sunPos(t, el, az); return el; }
void sunPos(double t, double &elDeg, double &azDeg) {
  double jd = t / 86400.0 + 2440587.5, T = (jd - 2451545.0) / 36525.0;
  double L0 = fmod(280.46646 + T * (36000.76983 + T * 0.0003032), 360.0);
  double M = 357.52911 + T * (35999.05029 - 0.0001537 * T);
  double e = 0.016708634 - T * (0.000042037 + 0.0000001267 * T);
  double Mr = M * D2R;
  double C = sin(Mr) * (1.914602 - T * (0.004817 + 0.000014 * T)) + sin(2 * Mr) * (0.019993 - 0.000101 * T) + sin(3 * Mr) * 0.000289;
  double om = (125.04 - 1934.136 * T) * D2R;
  double lam = (L0 + C - 0.00569 - 0.00478 * sin(om)) * D2R;
  double eps0 = 23 + (26 + (21.448 - T * (46.815 + T * (0.00059 - T * 0.001813))) / 60) / 60;
  double eps = (eps0 + 0.00256 * cos(om)) * D2R;
  double decl = asin(sin(eps) * sin(lam));
  double y = tan(eps / 2) * tan(eps / 2), L0r = L0 * D2R;
  double eot = 4 / D2R * (y * sin(2 * L0r) - 2 * e * sin(Mr) + 4 * e * y * sin(Mr) * cos(2 * L0r) -
                          0.5 * y * y * sin(4 * L0r) - 1.25 * e * e * sin(2 * Mr));
  double minUtc = fmod(t, 86400.0) / 60.0;
  double tst = minUtc + eot + 4 * 72.88;
  double ha = (tst / 4 - 180) * D2R, lat = 19.07 * D2R;
  double cz = sin(lat) * sin(decl) + cos(lat) * cos(decl) * cos(ha);
  double z = acos(std::max(-1.0, std::min(1.0, cz)));
  elDeg = 90 - z / D2R;
  double az = acos(std::max(-1.0, std::min(1.0, (sin(lat) * cz - sin(decl)) / (cos(lat) * sin(z) + 1e-12)))) / D2R;
  azDeg = ha > 0 ? fmod(az + 180, 360) : fmod(540 - az, 360);
}

double poaClear(double t) {
  double el, az;
  sunPos(t, el, az);
  if (el <= 0) return 0;
  double cz = sin(el * D2R);
  double ghi = 0.93 * 1098 * cz * exp(-0.057 / cz);           // Haurwitz, with Mumbai winter haze
  double e0 = 1361 * (1 + 0.033 * cos(2 * M_PI * fmod(t / 86400.0, 365.25) / 365.25));
  double kt = std::min(0.9, ghi / (e0 * cz));
  double kd = kt <= 0.22 ? 1 - 0.09 * kt : kt <= 0.8 ? 0.9511 - 0.1604 * kt + 4.388 * kt * kt - 16.638 * pow(kt, 3) + 12.336 * pow(kt, 4) : 0.165;
  double dhi = kd * ghi, dni = (ghi - dhi) / cz;
  double b = PANEL_TILT_DEG * D2R;
  double cosAoi = cz * cos(b) + cos(el * D2R) * sin(b) * cos((az - 180) * D2R);
  return dni * std::max(0.0, cosAoi) + dhi * (1 + cos(b)) / 2 + ghi * 0.2 * (1 - cos(b)) / 2;
}

static double hash01(uint64_t k) {
  k ^= k >> 33; k *= 0xff51afd7ed558ccdULL; k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53ULL; k ^= k >> 33;
  return (k >> 11) * (1.0 / 9007199254740992.0);
}

// Cloud transmittance now: 1 on a clear day.
static double skyK(double t) {
  int day = (int)floor((t - cfg.day0Utc) / 86400.0);
  Sky s = day >= 0 && day < 32 ? cfg.sky[day] : SKY_CLEAR;
  if (s == SKY_CLEAR) return 1.0;
  if (s == SKY_OVERCAST) return 0.30 + 0.06 * sin(t / 900.0) + 0.03 * sin(t / 173.0);
  // Passing cumulus: in each 12-minute slot maybe one cloud, 2–6 minutes long, ramps of a minute.
  double slot = floor(t / 720.0);
  double h = hash01((uint64_t)slot * 7919 + 13);
  if (h > 0.45) return 1.0;
  double start = slot * 720 + hash01((uint64_t)slot * 31 + 7) * 300, len = 120 + hash01((uint64_t)slot * 17 + 3) * 240;
  double depth = 0.25 + 0.3 * hash01((uint64_t)slot * 101 + 5);
  if (t < start || t > start + len) return 1.0;
  double edge = std::min(t - start, start + len - t);
  double f = std::min(1.0, edge / 60.0);
  return 1.0 - f * (1.0 - depth);
}

double poaNow() { double t = trueUnix(); return poaClear(t) * skyK(t); }

// Open-Meteo: the hourly forecast, close to the hour's mean but not exact.
double forecastPoa(double t) {
  double s = 0;
  for (int k = -6; k <= 6; k++) s += poaClear(t + k * 300) * skyK(t + k * 300);
  s /= 13;
  return std::max(0.0, s * (1 + cfg.forecastErr * (2 * hash01((uint64_t)(t / 3600)) - 1)));
}

static double tAir(double t) { double h = fmod(t + 5.5 * 3600, 86400) / 3600; return 24 + 6 * sin(2 * M_PI * (h - 9) / 24); }
static void updateBack() {
  double t = trueUnix();
  if (W.tBackAt == 0 || t - W.tBackAt > 7200) { W.tBack = tAir(t) + 0.03 * poaNow(); W.tBackAt = t; return; }
  double dt = t - W.tBackAt;
  if (dt < 1) return;
  double target = tAir(t) + 0.03 * poaNow();
  W.tBack += (target - W.tBack) * (1 - exp(-dt / 300.0));
  W.tBackAt = t;
}

// ------------------------------------------------------------------ dust
static void settleDust() {
  double t = trueUnix();
  if (W.lastDustT == 0) { W.lastDustT = t; return; }
  double dt = t - W.lastDustT;
  if (dt < 1) return;
  double mid = W.lastDustT + dt / 2;
  double hAbs = (mid - cfg.day0Utc) / 3600.0;
  double rate = cfg.dustPerDay / 86400.0;
  for (int k = 0; k < cfg.nDust; k++) {
    const DustEvent &e = cfg.dust[k];
    double a = e.day * 24 + e.fromH, b = e.day * 24 + e.toH;
    if (hAbs >= a && hAbs < b) rate += e.loss / ((b - a) * 3600.0);
  }
  for (int k = 0; k < N_SURF; k++) {
    Surface &s = W.s[k];
    if (t < s.wetUntil) continue;
    s.loose += rate * dt * (1 - cfg.stickyFrac);
    s.sticky += rate * dt * cfg.stickyFrac;
  }
  W.lastDustT = t;
}
double surfLoss(int k) { settleDust(); return std::min(0.9, W.s[k].loose + W.s[k].sticky); }
double panelLossPct() {
  settleDust();
  double s = 0;
  for (int k = 0; k < N_STRIPS; k++) s += std::min(0.9, W.s[k].loose + W.s[k].sticky);
  return 100 * s / N_STRIPS;
}

// ------------------------------------------------------------------ panel: two 18-cell substrings with bypass diodes
struct PanelNow { double iph[2], i0, a, rsSub, rsh; double rExt; bool open; };
static PanelNow pn;
static double pnAt = -1;

static void panelUpdate() {
  double t = trueUnix();
  if (fabs(t - pnAt) < 0.05) return;
  pnAt = t;
  updateBack();
  double g = poaNow() * (1 - panelLossPct() / 100);
  double tc = W.tBack + 3 * g / 1000;
  double vt = 1.380649e-23 * (tc + 273.15) / 1.602176634e-19;
  pn.a = 18 * cfg.ideality * vt;
  double dT = tc - 25;
  double isc = cfg.iscStc * (1 + 0.0005 * dT);
  double vocSub = cfg.vocStc / 2 * (1 - 0.0032 * dT);
  pn.i0 = isc / (exp(vocSub / pn.a) - 1);
  double shade = 1;
  if (cfg.shadeFromH >= 0) {
    double h = localHour(), r = cfg.shadeRampMin / 60;
    double f = 0;
    if (h >= cfg.shadeFromH && h <= cfg.shadeToH) f = std::min(1.0, std::min(h - cfg.shadeFromH, cfg.shadeToH - h) / r);
    shade = 1 - f * (1 - cfg.shadeT);
  }
  pn.iph[0] = isc * g / 1000;
  pn.iph[1] = isc * g / 1000 * shade;
  pn.rsSub = cfg.rsPanel / 2;
  pn.rsh = cfg.rshSub;
  double hAbs = (t - cfg.day0Utc) / 3600.0;
  pn.rExt = cfg.wireOhm + (cfg.faultFromDayH >= 0 && hAbs >= cfg.faultFromDayH ? cfg.extraSeriesOhm : 0);
  pn.open = cfg.openFrom && hAbs >= cfg.openFromDayH;
}

static double subV(double I, int k) {
  double iph = pn.iph[k];
  // iph − i0 (e^{u/a} − 1) − u/rsh − I = 0, solved for the junction voltage u
  double u;
  double x = (iph - I) / pn.i0 + 1;
  u = x > 1e-9 ? pn.a * log(x) : -(I - iph) * pn.rsh;
  for (int it = 0; it < 30; it++) {
    double ex = exp(std::min(u / pn.a, 60.0));
    double f = iph - pn.i0 * (ex - 1) - u / pn.rsh - I;
    double df = -pn.i0 * ex / pn.a - 1 / pn.rsh;
    double du = f / df;
    u -= du;
    if (fabs(du) < 1e-7) break;
  }
  double v = u - I * pn.rsSub;
  return std::max(v, -0.5 - 0.02 * log1p(std::max(0.0, I - iph) / 0.01));   // bypass diode
}
static double panelV(double I) { return subV(I, 0) + subV(I, 1); }
static double panelVoc() { panelUpdate(); if (pn.open) return 0; double lo = 0, hi = 30; for (int k = 0; k < 50; k++) { double m = (lo + hi) / 2; if (panelV(0) > m) lo = m; else hi = m; } return panelV(0); }

// Current with the panel driving a node held at vNode(I) = r·I + v0.
static double solveI(double r, double v0) {
  if (pn.open) return 0;
  double hi = std::max(pn.iph[0], pn.iph[1]) + 0.02, lo = 0;
  if (panelV(0) - v0 <= 0) return 0;
  for (int k = 0; k < 40; k++) {
    double m = (lo + hi) / 2;
    if (panelV(m) - m * (pn.rExt + cfg.shuntOhm) - (r * m + v0) > 0) lo = m; else hi = m;
  }
  return (lo + hi) / 2;
}

// ------------------------------------------------------------------ relay and tracer
static bool contactNO = false, pendingNO = false;
static uint64_t pendingAt = 0;
static bool coilOn() { uint8_t l = pinLevel(PIN_RELAY_K1); return cfg.relayModuleActiveLow ? l == LOW : l == HIGH; }
static bool q1() { return pinLevel(PIN_TRACER_CHARGE); }
static bool q2() { return pinLevel(PIN_TRACER_DISCH); }
static bool inTransit() { return pendingNO != contactNO; }

struct Meas { double I, vNode; };
static Meas measure() {
  panelUpdate();
  if (inTransit() && nowUs - pendingAt < 6000) return {0, contactNO ? W.capV : 0};
  if (!contactNO) { double I = solveI(cfg.loadOhm, 0); return {I, I * cfg.loadOhm}; }
  if (q1()) { double I = solveI(RQ1, W.capV); return {I, W.capV + I * RQ1}; }
  return {0, pn.open ? 0 : panelVoc()};   // C1 floating: the panel is open
}

static void capStep(double dt) {
  double I = 0;
  if (contactNO && q1()) {
    panelUpdate();
    I = solveI(RQ1, W.capV);
    if (q2()) W.panelShortedByTracer++;
  }
  double out = W.capV / BLEED + (q1() && q2() ? W.capV / R3 : 0);
  W.capV += (I - out) * dt / C1;
  if (W.capV < 0) W.capV = 0;
}

// ------------------------------------------------------------------ carriage, brush, pump
static bool parkRaw = true, farRaw = false;
static uint64_t parkChangedAt = 0, farChangedAt = 0;
static uint64_t pumpOnSince = 0;
static bool pumpWasOn = false;
static int runOpen = -1;
static int lastDir = 0;
static int dutyDir(int &duty) {
  int ia = (int)ledcDutyOf(LEDC_CH_DRIVE_IA), ib = (int)ledcDutyOf(LEDC_CH_DRIVE_IB);
  if (ia && ib) { duty = 0; return 0; }
  duty = ia ? ia : ib;
  int d = ia ? +1 : ib ? -1 : 0;
  return d;
}
static bool rollerOn() { return ledcDutyOf(LEDC_CH_ROLLER) > 0 && pinLevel(PIN_ROLLER_IN1) != pinLevel(PIN_ROLLER_IN2); }
bool switchesSettled() { return nowUs - parkChangedAt > 100000 && nowUs - farChangedAt > 100000; }

static void updateSwitches() {
  bool p = W.x <= 0.0005, f = W.x >= RAIL - 0.0005;
  if (p != parkRaw) { parkRaw = p; parkChangedAt = nowUs; wakeRobotTask(); }
  if (f != farRaw) { farRaw = f; farChangedAt = nowUs; wakeRobotTask(); }
}

static void openRun() {
  RunRec r = {};
  r.start = trueUnix();
  r.sunElev = sunElevation(r.start);
  r.manual = r.start - lastManualCmd < 120;
  r.lossBefore = panelLossPct();
  runs.push_back(r);
  runOpen = (int)runs.size() - 1;
  if (nightGuard && !r.manual && r.sunElev < -6)
    fail("automatic clean started at night (true sun %.1f deg, local %.2f h)", r.sunElev, localHour());
}
static void closeRunIfDone() {
  if (runOpen < 0 || rollerOn() || W.x > 0.001 || fabs(W.v) > 0.001 || pinLevel(PIN_PUMP)) return;
  RunRec &r = runs[runOpen];
  r.end = trueUnix();
  r.lossAfter = panelLossPct();
  runOpen = -1;
}

static void carriageStep(double dt) {
  int duty, d = dutyDir(duty);
  double vcmd = d * 0.25 * duty / 255.0;
  // Gear motor: ~80 ms to speed under power; unpowered, the gearbox stops it in ~25 ms.
  double tau = (vcmd == 0 || (vcmd > 0) != (W.v > 0)) ? 0.025 : 0.08;
  W.v += (vcmd - W.v) * std::min(1.0, dt / tau);
  double xn = W.x + W.v * dt;
  if (cfg.stuckAtM > 0 && W.v > 0 && xn >= cfg.stuckAtM && W.x <= cfg.stuckAtM + 1e-6) { xn = cfg.stuckAtM; W.v = 0; }
  if (xn < -HARD_STOP) { if (W.v < -0.02) W.endStopHits++; xn = -HARD_STOP; W.v = 0; }
  if (xn > RAIL + HARD_STOP) { if (W.v > 0.02) W.endStopHits++; xn = RAIL + HARD_STOP; W.v = 0; }
  if (xn < 0) W.maxOvertravelMm = std::max(W.maxOvertravelMm, -xn * 1000);
  if (xn > RAIL) W.maxOvertravelMm = std::max(W.maxOvertravelMm, (xn - RAIL) * 1000);
  double t = trueUnix();
  bool pump = pinLevel(PIN_PUMP);
  if (rollerOn() && fabs(W.v) > 0.01) {
    if (runOpen < 0 && W.v > 0) openRun();
    int dir = W.v > 0 ? 1 : -1;
    if (runOpen >= 0 && dir != lastDir) runs[runOpen].passes++;
    lastDir = dir;
    double a = std::min(W.x, xn), b = std::max(W.x, xn);
    for (int k = 0; k < N_SURF; k++) {
      Surface &s = W.s[k];
      if (s.x < a || s.x >= b) continue;
      settleDust();
      bool wet = pump || t < s.wetUntil;
      if (wet) { s.loose *= 0.1; s.sticky *= 0.4; if (runOpen >= 0) runs[runOpen].wet = true; }
      else s.loose *= 0.3;
    }
  }
  if (pump) {
    for (int k = 0; k < N_SURF; k++) if (fabs(W.s[k].x - xn) < 0.15) W.s[k].wetUntil = t + 120;
    W.waterL += 0.8 / 60 * dt;
    if (fabs(W.v) < 0.005) W.pumpStillS += dt;
  }
  W.x = xn;
  updateSwitches();
}

static uint64_t worldUs = 0;
void worldAdvance(uint64_t to) {
  if (to <= worldUs) return;
  bool pump = pinLevel(PIN_PUMP);
  if (pump && !pumpWasOn) pumpOnSince = to;
  if (pump) W.pumpMaxOnS = std::max(W.pumpMaxOnS, (to - pumpOnSince) / 1e6);
  pumpWasOn = pump;
  while (worldUs < to) {
    int duty, d = dutyDir(duty);
    bool moving = d != 0 || fabs(W.v) > 1e-5;
    bool charging = contactNO && q1();
    bool cap = W.capV > 0.005;
    uint64_t step = to - worldUs;
    if (charging) step = std::min<uint64_t>(step, 20);
    else if (moving) step = std::min<uint64_t>(step, 1000);
    else if (cap) step = std::min<uint64_t>(step, 1000);
    if (inTransit() && pendingAt + 6000 > worldUs) step = std::min<uint64_t>(step, pendingAt + 6000 - worldUs);
    uint64_t saveNow = nowUs;
    nowUs = worldUs + step;                // physics at the step's end
    double dt = step / 1e6;
    if (moving) carriageStep(dt);
    if (charging || cap) capStep(dt);
    if (inTransit() && nowUs >= pendingAt + 6000) {
      if (!contactNO) { Meas m = measure(); if (m.I > 0.1) W.hotRelaySwitches++; }
      contactNO = pendingNO;
    }
    nowUs = saveNow;
    worldUs += step;
    if (!moving && runOpen >= 0) closeRunIfDone();
  }
}

void worldPinChanged(uint8_t pin) {
  if (pin == PIN_RELAY_K1) {
    bool c = coilOn();
    if (c != pendingNO) { pendingNO = c; pendingAt = nowUs; }
  }
  if (pin == 200 + LEDC_CH_DRIVE_IA || pin == 200 + LEDC_CH_DRIVE_IB) {
    if (ledcDutyOf(LEDC_CH_DRIVE_IA) && ledcDutyOf(LEDC_CH_DRIVE_IB)) {
      W.shootThrough++;
      fail("carriage driver: IA and IB driven together (shoot-through)");
    }
  }
  if (pin == PIN_PUMP || pin == 200 + LEDC_CH_ROLLER || pin == 200 + LEDC_CH_DRIVE_IA || pin == 200 + LEDC_CH_DRIVE_IB ||
      pin == PIN_ROLLER_IN1 || pin == PIN_ROLLER_IN2)
    wakeRobotTask();
}

int worldDigitalRead(uint8_t pin) {
  if (pin == PIN_LIMIT_PARK) return W.x <= 0.0005 ? LOW : HIGH;
  if (pin == PIN_LIMIT_FAR) return W.x >= RAIL - 0.0005 ? LOW : HIGH;
  return pinLevel(pin);
}

// ------------------------------------------------------------------ I²C chips
struct Ina226 {
  uint16_t cfgR = 0x4127; uint8_t ptr = 0; uint16_t cal = 0;
  int16_t shunt = 0; uint16_t bus = 0; uint64_t lastConv = 0, cfgAt = 0;
  uint64_t period() const {
    static const int avg[] = {1, 4, 16, 64, 128, 256, 512, 1024};
    static const int ct[] = {140, 204, 332, 588, 1100, 2116, 4156, 8244};
    return (uint64_t)avg[(cfgR >> 9) & 7] * (ct[(cfgR >> 6) & 7] + ct[(cfgR >> 3) & 7]);
  }
  void sample() {
    if (nowUs < cfgAt + period()) return;           // first conversion not finished yet
    if (nowUs - lastConv < period() && lastConv) return;
    lastConv = nowUs;
    Meas m = measure();
    double avgN = (double)(1 << (2 * std::min(3, (int)((cfgR >> 9) & 7))));
    double ns = gauss() * 1.2 / sqrt(avgN), nb = gauss() * 1.0 / sqrt(avgN);
    double vs = m.I * cfg.shuntOhm;
    long rs = lround(vs / 2.5e-6 + ns - 1.0);
    long rb = lround(m.vNode / 1.25e-3 + nb);
    shunt = (int16_t)std::max(-32768L, std::min(32767L, rs));
    bus = (uint16_t)std::max(0L, std::min(0x7FFFL, rb));
  }
  bool write(const uint8_t *b, size_t n) {
    if (!n) return true;
    ptr = b[0];
    if (n >= 3) {
      uint16_t v = (b[1] << 8) | b[2];
      if (ptr == 0) {
        if (v & 0x8000) { cfgR = 0x4127; shunt = 0; bus = 0; lastConv = 0; }
        else cfgR = v | 0x4000;
        cfgAt = nowUs;
      } else if (ptr == 5) cal = v;
    }
    return true;
  }
  bool read(uint8_t *b, size_t n) {
    uint16_t v = 0;
    switch (ptr) {
      case 0: v = cfgR; break;
      case 1: sample(); v = (uint16_t)shunt; break;
      case 2: sample(); v = bus; break;
      case 5: v = cal; break;
      case 0xFE: v = 0x5449; break;
      case 0xFF: v = 0x2260; break;
    }
    if (n > 0) b[0] = v >> 8;
    if (n > 1) b[1] = v & 0xFF;
    return true;
  }
};

static double adsInput(int ch) {
  double g = poaNow();
  switch (ch) {
    case 0: return g * (1 - cfg.cleanCellDirt) / 2272.0 * cfg.cleanCellGain * (1 + 0.001 * gauss());
    case 1: return g * (1 - surfLoss(S_TWIN)) / 2272.0 * cfg.twinCellGain * (1 + 0.001 * gauss());
    case 2: {
      updateBack();
      double off = 1.20 - 0.00005 * g;
      double raw = cfg.dustB0 * (1 + cfg.dustGain * surfLoss(S_COUPON)) * (1 - 0.001 * (W.tBack - 25));
      return (pinLevel(PIN_DUST_LED) ? off - raw : off) + 0.0015 * gauss();
    }
    default: return 0.0;
  }
}

struct Ads1115 {
  uint16_t cfgR = 0x8583; uint8_t ptr = 0; int16_t conv = 0, pending = 0; uint64_t doneAt = 0; bool busy = false;
  void finish() { if (busy && nowUs >= doneAt) { conv = pending; busy = false; } }
  bool write(const uint8_t *b, size_t n) {
    if (!n) return true;
    ptr = b[0] & 3;
    if (n >= 3 && ptr == 1) {
      uint16_t v = (b[1] << 8) | b[2];
      cfgR = v & 0x7FFF;
      if ((v & 0x8000) && (v & 0x0100)) {
        static const double fs[] = {6.144, 4.096, 2.048, 1.024, 0.512, 0.256, 0.256, 0.256};
        static const int sps[] = {8, 16, 32, 64, 128, 250, 475, 860};
        int mux = (v >> 12) & 7;
        double vin = mux >= 4 ? adsInput(mux - 4) : 0;
        double f = fs[(v >> 9) & 7];
        long raw = lround(vin / f * 32768);
        pending = (int16_t)std::max(-32768L, std::min(32767L, raw));
        busy = true;
        doneAt = nowUs + (uint64_t)(1e6 / sps[(v >> 5) & 7] * 1.02) + 25;
      }
    }
    return true;
  }
  bool read(uint8_t *b, size_t n) {
    finish();
    uint16_t v = ptr == 0 ? (uint16_t)conv : ptr == 1 ? (uint16_t)(cfgR | (busy ? 0 : 0x8000)) : 0;
    if (n > 0) b[0] = v >> 8;
    if (n > 1) b[1] = v & 0xFF;
    return true;
  }
};

static uint8_t bcd(int v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }
static int unbcd(uint8_t b) { return (b >> 4) * 10 + (b & 15); }
struct Ds3231 {
  uint8_t ptr = 0;
  double chipNow() { return floor(trueUnix() + W.rtcMinusTrue); }
  void timeRegs(uint8_t r[7]) {
    time_t t = (time_t)chipNow();
    struct tm g; gmtime_r(&t, &g);
    r[0] = bcd(g.tm_sec); r[1] = bcd(g.tm_min); r[2] = bcd(g.tm_hour); r[3] = (uint8_t)(g.tm_wday + 1);
    r[4] = bcd(g.tm_mday); r[5] = bcd(g.tm_mon + 1) | (g.tm_year >= 200 ? 0x80 : 0); r[6] = bcd(g.tm_year % 100);
  }
  bool write(const uint8_t *b, size_t n) {
    if (!n) return true;
    ptr = b[0];
    uint8_t r[7]; timeRegs(r);
    bool timeW = false;
    for (size_t k = 1; k < n; k++, ptr++) {
      if (ptr <= 6) { r[ptr] = b[k]; timeW = true; }
      else if (ptr == 0x0E) W.rtcCtrl = b[k];
      else if (ptr == 0x0F) { if (!(b[k] & 0x80)) W.rtcOsf = false; }
    }
    if (timeW) {
      struct tm g = {};
      g.tm_sec = unbcd(r[0] & 0x7F); g.tm_min = unbcd(r[1] & 0x7F); g.tm_hour = unbcd(r[2] & 0x3F);
      g.tm_mday = unbcd(r[4] & 0x3F); g.tm_mon = unbcd(r[5] & 0x1F) - 1; g.tm_year = 100 + unbcd(r[6]) + ((r[5] & 0x80) ? 100 : 0);
      W.rtcMinusTrue = (double)timegm(&g) - floor(trueUnix());
    }
    return true;
  }
  bool read(uint8_t *b, size_t n) {
    uint8_t r[7]; timeRegs(r);
    for (size_t k = 0; k < n; k++, ptr++) {
      uint8_t p = ptr % 0x13;
      b[k] = p <= 6 ? r[p] : p == 0x0E ? W.rtcCtrl : p == 0x0F ? (uint8_t)(W.rtcOsf ? 0x88 : 0x08) : p == 0x11 ? 25 : 0;
    }
    return true;
  }
};

static Ina226 ina;
static Ads1115 ads;
static Ds3231 ds3231;

bool i2cWrite(uint8_t addr, const uint8_t *b, size_t n) {
  if (addr == I2C_ADDR_INA226) return ina.write(b, n);
  if (addr == I2C_ADDR_ADS1115) return ads.write(b, n);
  if (cfg.ds3231 && addr == I2C_ADDR_DS3231) return ds3231.write(b, n);
  if (cfg.ds3231 && addr == 0x57) return true;
  return false;
}
bool i2cRead(uint8_t addr, uint8_t *b, size_t n) {
  if (addr == I2C_ADDR_INA226) return ina.read(b, n);
  if (addr == I2C_ADDR_ADS1115) return ads.read(b, n);
  if (cfg.ds3231 && addr == I2C_ADDR_DS3231) return ds3231.read(b, n);
  if (cfg.ds3231 && addr == 0x57) { memset(b, 0xFF, n); return true; }
  return false;
}

// ------------------------------------------------------------------ DS18B20 probes
static uint64_t dsReqAt = 0;
static bool dsReq = false;
static float dsLatched[2] = {85.0f, 85.0f};
int dsCount() { return 2; }
void dsRequest() { dsReq = true; dsReqAt = nowUs; }
float dsTempC(int index) {
  if (dsReq && nowUs - dsReqAt >= 750000) {
    updateBack();
    double panel = W.tBack, air = tAir(trueUnix());
    bool airFirst = cfg.airProbeFirst;
    dsLatched[0] = (float)(round((airFirst ? air : panel) * 16) / 16);
    dsLatched[1] = (float)(round((airFirst ? panel : air) * 16) / 16);
    dsReq = false;
  }
  return index >= 0 && index < 2 ? dsLatched[index] : -127.0f;
}
void dsRom(int index, uint8_t rom[8]) {
  static const uint8_t a[8] = {0x28, 0xff, 0x6a, 0x3c, 0x91, 0x16, 0x04, 0x5e};
  static const uint8_t b[8] = {0x28, 0xff, 0x1b, 0x72, 0xa1, 0x16, 0x03, 0xc4};
  memcpy(rom, index == 0 ? a : b, 8);
}

// ------------------------------------------------------------------ for scenarios
double trueLoadCurrent() { panelUpdate(); return contactNO ? 0 : solveI(cfg.loadOhm, 0); }
double truePanelVoc() { panelUpdate(); return panelVoc(); }
double truePanelIsc() { panelUpdate(); return solveI(0, 0); }
bool relayOnCapacitor() { worldAdvance(nowUs); return contactNO; }
bool rollerRunning() { return rollerOn(); }
void addDust(double loss, int a, int b, double sticky) {
  settleDust();
  for (int k = a; k < b; k++) { W.s[k].loose += loss * (1 - sticky); W.s[k].sticky += loss * sticky; }
}

// ------------------------------------------------------------------ at each boot
void worldBootInit(bool powerOn) {
  ina = Ina226(); ads = Ads1115(); ds3231 = Ds3231();
  dsReq = false; dsLatched[0] = dsLatched[1] = 85.0f;
  contactNO = pendingNO = false; worldUs = 0; pnAt = -1;
  parkRaw = W.x <= 0.0005; farRaw = W.x >= RAIL - 0.0005;
  runOpen = -1; pumpWasOn = false;
  if (powerOn) {
    W.capV = 0;
    if (cfg.ds3231 && (!W.rtcEverPowered || !cfg.ds3231Battery)) {
      W.rtcOsf = true; W.rtcCtrl = 0x1C;
      W.rtcMinusTrue = 946684800.0 - floor(trueUnix());      // starts again at 2000-01-01
    }
    if (cfg.ds3231) W.rtcEverPowered = true;
  }
  if (W.s[0].x == 0) {
    for (int k = 0; k < N_STRIPS; k++) W.s[k].x = 0.06 + (k + 0.5) * (1.25 / N_STRIPS);
    W.s[S_TWIN].x = 1.30; W.s[S_COUPON].x = 0.04;
  }
}
}  // namespace sim

// ------------------------------------------------------------------ Wire and the 1-Wire library
using namespace sim;
TwoWire Wire;
bool TwoWire::begin(int, int, uint32_t f) { freq_ = f; started_ = true; return true; }
uint8_t TwoWire::endTransmission(bool) {
  advanceUs((uint64_t)((tx_.size() + 1) * 9 * 1e6 / freq_) + 40);
  return i2cWrite(addr_, tx_.data(), tx_.size()) ? 0 : 2;
}
uint8_t TwoWire::requestFromImpl(uint8_t addr, uint8_t n) {
  advanceUs((uint64_t)((n + 1) * 9 * 1e6 / freq_) + 40);
  rx_.assign(n, 0); rxPos_ = 0;
  if (!i2cRead(addr, rx_.data(), n)) { rx_.clear(); return 0; }
  return n;
}

void DallasTemperature::begin() { advanceUs(3000); }
bool DallasTemperature::getAddress(uint8_t *addr, uint8_t index) {
  if (index >= dsCount()) return false;
  dsRom(index, addr);
  return true;
}
void DallasTemperature::requestTemperatures() { advanceUs(1000); dsRequest(); }
float DallasTemperature::getTempC(const uint8_t *addr) {
  advanceUs(12000);
  uint8_t r0[8]; dsRom(0, r0);
  return dsTempC(memcmp(addr, r0, 8) == 0 ? 0 : 1);
}
