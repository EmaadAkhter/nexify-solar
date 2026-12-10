#include "app.h"
#include <time.h>
#include "config.h"
#include "settings.h"
#include "outputs.h"
#include "robot.h"
#include "link.h"
#include "cloud.h"
#include "solar.h"
#include "compat.h"
#include "rtc.h"
#include "clock_check.h"
#include "dusk.h"
#include <esp_timer.h>

AppState app;
PvModel pvModel;
Diagnosis diagnosis;

static uint32_t lastRead = 0, lastRecord = 0, lastLink = 0;
static NxVerdict lastEventVerdict = NX_V_STARTING;
static NxRobotState lastRobotState = NX_R_DOCKED;
static ClockCheck clockCheck;
static DuskDetector dusk;             // day/night/dusk from the clean cell, for a dock with no clock
static bool duskNow = false;          // set by sense() on the reading where dusk was seen
static bool clockWasSuspect = false;
static uint32_t demoSinceMs = 0;      // demo mode switches itself off DEMO_MAX_MS after this
static bool bootEventsPending = false; // "boot" and "inventory" wait for the clock

static uint32_t nowEpoch() { time_t t = time(nullptr); return t > 1700000000 ? (uint32_t)t : 0; }
// Seconds since start-up. Unlike millis() / 1000 it doesn't wrap after 49 days.
static uint32_t uptimeS() { return (uint32_t)(esp_timer_get_time() / 1000000LL); }

static String fmt(float v, int dp = 3) {
  if (isnan(v) || isinf(v)) return "null";
  return String(v, dp);
}

static void queueEvent(const char *type, const String &dataJson);

void appApplySettings() {
  PvParams p;
  p.iscStc = settings.iscStc; p.vocStc = settings.vocStc;
  p.impStc = settings.impStc; p.vmpStc = settings.vmpStc;
  p.calFactor = settings.prCal;
  pvModel.setParams(p);

  DiagConfig dc;                       // the defaults are the real-site rules
  if (settings.demoMode) {
    dc.persistS = DEMO_PERSIST_S;
    dc.wiringClearS = DEMO_WIRING_CLEAR_S;
    dc.gJudgeMin = DEMO_G_JUDGE_MIN;
    dc.trustCleanCell = true;
  }
  diagnosis.setConfig(dc);
}

void appSetDemo(bool on) {
  settings.demoMode = on;
  demoSinceMs = millis();
  settingsSave();
  appApplySettings();
  diagnosis.reset();                   // its timers were counting in the other mode
  app.cleanPlanned = false;
  queueEvent("mode", String("{\"demo\":") + (on ? "true" : "false") + "}");
}

// Both reference cells, the dust window and the panel are clean, in good light:
// one step that does "cal match", "cal baseline" and "cal pr" together.
bool appCalibrateClean(String &msg) {
  if (robotBusy() || tracerBusy()) { msg = "the robot or a sweep is running: try again when it is parked"; return false; }
  Reading r = sensors.read();
  float gMin = settings.demoMode ? DEMO_G_JUDGE_MIN : 300.0f;
  if (!r.panelOk || !r.refOk) { msg = "INA226 or ADS1115 not answering (try scan)"; return false; }
  if (r.gClean < gMin || r.vTwin < 0.02f) {
    msg = String("need at least ") + (int)gMin + " W/m2 on both cells (now " + String(r.gClean, 0) + ")";
    return false;
  }
  float tCell = cellTempFromBack(isnan(r.tPanel) ? 30.0f : r.tPanel, r.gClean);
  PvParams p = pvModel.params(); p.calFactor = 1.0f;
  float pe = PvModel(p).expectedLoadPower(r.gClean, tCell, LOAD_OHMS);
  if (pe < 0.2f || r.panelP < 0.2f) { msg = "need the panel on its load making at least 0.2 W"; return false; }

  settings.twinWm2PerV = r.gClean / r.vTwin;   // twin reads the same as clean
  settings.ratioBaseline = 1.0f;               // …so twin ÷ clean on clean glass is 1
  bool dust = !isnan(r.dustRaw) && r.dustRaw > 0.005f;
  if (dust) settings.dustBaseline = r.dustRaw;
  settings.prCal = r.panelP / pe;              // PR reads 1.00 on this clean panel
  settingsSave();
  appApplySettings();
  diagnosis.reset();
  app.cleanPlanned = false; app.pendingRatioBaseline = false;
  msg = String("calibrated: pr_cal ") + String(settings.prCal, 4) + ", twin " + String(settings.twinWm2PerV, 1) +
        " W/m2 per V, dust baseline " + (dust ? String(settings.dustBaseline, 4) + " V" : String("not set (no dust signal: check the IR LED and A2)"));
  return true;
}

