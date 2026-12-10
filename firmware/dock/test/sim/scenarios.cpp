// scenarios.cpp — what the simulated dock is put through. Each scenario starts
// from a dock that was just built and wired correctly, brings it up the way
// UPLOADING.md and the firmware README say, then lives through days of sun,
// cloud, dust and faults. Day 0 is 14 Dec 2026, Mumbai.
#include "sim.h"
#include "sim_internal.h"
#include "harness.h"
#include "app.h"
#include "robot.h"
#include "settings.h"
#include "rtc.h"
#include "cloud.h"

using namespace sim;
namespace sim { extern const char *SIM_KEY; extern const char *SIM_API; }

static void site() {
  struct tm d = {};
  d.tm_year = 126; d.tm_mon = 11; d.tm_mday = 14;
  cfg.day0Utc = timegm(&d) - 19800;          // 00:00 IST
}

static NxVerdict verdict() { return app.diag.verdict; }
static NxRobotState robot() { return robotStatus().state; }
static std::string fmtS(const char *f, double v) { char b[256]; snprintf(b, sizeof b, f, v); return b; }
static int verdictEvents(const char *to, double since = 0) { return countEvents("verdict", (std::string("\"to\":\"") + to + "\"").c_str(), since); }
static void showEvents(const char *type, const char *contains, int max = 4) {
  for (auto &e : srv.ev)
    if (e.type == type && (!contains || e.data.find(contains) != std::string::npos) && max-- > 0)
      note("  event at %.2f h local, day %d: %s", fmod(e.t - cfg.day0Utc, 86400) / 3600, (int)((e.t - cfg.day0Utc) / 86400), e.data.c_str());
}
static int autoRuns(double since = 0) { int n = 0; for (auto &r : runs) if (!r.manual && r.start >= since) n++; return n; }

// ---------------------------------------------------------------------------
// Bring-up on the bench-tested, correctly wired dock, at its site, in the sun.
// The person at the dock has a multimeter in the panel lead and a pyranometer.
static void bringUp(bool verbose = true) {
  auto say = [&](bool ok, const char *what) { if (verbose || !ok) expect(ok, "%s", what); };
  size_t m = logMark();
  runFor(5);
  say(logHas("INA226 ok, ADS1115 ok, DS18B20 x2", 0), "sensors found at boot: INA226, ADS1115, two DS18B20");
  type("scan"); runFor(1);
  say(logHas("found 0x40", m) && logHas("found 0x48", m) && (logHas("found 0x68", m) == cfg.ds3231), "I2C scan shows 0x40 and 0x48 (and 0x68 only with a clock module)");

  // Provisioning, as provision.py types it over USB
  type(std::string("pair url ") + SIM_API);
  type(std::string("pair key ") + SIM_KEY);
  runFor(1);
  say(logHas("key saved: uploads are now signed", m), "device key and API address stored");

  // Relay: listen for the click
  type("relay on"); runFor(0.2);
  if (!relayOnCapacitor()) {
    note("no click from K1: this relay board switches on HIGH, so 'relaylow 0'");
    type("relay off"); type("relaylow 0"); runFor(0.2);
    type("relay on"); runFor(0.2);
  }
  say(relayOnCapacitor(), "relay K1 clicks over to the capacitor");
  type("relay off"); runFor(0.2);
  say(!relayOnCapacitor(), "relay K1 back to the load");

  // Carriage, brush and pump, one at a time
  type("out 2000"); runFor(2.5);
  say(W.x > 0.3 && W.x < 0.5, fmtS("'out 2000' moved the carriage away from the dock (%.2f m)", W.x).c_str());
  type("back 4000"); runFor(4.5);
  say(W.x <= 0.0005 && W.x > -0.012, fmtS("'back 4000' brought it home and the park switch stopped it (%.1f mm past the switch)", -W.x * 1000).c_str());
  type("roller 1000"); runFor(0.3);
  say(rollerRunning(), "'roller' runs the brush");
  runFor(1);
  say(!rollerRunning(), "brush stops after its time");
  type("pump 500"); runFor(0.2);
  say(pinLevel(16), "'pump' runs the pump");
  runFor(0.6);
  say(!pinLevel(16), "pump stops after its time");

  // Which DS18B20 is on the panel? At midday the panel back is far warmer than the air.
  type("read"); runFor(1);
  if (app.last.tPanel < app.last.tAir) {
    note("probe 0 reads cooler than probe 1 in the sun: 'probe swap'");
    type("probe swap"); type("read"); runFor(1);
  }
  say(app.last.tPanel > app.last.tAir + 5, fmtS("panel probe reads the hot panel back (%.1f C above the air)", app.last.tPanel - app.last.tAir).c_str());

  // Calibration, in the order the README gives
  double amps = trueLoadCurrent();
  type("cal current " + fmtS("%.3f", amps)); runFor(1);
  double g = poaNow();
  type("cal cells " + fmtS("%.0f", g)); runFor(1);
  type("cal panel"); runFor(4);
  type("cal clean"); runFor(1);
  say(logHas("calibrated: pr_cal", m), "'cal clean' calibrated PR, twin cell and dust baseline");
  type("read"); runFor(1);
  say(fabs(app.last.panelI / trueLoadCurrent() - 1) < 0.01, fmtS("current reads within 1%% of the multimeter (%.4f)", app.last.panelI / trueLoadCurrent()).c_str());
  say(fabs(app.last.gClean / poaNow() - 1) < 0.02, fmtS("clean cell reads within 2%% of the pyranometer (%.3f)", app.last.gClean / poaNow()).c_str());
  say(settings.dustBaseline > 0.03, fmtS("dust baseline set (%.4f V)", settings.dustBaseline).c_str());
}

