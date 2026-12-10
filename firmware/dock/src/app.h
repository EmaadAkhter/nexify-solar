// app.h — the dock's main logic: sense → diagnose → decide → act.
#pragma once
#include <Arduino.h>
#include "sensors.h"
#include "diagnosis.h"
#include "iv_tracer.h"
#include "pv_model.h"

struct AppState {
  Reading last;                  // latest sensor reading
  DiagResult diag;               // latest verdict
  float pExp = 0;                // expected power on the 20 Ω load
  float gClearSky = 0, gSky = NAN, sunElev = -90;
  NxAction action = NX_A_NONE;
  bool cleanPlanned = false;     // dust confirmed, waiting for the dawn/dusk window
  uint32_t nextCleanEpoch = 0;
  // Recovery check after a clean
  bool verifying = false;
  float preCleanPr = NAN;
  float lastJudgedPr = NAN;      // the last PR read in good light (cleaning runs in dim light)
  int verifyCount = 0;
  float verifySum = 0;
  bool pendingRatioBaseline = false;
  // Last sweep
  IvSweep sweep;
  uint32_t lastSweepMs = 0;
  bool haveSweep = false;
  const char *cleanTrigger = "";
  bool cleanAborted = false;      // stopped part-way (console or local): no re-baseline
  uint32_t lastRunEndMs = 0;      // millis() when the robot last came home (demo auto-clean gap)
  bool clockSuspect = false;      // the clock disagrees with the daylight: not used for cleaning
};

extern AppState app;
extern PvModel pvModel;
extern Diagnosis diagnosis;

void appBegin();
void appLoop();
// Actions used by the console and the control box
bool appRequestClean(const char *trigger, const char **reason);
// A command from the web console, delivered in the reply to an upload:
// kind "clean" or "stop". The outcome goes back as a "command" event.
void appHandleCommand(const char *id, const char *kind);
// Stop a cleaning run part-way (no re-baseline). False if the robot is parked.
bool appAbortClean(const char *why);
bool appRunSweep(bool verbose);
void appPrintStatus(Stream &s);
void appApplySettings();         // after a calibration change
void appSetDemo(bool on);        // fast timings, cells-only judging (bench, video)
// Clean panel, clean cells, good light: match the twin, set the dust and ratio
// baselines and make PR read 1.00, in one step. msg says what was done or why not.
bool appCalibrateClean(String &msg);
