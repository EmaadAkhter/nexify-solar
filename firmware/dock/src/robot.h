// robot.h — the cleaning carriage, as a state machine in its own FreeRTOS
// task (priority above the main loop) so the limit switches are checked every
// 5 ms even while the main loop is busy with Wi-Fi.
//
// One run, dry first (the default): DRY_OUT (to the far switch, brush on) →
// DRY_BACK (to the park switch, brush on) → CHECKING (main loop reads the dust
// sensor) → if dust sticks: MIST_OUT (pump + brush) → MIST_BACK (brush) → DOCKED.
// Spray first (console "order spray"): MIST_OUT → MIST_BACK → DRY_OUT →
// DRY_BACK → DOCKED, with no check. Passes with the pump on run at DRIVE_DUTY_WET.
// Every move stops at its limit switch, or faults after TRAVEL_TIMEOUT_MS.
#pragma once
#include <Arduino.h>
#include "../../common/nexify_link.h"

struct RobotStatus {
  NxRobotState state = NX_R_DOCKED;
  uint8_t progress = 0;          // 0..100 through the run
  bool atPark = false, atFar = false;
  bool misted = false;
  uint32_t runStartedMs = 0;
  uint32_t lastRunMs = 0;        // duration of the last finished run
  const char *fault = "";
};

void robotBegin();
// Start a run. Returns false (with a reason) if it cannot start now.
bool robotStartClean(const char **reason);
void robotAbort();                 // stop and drive home
void robotClearFault();            // after someone has checked the rails
// Called by the main loop when the robot is in CHECKING.
void robotContinueAfterCheck(bool mist);
RobotStatus robotStatus();
bool robotBusy();
// Bench test from the console: run outputs for up to 10 s, only while docked
// or faulted. Limit switches still stop the carriage.
bool robotManual(int drive, uint8_t roller, bool pump, uint32_t ms);                  // anything but DOCKED or FAULT
// True once after each run that ended back at the dock, finished or stopped
// (the main loop re-baselines only after a finished one).
bool robotTakeRunFinished();