static void installedDock(double hour = 11, bool quiet = true) {
  site();
  startAt(0, hour);
  boot(POWER_ON, [&] { bringUp(!quiet); runFor(1800); });
}

// ===========================================================================
SCENARIO(bring_up, "first power-on, Wi-Fi setup, provisioning, bench checks, calibration, first uploads") {
  site();
  startAt(0, 11);
  boot(POWER_ON, [] {
    expect(rtcSource() == CLOCK_NONE && logHas("no DS3231 at 0x68"), "first boot: no clock yet, says so");
    expect(logHas("[cloud] Wi-Fi HomeNet"), "joined the home network through the setup hotspot");
    bringUp();
    runFor(120);
    expect(rtcSource() == CLOCK_NTP, "clock set from internet time");
    type("sweep"); runFor(4);
    const IvSummary &s = app.sweep.summary;
    double voc = truePanelVoc(), isc = truePanelIsc();
    expect(s.valid && fabs(s.voc / voc - 1) < 0.03, "I-V sweep Voc %.2f V, true %.2f V", s.voc, voc);
    expect(fabs(s.isc / isc - 1) < 0.03, "I-V sweep Isc %.3f A, true %.3f A", s.isc, isc);
    expect(s.humps == 1, "one hump on a clean, unshaded panel (%d)", s.humps);
    expect(s.fillFactor > 0.6 && s.fillFactor < 0.85, "fill factor plausible (%.2f)", s.fillFactor);
    runFor(1800);
    expect(verdict() == NX_V_HEALTHY, "verdict healthy on the clean panel (%s, PR %.3f)", nxVerdictName(verdict()), app.diag.pr);
    expect(fabs(app.diag.pr - 1) < 0.03, "PR %.3f half an hour after calibration", app.diag.pr);
  });
  expect(srv.uploads > 10 && srv.rejected == 0, "uploads accepted by the API, signatures good (%d uploads, %d rejected)", srv.uploads, srv.rejected);
  expect(srv.readings >= 150 && srv.sweeps >= 2, "readings and I-V sweeps arrived (%d readings, %d sweeps)", srv.readings, srv.sweeps);
  expect(srv.badItems == 0 && srv.staleItems == 0, "every uploaded item well formed and timestamped (%d bad, %d bad time)", srv.badItems, srv.staleItems);
  expect(countEvents("boot") >= 1 && countEvents("inventory") >= 1, "boot and inventory events reached the cloud");
  expect(runs.empty(), "no cleaning run during bring-up");
  expect(W.maxOvertravelMm < 10 && W.endStopHits == 0, "carriage stopped by its switches, %.1f mm overtravel, never hit an end stop", W.maxOvertravelMm);
}