static void queueEvent(const char *type, const String &dataJson) {
  uint32_t t = nowEpoch();
  if (!t) return;
  cloudQueue(String("{\"k\":\"e\",\"t\":") + t + ",\"type\":\"" + type + "\",\"data\":" + dataJson + "}");
}

// What is attached to this dock, for the console's device page.
static void queueInventory() {
  String j = "{\"items\":[";
  auto item = [&](const char *slot, const char *kind, const String &serial, bool ok) {
    if (j[j.length() - 1] != '[') j += ',';
    j += "{\"slot\":\""; j += slot; j += "\",\"kind\":\""; j += kind;
    j += "\",\"serial\":\""; j += serial; j += "\",\"status\":\""; j += ok ? "ok" : "missing"; j += "\"}";
  };
  item("ina226", "power", "0x40", sensors.inaOk());
  item("ads1115", "adc", "0x48", sensors.adsOk());
  for (int k = 0; k < 2; k++) {
    String rom = sensors.probeRom(k);
    item(k == 0 ? "ds18b20:0" : "ds18b20:1", "temp", rom, rom.length() > 0);
  }
  if (rtcPresent()) item("rtc", "clock", "0x68", !rtcLostPower());
  item("box", "controlbox", linkBoxMac(), linkPaired());
  j += "]}";
  queueEvent("inventory", j);
}

void appBegin() {
  appApplySettings();
  demoSinceMs = millis();
  if (settings.demoMode) Serial.println("[app] demo mode is ON (switches itself off in 6 h; 'demo off' to stop now)");
  bootEventsPending = true;            // sent once the clock is set (events need a time)
}

// ---------------------------------------------------------------------------
// Cleaning window: dawn or dusk, when the glass is cool and output is small.
static bool inCleanWindow(float elev) {
  return elev <= CLEAN_WINDOW_MAX_ELEV && elev >= CLEAN_WINDOW_MIN_ELEV;
}

static uint32_t findNextWindow(uint32_t from) {
  if (!from) return 0;
  for (uint32_t t = from; t < from + 36UL * 3600UL; t += 300) {
    float e = sunPosition(t, SITE_LAT, SITE_LON).elevationDeg;
    if (inCleanWindow(e)) {
      // prefer evening (sun going down) or morning equally: first window wins
      return t;
    }
  }
  return 0;
}

bool appRequestClean(const char *trigger, const char **reason) {
  bool ok = robotStartClean(reason);
  if (ok) {
    app.cleanTrigger = trigger;
    app.cleanAborted = false;
    app.preCleanPr = isnan(app.diag.pr) ? app.lastJudgedPr : app.diag.pr;   // at dawn/dusk: the PR seen in daylight
    queueEvent("clean_start", String("{\"trigger\":\"") + trigger + "\",\"pr\":" + fmt(app.diag.pr) +
                              ",\"loss_pct\":" + fmt(app.diag.lossPct, 1) + "}");
  }
  return ok;
}

// Stop a run part-way and drive home. Returns false if the robot is parked.
bool appAbortClean(const char *why) {
  if (!robotBusy()) return false;
  app.cleanAborted = true;
  robotAbort();
  queueEvent("clean_abort", String("{\"reason\":\"") + why + "\"}");
  return true;
}

// Only [0-9a-f-] survive: the id goes back into JSON unescaped.
static String safeId(const char *id) {
  String out;
  for (const char *p = id; *p && out.length() < 40; p++)
    if (isxdigit((unsigned char)*p) || *p == '-') out += *p;
  return out;
}