SCENARIO(bring_up_variants, "relay board that switches on HIGH, temperature probes found in the other order") {
  site();
  cfg.relayModuleActiveLow = false;
  cfg.airProbeFirst = true;
  startAt(0, 12);
  boot(POWER_ON, [] {
    bringUp();
    runFor(1800);
    expect(verdict() == NX_V_HEALTHY, "healthy after bring-up (%s)", nxVerdictName(verdict()));
  });
  boot(SOFT_RESTART, [] {
    runFor(10);
    type("relay on"); runFor(0.2);
    expect(relayOnCapacitor(), "relay polarity kept in flash through a restart");
    type("relay off"); runFor(0.2);
    expect(!relayOnCapacitor(), "relay rests on the load after a restart");
  });
}

SCENARIO(healthy_week, "four days on a clean panel, clear and cloudy: no false alarms, no cleaning") {
  installedDock();
  cfg.sky[1] = SKY_PASSING; cfg.sky[3] = SKY_PASSING;
  double t0 = realNow();
  boot(SOFT_RESTART, [] { runUntilLocal(4, 18.5); });
  expect(autoRuns() == 0, "no cleaning on a clean panel (%d runs)", (int)runs.size());
  for (const char *v : {"dust", "wiring", "shade", "ref_fault"}) {
    expect(verdictEvents(v, t0) == 0, "never called %s (%d times)", v, verdictEvents(v, t0));
    if (verdictEvents(v, t0)) showEvents("verdict", (std::string("\"to\":\"") + v + "\"").c_str());
  }
  expect(srv.sweeps > 4 * 25, "I-V sweeps every 15 min in daylight (%d in 4 days)", srv.sweeps);
  expect(srv.readings > 4 * 8000, "a reading every 10 s reached the cloud (%d)", srv.readings);
  expect(notes["maxLoopGapS"] < 10, "main loop never blocked long (longest %.1f s)", notes["maxLoopGapS"]);
}

static void dustDay(int day, double loss, double sticky) {
  cfg.stickyFrac = sticky;
  cfg.dust[cfg.nDust++] = {day, 8, 11, loss};
}

SCENARIO(dust_clean_online, "dust storm: dust confirmed, clean at the dusk window, mist pass for sticky dust, output back") {
  installedDock();
  dustDay(1, 0.08, 0.5);
  double t0 = realNow();
  boot(SOFT_RESTART, [] {
    runUntilLocal(1, 13);
    expect(verdict() == NX_V_DUST, "dust confirmed by midday (%s: %s)", nxVerdictName(verdict()), app.diag.reason);
    expect(app.cleanPlanned && app.nextCleanEpoch > 0, "clean planned for the next window");
    runUntilLocal(2, 13);
  });
  expect(autoRuns(t0) == 1, "exactly one automatic run (%d)", autoRuns(t0));
  if (!runs.empty()) {
    const RunRec &r = runs.back();
    double h = fmod(r.start - cfg.day0Utc, 86400) / 3600;
    expect(r.sunElev <= 12.5 && r.sunElev >= -4.5, "it ran in the dawn/dusk window (sun %.1f deg, %.2f h)", r.sunElev, h);
    expect(r.passes == 4 && r.wet, "dry pass, dust still there, then a mist pass (%d passes, wet %d)", r.passes, r.wet);
    expect(r.lossAfter < 2, "panel clean after the run (%.1f%% → %.1f%%)", r.lossBefore, r.lossAfter);
  }
  expect(countEvents("clean_start", "auto_dust") == 1, "clean_start event, trigger auto_dust");
  expect(countEvents("recovery", "\"recovered\":true") == 1, "next day: recovery check says the output came back");
  expect(srv.lastVerdict == "healthy", "healthy again (%s)", srv.lastVerdict.c_str());
  expect(W.pumpMaxOnS < 30.5 && W.pumpStillS < 1.5, "pump at most %.1f s at a time, %.1f s while the carriage stood still", W.pumpMaxOnS, W.pumpStillS);
}