void appHandleCommand(const char *id, const char *kind) {
  const char *status = "failed";
  String result;
  if (!strcmp(kind, "clean")) {
    const char *reason = "";
    if (appRequestClean("console", &reason)) { status = "done"; result = "Robot started a clean."; }
    else result = String("Robot did not start: ") + reason;
  } else if (!strcmp(kind, "stop")) {
    if (appAbortClean("Stopped from the console")) { status = "done"; result = "Robot stopped and is going back to the dock."; }
    else result = "The robot is already parked.";
  } else {
    result = "Unknown command.";
  }
  result.replace("\"", "'");
  Serial.printf("[app] console command %s: %s (%s)\n", kind, status, result.c_str());
  queueEvent("command", String("{\"id\":\"") + safeId(id) + "\",\"kind\":\"" + (strcmp(kind, "clean") ? "stop" : "clean") +
                        "\",\"status\":\"" + status + "\",\"result\":\"" + result + "\"}");
}

// ---------------------------------------------------------------------------
bool appRunSweep(bool verbose) {
  if (robotBusy()) { if (verbose) Serial.println("sweep: robot is moving"); return false; }
  float tCell = cellTempFromBack(isnan(app.last.tPanel) ? 30.0f : app.last.tPanel, app.last.gClean);
  float pmaxExp = pvModel.expectedPmax(app.last.gClean, tCell);
  bool ok = runIvSweep(app.sweep, app.last.gClean, tCell, pmaxExp);
  app.lastSweepMs = millis();
  if (!ok) {
    if (verbose) Serial.printf("sweep failed: %s\n", app.sweep.error);
    return false;
  }
  app.haveSweep = true;
  const IvSummary &s = app.sweep.summary;
  if (verbose)
    Serial.printf("sweep: %u pts in %u ms | Voc %.2f V  Isc %.3f A  Pmax %.2f W (expected %.2f)  "
                  "Vmp %.2f  Imp %.3f  FF %.2f  Rs %.2f ohm  humps %d\n",
                  app.sweep.n, app.sweep.durationMs, s.voc, s.isc, s.pmax, pmaxExp,
                  s.vmp, s.imp, s.fillFactor, s.rsOhm, s.humps);
  uint32_t t = app.sweep.epoch;
  if (t) {
    String j; j.reserve(64 + app.sweep.nOut * 16);
    j += "{\"k\":\"s\",\"t\":"; j += t;
    j += ",\"g\":" + fmt(app.sweep.g, 0) + ",\"tc\":" + fmt(app.sweep.tCell, 1);
    j += ",\"voc\":" + fmt(s.voc) + ",\"isc\":" + fmt(s.isc, 4) + ",\"pmax\":" + fmt(s.pmax);
    j += ",\"vmp\":" + fmt(s.vmp) + ",\"imp\":" + fmt(s.imp, 4) + ",\"ff\":" + fmt(s.fillFactor);
    j += ",\"rs\":" + fmt(s.rsOhm) + ",\"humps\":" + String(s.humps);
    j += ",\"pexp\":" + fmt(pmaxExp) + ",\"ms\":" + String(app.sweep.durationMs);
    j += ",\"v\":[";
    for (int k = 0; k < app.sweep.nOut; k++) { if (k) j += ','; j += String(app.sweep.vOut[k], 2); }
    j += "],\"i\":[";
    for (int k = 0; k < app.sweep.nOut; k++) { if (k) j += ','; j += String(app.sweep.iOut[k], 4); }
    j += "]}";
    cloudQueue(j);
  }
  return true;
}