SCENARIO(spray_first, "cleaning order 'spray first': wet out and back, then dry out and back") {
  installedDock();
  dustDay(1, 0.07, 0.3);
  boot(SOFT_RESTART, [] {
    type("order spray");
    runUntilLocal(2, 12);
  });
  expect(runs.size() == 1, "one run (%zu)", runs.size());
  if (!runs.empty()) {
    expect(runs[0].passes == 4 && runs[0].wet, "four passes, wet first (%d)", runs[0].passes);
    expect(runs[0].lossAfter < 1.5, "panel clean (%.1f%%)", runs[0].lossAfter);
  }
}

SCENARIO(light_dust_dry_only, "loose dust only: the dry pass is enough, no water used") {
  installedDock();
  dustDay(1, 0.07, 0.0);
  boot(SOFT_RESTART, [] { runUntilLocal(2, 12); });
  expect(runs.size() == 1, "one run (%zu)", runs.size());
  if (!runs.empty()) expect(runs[0].passes == 2 && !runs[0].wet && W.waterL < 0.01, "two dry passes, no mist (%d passes, %.2f L water)", runs[0].passes, W.waterL);
  expect(runs.empty() || runs[0].lossAfter < 2, "panel clean after the dry pass");
}

SCENARIO(shade, "a pole shadow on part of the panel every afternoon: SHADE, never cleaned") {
  installedDock();
  cfg.shadeFromH = 13.0; cfg.shadeToH = 14.5; cfg.shadeT = 0.3;
  double t0 = realNow();
  boot(SOFT_RESTART, [] {
    runUntilLocal(1, 14.25);
    expect(verdict() == NX_V_SHADE, "SHADE during the shadow (%s: %s)", nxVerdictName(verdict()), app.diag.reason);
    expect(app.sweep.summary.humps >= 2, "I-V sweep shows the bypass-diode step (%d humps)", app.sweep.summary.humps);
    runUntilLocal(2, 16);
  });
  expect(autoRuns(t0) == 0, "no cleaning for a shadow");
  expect(verdictEvents("dust", t0) == 0, "never called dust");
  expect(verdictEvents("shade", t0) >= 2, "shade reported both days (%d)", verdictEvents("shade", t0));
}

SCENARIO(wiring_resistance, "corroded connector (+3 ohm) at 11:00: WIRING, call the installer, no cleaning") {
  installedDock();
  cfg.extraSeriesOhm = 3.0; cfg.faultFromDayH = 24 + 11;
  double t0 = realNow();
  boot(SOFT_RESTART, [] {
    runUntilLocal(1, 11);
    bool ok = runUntil([] { return verdict() == NX_V_WIRING; }, 3600);
    expect(ok, "WIRING within the hour (%s: %s)", nxVerdictName(verdict()), app.diag.reason);
    expect(app.action == NX_A_CALL_INSTALLER, "action: call the installer");
    runUntilLocal(2, 12);
  });
  expect(autoRuns(t0) == 0, "no cleaning for a wiring fault");
  expect(verdictEvents("dust", t0) == 0, "never called dust");
}

SCENARIO(open_circuit, "panel connector pulled out at 11:00: WIRING within 2 minutes") {
  installedDock();
  cfg.openFrom = true; cfg.openFromDayH = 24 + 11;
  boot(SOFT_RESTART, [] {
    runUntilLocal(1, 11);
    bool ok = runUntil([] { return verdict() == NX_V_WIRING; }, 120);
    expect(ok, "WIRING within 2 minutes (%s: %s)", nxVerdictName(verdict()), app.diag.reason);
    runUntilLocal(1, 18);
  });
  expect(runs.empty(), "no cleaning");
}

SCENARIO(cloudy_days, "overcast day and a day of passing clouds with some dust: no dust call on clouds") {
  installedDock();
  cfg.sky[1] = SKY_OVERCAST; cfg.sky[2] = SKY_PASSING;
  addDust(0.02, 0, N_SURF, 0.4);
  double t0 = realNow();
  boot(SOFT_RESTART, [] { runUntilLocal(2, 18.5); });
  expect(autoRuns(t0) == 0, "no cleaning (2%% dust is under the 5%% rule)");
  expect(verdictEvents("dust", t0) == 0 && verdictEvents("wiring", t0) == 0, "no dust or wiring call from clouds");
}

SCENARIO(dirty_reference_cell, "bird dropping on the clean reference cell: REF_FAULT, clean the cell, never the panel") {
  installedDock();
  double t0 = realNow();
  boot(SOFT_RESTART, [] {
    runUntilLocal(1, 9);
    cfg.cleanCellDirt = 0.35;
    runUntilLocal(1, 13);
    expect(verdict() == NX_V_REF_FAULT, "REF_FAULT (%s: %s)", nxVerdictName(verdict()), app.diag.reason);
    expect(app.action == NX_A_CLEAN_REF_CELL, "action: clean the reference cell");
    runUntilLocal(2, 12);
  });
  expect(autoRuns(t0) == 0, "no cleaning run for a dirty reference");
}

SCENARIO(stuck_carriage, "carriage jams half-way: fault in 45 s, motors off; freed and cleared, it homes") {
  installedDock();
  cfg.stuckAtM = 0.7;
  boot(SOFT_RESTART, [] {
    type("clean");
    runFor(3);
    expect(robot() == NX_R_DRY_OUT, "run started (%s)", nxRobotName(robot()));
    bool f = runUntil([] { return robot() == NX_R_FAULT; }, 60, 0.5);
    expect(f, "fault after the travel timeout: %s", robotStatus().fault);
    runFor(1);
    expect(!ledcDutyOf(0) && !ledcDutyOf(1) && !ledcDutyOf(2) && !pinLevel(16), "carriage, brush and pump all off in the fault");
    runFor(60);
    expect(robot() == NX_R_FAULT && W.x > 0.6, "stays put until someone checks it");
    size_t m = logMark();
    type("clean"); runFor(1);
    expect(logHas("robot fault", m), "'clean' refused while faulted");
    cfg.stuckAtM = -1;
    type("clear");
    bool home = runUntil([] { return robot() == NX_R_DOCKED; }, 30, 0.5);
    expect(home && W.x <= 0.0005, "after 'clear' it drives home and docks (%.3f m)", W.x);
  });
  expect(countEvents("robot_fault") == 1, "robot_fault event reached the cloud (%d)", countEvents("robot_fault"));
}

SCENARIO(web_commands, "Clean now and Stop from the web console") {
  installedDock();
  boot(SOFT_RESTART, [] {
    runFor(60);
    std::string id = serverQueueCommand("clean");
    bool started = runUntil([] { return robot() != NX_R_DOCKED; }, 45, 0.5);
    expect(started, "Clean now started the robot within 45 s");
    runFor(3);
    serverQueueCommand("stop");
    bool aborting = runUntil([] { return robot() == NX_R_ABORTING || robot() == NX_R_DOCKED; }, 15, 0.2);
    expect(aborting, "Stop reached the dock within 15 s while it was cleaning (%s)", nxRobotName(robot()));
    bool docked = runUntil([] { return robot() == NX_R_DOCKED; }, 30, 0.5);
    expect(docked && W.x <= 0.0005, "back at the dock");
    runFor(60);
    serverQueueCommand("stop");
    runFor(60);
  });
  expect(countEvents("command", "\"kind\":\"clean\",\"status\":\"done\"") == 1, "clean command reported done");
  expect(countEvents("command", "\"kind\":\"stop\",\"status\":\"done\"") == 1, "stop command reported done");
  expect(countEvents("command", "already parked") == 1, "a second stop says it is already parked");
  expect(countEvents("clean_done", "\"aborted\":true") == 1, "the stopped run is reported as aborted");
}