// ---------------------------------------------------------------------------
static void sense() {
  Reading r = sensors.read();
  app.last = r;
  uint32_t t = r.epoch;
  // A clock that says "night" while the cells see full sun is wrong: stop trusting it.
  if (rtcTakeTimeSet()) clockCheck.reset();
  float clockElev = t ? sunPosition(t, SITE_LAT, SITE_LON).elevationDeg : NAN;
  if (t && r.refOk && !settings.demoMode) clockCheck.update(clockElev, r.gClean);
  app.clockSuspect = t && clockCheck.suspect();
  if (app.clockSuspect != clockWasSuspect) {
    clockWasSuspect = app.clockSuspect;
    Serial.println(app.clockSuspect
        ? "[app] the clock says night but the cells see full sun: clock not trusted, no automatic cleaning (type 'clock')"
        : "[app] clock and daylight agree again");
    queueEvent("clock", String("{\"suspect\":") + (app.clockSuspect ? "true" : "false") + ",\"source\":\"" + rtcSourceName() + "\"}");
  }
  // Day, night and dusk from the clean cell, clock or not (acted on only without one).
  duskNow = r.refOk && !settings.demoMode && dusk.update(uptimeS(), r.gClean);

  if (t && !app.clockSuspect) {
    app.sunElev = clockElev;
    app.gClearSky = clearSkyPoa(t, SITE_LAT, SITE_LON, PANEL_TILT_DEG, PANEL_AZIMUTH_DEG);
    app.gSky = skyIrradianceNow();
  } else {
    // No clock (or one we don't believe): we can't know where the sun is. Judge on the cells alone.
    app.sunElev = r.gClean > 50 ? 45 : -10;
    app.gClearSky = 0;
    app.gSky = NAN;                    // the hourly sky data is looked up by the clock too
  }

  float tCell = cellTempFromBack(isnan(r.tPanel) ? 30.0f : r.tPanel, r.gClean);
  app.pExp = pvModel.expectedLoadPower(r.gClean, tCell, LOAD_OHMS);

  DiagInputs in;
  in.t = uptimeS();
  in.sunElevation = app.sunElev;
  in.gClean = r.gClean; in.gTwin = r.gTwin;
  in.gSky = app.gSky; in.gClearSky = app.gClearSky;
  in.pMeas = r.panelP; in.pExp = app.pExp;
  in.panelV = r.panelV; in.panelI = r.panelI;
  in.soilingRatio = r.soilingRatio; in.dustIndex = r.dustIndex;
  in.ivFresh = app.haveSweep && millis() - app.lastSweepMs < diagnosis.config().ivMaxAgeS * 1000UL;
  if (in.ivFresh) in.iv = app.sweep.summary;
  in.rsBaseline = settings.rsBaseline;
  if (settings.demoMode) {
    // Bench or lamp: no sun position, sky data or clear-sky curve, just the cells.
    in.sunElevation = r.gClean > 50 ? 45 : -10;
    in.gSky = NAN; in.gClearSky = 0;
  }
  if (!r.panelOk || !r.refOk) {
    app.diag = DiagResult(); app.diag.verdict = NX_V_UNCERTAIN;
    app.diag.reason = !r.panelOk ? "Panel sensor (INA226) not answering." : "Reference cell ADC (ADS1115) not answering.";
  } else if (robotBusy()) {
    // The carriage shades the panel while it cleans: don't judge.
    app.diag.reason = "Cleaning in progress.";
  } else {
    app.diag = diagnosis.update(in);
  }
}

static void decide() {
  NxVerdict v = app.diag.verdict;
  RobotStatus rs = robotStatus();

  if (!isnan(app.diag.pr) && !robotBusy()) app.lastJudgedPr = app.diag.pr;
  if (v == NX_V_DUST && app.diag.lossPct >= CLEAN_LOSS_PCT) app.cleanPlanned = true;
  if (v == NX_V_HEALTHY) app.cleanPlanned = false;

  // Recovery check after a clean: average PR over 5 judged readings in good light.
  if (app.verifying && v != NX_V_LOW_LIGHT && !isnan(app.diag.pr) && !robotBusy()) {
    app.verifySum += app.diag.pr; app.verifyCount++;
    if (app.verifyCount >= 5) {
      float post = app.verifySum / app.verifyCount;
      float pre = app.preCleanPr;
      bool recovered = post >= 0.97f || (!isnan(pre) && post - pre >= 0.6f * (1.0f - pre));
      queueEvent("recovery", String("{\"pre_pr\":") + fmt(pre) + ",\"post_pr\":" + fmt(post) +
                             ",\"recovered\":" + (recovered ? "true" : "false") + "}");
      Serial.printf("[app] recovery check: PR %.3f → %.3f, %s\n", pre, post,
                    recovered ? "dust confirmed" : "output did not come back: cause was not dust");
      app.verifying = false;
    }
  }

  // Action shown to the owner
  if (rs.state != NX_R_DOCKED && rs.state != NX_R_FAULT) app.action = NX_A_CLEANING;
  else if (app.cleanPlanned) app.action = NX_A_CLEAN_SCHEDULED;
  else if (v == NX_V_SHADE) app.action = NX_A_CHECK_SHADE;
  else if (v == NX_V_WIRING) app.action = NX_A_CALL_INSTALLER;
  else if (v == NX_V_REF_FAULT) app.action = NX_A_CLEAN_REF_CELL;
  else if (app.verifying) app.action = NX_A_VERIFYING;
  else app.action = NX_A_NONE;

  if (settings.demoMode) {
    // Demo: clean as soon as dust is confirmed, at most every DEMO_CLEAN_GAP_MS, clock or not.
    app.nextCleanEpoch = 0;
    if (app.cleanPlanned && rs.state == NX_R_DOCKED &&
        (app.lastRunEndMs == 0 || millis() - app.lastRunEndMs > DEMO_CLEAN_GAP_MS)) {
      const char *why;
      if (appRequestClean("auto_dust", &why)) Serial.println("[app] demo: dust confirmed, robot started");
    }
    return;
  }

  // Automatic clean at the next dawn/dusk window, by the clock if there is one we trust.
  uint32_t t = app.clockSuspect ? 0 : app.last.epoch;
  if (!t) {
    // No clock: clean at dusk as the cells see it (light fading after a full day).
    app.nextCleanEpoch = 0;
    if (duskNow) Serial.println("[app] dusk seen by the cells (no clock)");
    if (duskNow && app.cleanPlanned && rs.state == NX_R_DOCKED &&
        (app.lastRunEndMs == 0 || millis() - app.lastRunEndMs > CLEAN_MIN_GAP_H * 3600000UL)) {
      const char *why;
      if (appRequestClean("auto_dust", &why)) Serial.println("[app] dust confirmed, dusk seen by the cells: robot started");
    }
    return;
  }
  app.nextCleanEpoch = app.cleanPlanned ? findNextWindow(t) : 0;
  if (app.cleanPlanned && rs.state == NX_R_DOCKED && t && inCleanWindow(app.sunElev) &&
      (settings.lastCleanEpoch == 0 || t - settings.lastCleanEpoch > CLEAN_MIN_GAP_H * 3600UL)) {
    const char *why;
    if (appRequestClean("auto_dust", &why)) Serial.println("[app] dust confirmed, cleaning window open: robot started");
  }
}

static void record() {
  const Reading &r = app.last;
  if (!r.epoch) return;
  RobotStatus rs = robotStatus();
  String j; j.reserve(360);
  j += "{\"k\":\"r\",\"t\":"; j += r.epoch;
  j += ",\"v\":" + fmt(r.panelV) + ",\"i\":" + fmt(r.panelI, 4) + ",\"p\":" + fmt(r.panelP);
  j += ",\"pe\":" + fmt(app.pExp) + ",\"pr\":" + fmt(app.diag.pr) + ",\"lo\":" + fmt(app.diag.lossPct, 1);
  j += ",\"gc\":" + fmt(r.gClean, 0) + ",\"gt\":" + fmt(r.gTwin, 0) + ",\"gs\":" + fmt(app.gSky, 0);
  j += ",\"gcs\":" + fmt(app.gClearSky, 0) + ",\"el\":" + fmt(app.sunElev, 1);
  j += ",\"sr\":" + fmt(r.soilingRatio) + ",\"di\":" + fmt(r.dustIndex, 1);
  j += ",\"tp\":" + fmt(r.tPanel, 1) + ",\"ta\":" + fmt(r.tAir, 1);
  j += ",\"vd\":\""; j += nxVerdictName(app.diag.verdict);
  j += "\",\"cf\":" + String(app.diag.confidence);
  j += ",\"ac\":\""; j += nxActionName(app.action);
  j += "\",\"rb\":\""; j += nxRobotName(rs.state);
  j += "\",\"ly\":" + String(app.diag.layersOk) + "}";
  cloudQueue(j);
}