SCENARIO(offline_no_clock, "no internet, no clock module, power cut: dust cleaned at dusk seen by the cells") {
  installedDock();
  offFor(0);
  // Evening of day 0: the router dies and the power is cut for a minute
  boot(SOFT_RESTART, [] { runUntilLocal(0, 21); cfg.wifiAp = false; });
  offFor(60);
  dustDay(2, 0.08, 0.4);
  double t0 = realNow();
  boot(POWER_ON, [] {
    expect(rtcSource() == CLOCK_NONE, "no clock after the power cut");
    runUntilLocal(2, 14);
    expect(verdict() == NX_V_DUST, "dust called on the two dust layers alone (%s: %s)", nxVerdictName(verdict()), app.diag.reason);
    runUntilLocal(3, 12);
  });
  expect(autoRuns(t0) == 1, "one automatic run (%d)", autoRuns(t0));
  if (!runs.empty()) {
    const RunRec &r = runs.back();
    double h = fmod(r.start - cfg.day0Utc + 0, 86400) / 3600;
    expect(r.sunElev < 12 && r.sunElev > -3, "at dusk (sun %.1f deg, %.2f h local)", r.sunElev, h);
    expect(r.lossAfter < 2, "panel clean (%.1f%%)", r.lossAfter);
  }
}

SCENARIO(offline_rtc, "no internet, DS3231 fitted, power cut: time from the clock module, clean in the window") {
  site();
  cfg.ds3231 = true;
  startAt(0, 11);
  boot(POWER_ON, [] { bringUp(false); runFor(600); expect(logHas("copied to the DS3231"), "internet time copied to the DS3231"); runUntilLocal(0, 21); cfg.wifiAp = false; });
  offFor(3600);
  dustDay(1, 0.08, 0.4);
  double t0 = realNow();
  boot(POWER_ON, [] {
    expect(rtcSource() == CLOCK_RTC, "time from the DS3231 after the power cut (%s)", rtcSourceName());
    runUntilLocal(1, 13);
    note("verdict at 13:00 %s: %s", nxVerdictName(verdict()), app.diag.reason);
    runUntilLocal(2, 12);
  });
  expect(autoRuns(t0) == 1, "one automatic run (%d)", autoRuns(t0));
  if (!runs.empty()) expect(runs.back().sunElev <= 12.5 && runs.back().sunElev >= -4.5, "in the dawn/dusk window (sun %.1f deg)", runs.back().sunElev);
}

SCENARIO(wrong_clock, "clock set by hand 12 hours wrong, no internet: clock distrusted, no cleaning at night") {
  installedDock();
  boot(SOFT_RESTART, [] { runUntilLocal(0, 20); cfg.wifiAp = false; });
  offFor(60);
  dustDay(1, 0.08, 0.4);
  double t0 = realNow();
  boot(POWER_ON, [] {
    runUntilLocal(0, 21);
    type("clock set 2026-12-15 09:00");          // meant 21:00
    runUntilLocal(1, 13);
    expect(app.clockSuspect, "the clock says night in full sun: not trusted");
    runUntilLocal(3, 9);
  });
  for (auto &r : runs) if (r.start >= t0) expect(r.sunElev > -6, "run at sun %.1f deg", r.sunElev);
  expect(autoRuns(t0) <= 1, "at most one run (%d)", autoRuns(t0));
}