// Checked on every reading (every 2 s in demo mode), not only when one is uploaded.
static void noteVerdict() {
  if (!app.last.epoch) return;
  if (app.diag.verdict != lastEventVerdict) {
    queueEvent("verdict", String("{\"from\":\"") + nxVerdictName(lastEventVerdict) + "\",\"to\":\"" +
                          nxVerdictName(app.diag.verdict) + "\",\"confidence\":" + app.diag.confidence +
                          ",\"pr\":" + fmt(app.diag.pr) + ",\"reason\":\"" + app.diag.reason + "\"}");
    lastEventVerdict = app.diag.verdict;
  }
}

static void handleRobotTransitions() {
  RobotStatus rs = robotStatus();
  // Mid-run dust check: mist only if dust is still there after the dry pass.
  if (rs.state == NX_R_CHECKING && lastRobotState != NX_R_CHECKING) {
    float raw = sensors.readDustRaw();
    float idx = (!isnan(raw) && settings.dustBaseline > 0.005f) ? (raw / settings.dustBaseline - 1.0f) * 100.0f : NAN;
    bool mist = !isnan(idx) && idx > MIST_DUST_INDEX;
    Serial.printf("[app] after dry pass dust index %.1f%% → %s\n", idx, mist ? "mist pass" : "done");
    robotContinueAfterCheck(mist);
  }
  if (rs.state == NX_R_FAULT && lastRobotState != NX_R_FAULT)
    queueEvent("robot_fault", String("{\"reason\":\"") + rs.fault + "\"}");
  lastRobotState = rs.state;

  if (robotTakeRunFinished()) {
    app.lastRunEndMs = millis();
    if (app.cleanAborted) {
      // Stopped part-way: the glass is not clean, so keep the old baselines.
      app.cleanAborted = false;
      app.cleanPlanned = false;
      queueEvent("clean_done", String("{\"trigger\":\"") + app.cleanTrigger + "\",\"aborted\":true,\"misted\":" +
                               (rs.misted ? "true" : "false") + ",\"duration_s\":" + (rs.lastRunMs / 1000) + "}");
      return;
    }
    uint32_t t = nowEpoch();
    settings.lastCleanEpoch = t;
    // Re-baseline the reference layers: the panel, twin cell and dust coupon are clean now.
    float raw = sensors.readDustRaw();
    if (!isnan(raw) && raw > 0.005f) settings.dustBaseline = raw;
    app.pendingRatioBaseline = true;      // needs sunlight; done on the next bright reading
    settingsSave();
    app.cleanPlanned = false;
    app.verifying = true; app.verifyCount = 0; app.verifySum = 0;
    diagnosis.reset();
    queueEvent("clean_done", String("{\"trigger\":\"") + app.cleanTrigger + "\",\"misted\":" +
                             (rs.misted ? "true" : "false") + ",\"duration_s\":" + (rs.lastRunMs / 1000) + "}");
  }
  float gBase = settings.demoMode ? DEMO_G_JUDGE_MIN : 300.0f;
  if (app.pendingRatioBaseline && app.last.refOk && app.last.gClean > gBase && !robotBusy()) {
    settings.ratioBaseline = app.last.gTwin / app.last.gClean;
    settingsSave();
    app.pendingRatioBaseline = false;
    Serial.printf("[app] twin/clean baseline set to %.4f\n", settings.ratioBaseline);
  }
}