SCENARIO(restarts_and_power_cuts, "reboot keeps the clock, a brownout and a power cut don't; settings survive") {
  installedDock();
  boot(SOFT_RESTART, [&] {
    runFor(60);
    cfg.wifiAp = false;
    expectRestart = true;
    type("reboot");
    runFor(5);
  });
  boot(SOFT_RESTART, [] {
    expect(rtcKept() && rtcLocalStamp() != "not set", "after 'reboot' the clock was kept: %s", rtcLocalStamp().c_str());
    expect(settings.prCal != 1.0f && settings.ratioBaseline > 0 && settings.dustBaseline > 0 && settings.rsBaseline > 0,
           "calibration kept in flash (pr_cal %.4f)", settings.prCal);
    runFor(600);
    expect(app.last.epoch != 0, "readings carry the time with no internet");
  });
  boot(BROWNOUT, [] {
    expect(rtcSource() == CLOCK_NONE && rtcLocalStamp() == "not set", "after a brownout the clock is not trusted (%s)", rtcLocalStamp().c_str());
    cfg.wifiAp = true;
    runFor(300);
    expect(rtcSource() == CLOCK_NTP, "internet time again once Wi-Fi is back");
  });
  offFor(600);
  boot(POWER_ON, [] {
    runFor(120);
    expect(rtcSource() == CLOCK_NTP, "after a power cut, internet time");
  });
  expect(srv.rejected == 0, "every upload signed correctly across restarts");
}

SCENARIO(offline_queue, "Wi-Fi down for 3 hours: readings kept in flash and sent when it is back") {
  installedDock();
  int before = 0;
  boot(SOFT_RESTART, [&] {
    runUntilLocal(1, 9);
    before = srv.readings;
    cfg.wifiAp = false;
    runUntilLocal(1, 12);
    expect(cloudQueuedOnDisk() > 50000, "readings queued on flash while offline (%lu B)", (unsigned long)cloudQueuedOnDisk());
    cfg.wifiAp = true;
    runUntilLocal(1, 15);
    expect(cloudQueuedOnDisk() == 0, "queue empty again (%lu B)", (unsigned long)cloudQueuedOnDisk());
  });
  int got = srv.readings - before;
  expect(got >= 6 * 360 * 0.98, "readings from the 6 hours all arrived (%d of ~%d)", got, 6 * 360);
  expect(srv.staleItems == 0, "old items keep their real timestamps");
}

SCENARIO(demo_mode, "demo mode on the bench: quick dust call and clean, then it switches itself off after 6 h") {
  installedDock(10);
  boot(SOFT_RESTART, [] {
    type("demo on");
    runFor(30);
    addDust(0.08, 0, N_SURF, 0.3);
    bool started = runUntil([] { return robot() != NX_R_DOCKED; }, 60, 0.5);
    expect(started, "dust seen and cleaning started within a minute (%s)", nxVerdictName(verdict()));
    runUntil([] { return robot() == NX_R_DOCKED; }, 120, 1);
    runFor(6.2 * 3600);
    expect(!settings.demoMode && logHas("demo mode switched itself off"), "demo mode off by itself after 6 h");
  });
  expect(runs.size() >= 1 && runs[0].lossAfter < 2, "the demo clean cleaned (%zu runs)", runs.size());
}
SCENARIO(pr_through_the_day, "clean panel: PR stays near 1.00 from morning to evening, not just at the calibration hour") {
  installedDock();
  boot(SOFT_RESTART, [] {
    double lo = 9, hi = 0;
    for (double h = 8.5; h <= 16.51; h += 0.5) {
      runUntilLocal(1, h);
      if (isnan(app.diag.pr)) continue;
      lo = std::min(lo, (double)app.diag.pr); hi = std::max(hi, (double)app.diag.pr);
    }
    expect(lo > 0.96 && hi < 1.04, "PR between %.3f and %.3f over the day (prLow is 0.94)", lo, hi);
  });
}