static void sendLinkStatus() {
  const Reading &r = app.last;
  RobotStatus rs = robotStatus();
  NxStatusPacket p = {};
  p.epoch = nowEpoch();
  p.panelV = r.panelV; p.panelI = r.panelI; p.panelP = r.panelP;
  p.expectedP = app.pExp; p.pr = app.diag.pr;
  p.gClean = r.gClean; p.gTwin = r.gTwin;
  p.soilingRatio = r.soilingRatio; p.dustIndex = r.dustIndex;
  p.tPanel = r.tPanel; p.tAir = r.tAir;
  p.lossPct = app.diag.lossPct;
  p.verdict = app.diag.verdict; p.confidence = app.diag.confidence;
  p.action = app.action;
  p.robotState = rs.state; p.robotProgress = rs.progress;
  p.flags = (cloudWifiUp() ? NX_F_WIFI : 0) | (cloudLastUploadOk() ? NX_F_CLOUD_OK : 0) |
            (cloudTimeOk() ? NX_F_TIME_OK : 0) | (skyOk() ? NX_F_SKY_OK : 0) |
            (tracerBusy() ? NX_F_SWEEPING : 0);
  p.layersOk = app.diag.layersOk;
  p.lastSweepEpoch = app.haveSweep ? app.sweep.epoch : 0;
  p.lastPmax = app.haveSweep ? app.sweep.summary.pmax : NAN;
  p.nextCleanEpoch = app.nextCleanEpoch;
  p.claimed = cloudClaimed();
  linkSendStatus(p);
}

static void handleLinkCommands() {
  uint8_t cmd, mac[6]; uint32_t seq;
  if (!linkTakeCommand(cmd, seq, mac)) return;
  const char *why = "ok";
  bool ok = true;
  switch (cmd) {
    case NX_CMD_PING: break;
    case NX_CMD_CLEAN_NOW: ok = appRequestClean("manual_box", &why); break;
    case NX_CMD_ABORT: appAbortClean("Stopped at the control box"); why = "stopping, returning to dock"; break;
    case NX_CMD_SWEEP_NOW:
      ok = !robotBusy();
      why = ok ? "sweep queued" : "robot is moving";
      if (ok) app.lastSweepMs = millis() - SWEEP_INTERVAL_MS;   // run on the next loop
      break;
    case NX_CMD_GET_CLAIM: {
      String code, url, msg; uint16_t exp = 0;
      bool got = cloudRequestClaimCode(code, url, exp, msg);
      Serial.printf("[link] claim code for the box: %s\n", got ? code.c_str() : msg.c_str());
      linkSendClaim(got, code.c_str(), exp, url.c_str(), msg.c_str());
      return;
    }
    case NX_CMD_UNPAIR:
      linkSendAck(mac, seq, true, "Unpaired");
      linkForget();
      queueInventory();
      return;
    default: ok = false; why = "unknown command";
  }
  if (cmd != NX_CMD_PING) {
    Serial.printf("[link] command %u from box: %s\n", cmd, why);
    linkSendAck(mac, seq, ok, why);
  }
}

void appLoop() {
  uint32_t now = millis();
  linkPoll();
  handleLinkCommands();
  String pe;
  if (linkTakePairEvent(pe)) { queueEvent("box_paired", pe); queueInventory(); }
  handleRobotTransitions();
  // After a power cut the time comes from the internet a few seconds after
  // start-up: send the boot and inventory events then, not into the void.
  if (bootEventsPending && nowEpoch()) { bootEventsPending = false; queueEvent("boot", "{}"); queueInventory(); }

  if (settings.demoMode && !robotBusy() && now - demoSinceMs >= DEMO_MAX_MS) {
    appSetDemo(false);
    Serial.println("[app] demo mode switched itself off after 6 h: back to real-site rules");
  }

  uint32_t readEvery = settings.demoMode ? DEMO_READ_INTERVAL_MS : READ_INTERVAL_MS;
  if (lastRead == 0 || now - lastRead >= readEvery) {
    lastRead = now;
    sense();
    decide();
    noteVerdict();
    // Uploads stay at one reading per READ_INTERVAL_MS in both modes.
    if (lastRecord == 0 || now - lastRecord >= READ_INTERVAL_MS - 500) { lastRecord = now; record(); }
  }
  if (now - lastLink >= LINK_INTERVAL_MS) { lastLink = now; sendLinkStatus(); }

  // I–V sweep every 15 minutes in daylight, never while cleaning.
  if (!robotBusy() && app.last.gClean >= SWEEP_MIN_G &&
      (app.lastSweepMs == 0 || now - app.lastSweepMs >= SWEEP_INTERVAL_MS)) {
    appRunSweep(false);
  }
  cloudTick();
}

void appPrintStatus(Stream &s) {
  const Reading &r = app.last;
  RobotStatus rs = robotStatus();
  if (settings.demoMode) {
    uint32_t on = millis() - demoSinceMs;
    unsigned long left = on >= DEMO_MAX_MS ? 0 : (DEMO_MAX_MS - on) / 60000UL;
    s.printf("mode     DEMO (fast, cells only, off in %lu h %02lu min), cleaning order %s\n", left / 60, left % 60,
             settings.sprayFirst ? "spray first" : "dry first, spray if needed");
  } else {
    s.printf("mode     normal, cleaning order %s\n", settings.sprayFirst ? "spray first" : "dry first, spray if needed");
  }
  s.printf("time     %s (from %s)%s\n", rtcLocalStamp().c_str(), rtcSourceName(),
           app.clockSuspect ? "  NOT TRUSTED: says night, cells see sun" : !r.epoch ? "  no clock: cleans at dusk seen by the cells" : "");
  uint32_t up = uptimeS();
  if (dusk.phase() == LightPhase::Day)
    s.printf("light    day, morning %lu h %02lu min ago%s\n", (unsigned long)(dusk.sinceMorning(up) / 3600),
             (unsigned long)(dusk.sinceMorning(up) / 60 % 60), r.epoch && !app.clockSuspect ? "" : " (cleans at dusk seen by the cells)");
  else if (dusk.phase() == LightPhase::Evening)
    s.printf("light    evening, dusk %lu min ago\n", (unsigned long)(dusk.sinceDusk(up) / 60));
  else
    s.printf("light    %s\n", dusk.phaseName());
  s.printf("sun      %.1f deg%s  clear-sky %.0f W/m2  sky %s W/m2\n", app.sunElev, r.epoch && !app.clockSuspect ? "" : " (guessed from the cells)",
           app.gClearSky, isnan(app.gSky) ? "--" : String(app.gSky, 0).c_str());
  s.printf("panel    %.2f V  %.3f A  %.2f W   expected %.2f W   PR %.3f\n", r.panelV, r.panelI, r.panelP, app.pExp, app.diag.pr);
  s.printf("cells    clean %.3f V = %.0f W/m2   twin %.3f V = %.0f W/m2   soiling ratio %.3f\n",
           r.vClean, r.gClean, r.vTwin, r.gTwin, r.soilingRatio);
  s.printf("dust     raw %.4f V  index %.1f%%\n", r.dustRaw, r.dustIndex);
  s.printf("temps    panel %.1f C  air %.1f C\n", r.tPanel, r.tAir);
  s.printf("verdict  %s (%u%%) loss %.1f%%  action %s\n", nxVerdictName(app.diag.verdict), app.diag.confidence,
           app.diag.lossPct, nxActionName(app.action));
  s.printf("         %s\n", app.diag.reason);
  s.printf("robot    %s %u%%  park=%d far=%d %s\n", nxRobotName(rs.state), rs.progress, rs.atPark, rs.atFar, rs.fault);
  s.printf("cloud    wifi=%d time=%d upload_ok=%d sky=%d queued_on_disk=%lu B\n", cloudWifiUp(), cloudTimeOk(),
           cloudLastUploadOk(), skyOk(), (unsigned long)cloudQueuedOnDisk());
  if (app.haveSweep)
    s.printf("last I-V Pmax %.2f W  FF %.2f  Rs %.2f  humps %d  (%lu s ago)\n", app.sweep.summary.pmax,
             app.sweep.summary.fillFactor, app.sweep.summary.rsOhm, app.sweep.summary.humps,
             (unsigned long)((millis() - app.lastSweepMs) / 1000));
}
