#include "robot.h"
#include "outputs.h"
#include "pins.h"
#include "config.h"
#include "iv_tracer.h"
#include "settings.h"

enum RobotCmd : uint8_t { RC_START, RC_START_SPRAY, RC_ABORT, RC_CLEAR, RC_MIST, RC_NOMIST };

static QueueHandle_t cmdQueue;
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static RobotStatus st;           // guarded by mux
static volatile bool runFinished = false;
static volatile bool manual = false;      // bench test from the console
static volatile uint32_t manualUntil = 0;

// Task-local
static uint32_t stateSince = 0;
static int targetDuty = 0;       // signed: + away from dock
static int currentDuty = 0;
static bool sprayFirstRun = false;   // this run sprays first: MIST_OUT → MIST_BACK → DRY_OUT → DRY_BACK

static bool parkPressed() { return digitalRead(PIN_LIMIT_PARK) == LOW; }
static bool farPressed() { return digitalRead(PIN_LIMIT_FAR) == LOW; }

// Debounced switch reads (task-local)
static bool dbPark = false, dbFar = false;
static uint32_t parkChange = 0, farChange = 0;
static void readSwitches(uint32_t now) {
  bool p = parkPressed(), f = farPressed();
  if (p != dbPark) { if (!parkChange) parkChange = now; else if (now - parkChange >= LIMIT_DEBOUNCE_MS) { dbPark = p; parkChange = 0; } }
  else parkChange = 0;
  if (f != dbFar) { if (!farChange) farChange = now; else if (now - farChange >= LIMIT_DEBOUNCE_MS) { dbFar = f; farChange = 0; } }
  else farChange = 0;
}

static void setState(NxRobotState s, uint8_t progress) {
  portENTER_CRITICAL(&mux);
  st.state = s; st.progress = progress;
  portEXIT_CRITICAL(&mux);
  stateSince = millis();
}

static void stopAll() {
  targetDuty = 0; currentDuty = 0;
  driveSet(0); rollerSet(0); pumpSet(false);
}

static void fault(const char *why) {
  stopAll();
  portENTER_CRITICAL(&mux);
  st.fault = why;
  portEXIT_CRITICAL(&mux);
  setState(NX_R_FAULT, 0);
  Serial.printf("[robot] FAULT: %s\n", why);
}

// Soft start: ramp the carriage duty to the target.
static void rampDrive(uint32_t dtMs) {
  if (currentDuty == targetDuty) return;
  int step = (int)((long)DRIVE_DUTY * dtMs / DRIVE_RAMP_MS);
  if (step < 1) step = 1;
  if (targetDuty == 0 || (targetDuty > 0) != (currentDuty > 0)) {
    currentDuty = 0;                 // stop or reverse: cut at once, never coast into a switch
    if (targetDuty == 0) { driveSet(0); return; }
  }
  if (currentDuty < targetDuty) currentDuty = min(currentDuty + step, targetDuty);
  else currentDuty = max(currentDuty - step, targetDuty);
  driveSet(currentDuty);
}

static void beginMove(NxRobotState s, int dir, bool roller, bool pump, uint8_t progress) {
  rollerSet(roller ? ROLLER_DUTY : 0);
  pumpSet(pump);
  targetDuty = dir * (pump ? DRIVE_DUTY_WET : DRIVE_DUTY);
  setState(s, progress);
}

// First pass of a run, from the park switch.
static void beginRun() {
  if (sprayFirstRun) {
    portENTER_CRITICAL(&mux); st.misted = true; portEXIT_CRITICAL(&mux);
    beginMove(NX_R_MIST_OUT, +1, true, true, 5);
  } else {
    beginMove(NX_R_DRY_OUT, +1, true, false, 5);
  }
}

static void finishRun() {
  stopAll();
  portENTER_CRITICAL(&mux);
  st.lastRunMs = millis() - st.runStartedMs;
  portEXIT_CRITICAL(&mux);
  setState(NX_R_DOCKED, 100);
  runFinished = true;
  Serial.println("[robot] run finished, docked");
}

static void handleCommand(RobotCmd c, NxRobotState s) {
  if (c == RC_START || c == RC_START_SPRAY || c == RC_ABORT) { if (manual) { manual = false; stopAll(); } }
  switch (c) {
    case RC_START:
    case RC_START_SPRAY:
      if (s != NX_R_DOCKED) return;
      portENTER_CRITICAL(&mux);
      st.runStartedMs = millis(); st.misted = false; st.fault = "";
      portEXIT_CRITICAL(&mux);
      sprayFirstRun = c == RC_START_SPRAY;
      if (!dbPark) beginMove(NX_R_HOMING, -1, false, false, 0);   // not at the dock: go home first
      else beginRun();
      break;
    case RC_ABORT:
      if (s == NX_R_DOCKED || s == NX_R_FAULT) { stopAll(); return; }
      pumpSet(false);
      beginMove(NX_R_ABORTING, -1, false, false, 0);
      break;
    case RC_CLEAR:
      if (s == NX_R_FAULT) {
        portENTER_CRITICAL(&mux); st.fault = ""; portEXIT_CRITICAL(&mux);
        if (dbPark) setState(NX_R_DOCKED, 0);
        else beginMove(NX_R_HOMING, -1, false, false, 0);
      }
      break;
    case RC_MIST:
      if (s == NX_R_CHECKING) {
        portENTER_CRITICAL(&mux); st.misted = true; portEXIT_CRITICAL(&mux);
        beginMove(NX_R_MIST_OUT, +1, true, true, 60);
      }
      break;
    case RC_NOMIST:
      if (s == NX_R_CHECKING) finishRun();
      break;
  }
}

static void robotTask(void *) {
  uint32_t last = millis();
  bool homingForRun = false;
  for (;;) {
    uint32_t now = millis();
    uint32_t dt = now - last; last = now;
    readSwitches(now);
    portENTER_CRITICAL(&mux);
    st.atPark = dbPark; st.atFar = dbFar;
    NxRobotState s = st.state;
    portEXIT_CRITICAL(&mux);

    RobotCmd c;
    if (xQueueReceive(cmdQueue, &c, 0) == pdTRUE) {
      if ((c == RC_START || c == RC_START_SPRAY) && s == NX_R_DOCKED && !dbPark) homingForRun = true;
      handleCommand(c, s);
      portENTER_CRITICAL(&mux); s = st.state; portEXIT_CRITICAL(&mux);
    }

    uint32_t inState = now - stateSince;
    if (dbPark && dbFar && s != NX_R_FAULT) fault("both limit switches pressed: check wiring");
    else switch (s) {
      case NX_R_HOMING:
        if (dbPark) {
          stopAll();
          if (homingForRun) { homingForRun = false; beginRun(); }
          else setState(NX_R_DOCKED, 0);
        } else if (inState > HOMING_TIMEOUT_MS) fault("could not find the dock switch");
        break;
      case NX_R_DRY_OUT:
        if (dbFar) beginMove(NX_R_DRY_BACK, -1, true, false, sprayFirstRun ? 80 : 30);
        else if (inState > TRAVEL_TIMEOUT_MS) fault("dry pass out: far switch not reached (stuck?)");
        break;
      case NX_R_DRY_BACK:
        if (dbPark) {
          if (sprayFirstRun) finishRun();              // sprayed already: the dry passes finish the run
          else { stopAll(); setState(NX_R_CHECKING, 55); }
        } else if (inState > TRAVEL_TIMEOUT_MS) fault("dry pass back: dock switch not reached");
        break;
      case NX_R_CHECKING:
        // Waiting for the main loop to read the dust sensor (robotContinueAfterCheck).
        if (inState > 20000) finishRun();          // no answer: finish dry only
        break;
      case NX_R_MIST_OUT:
        if (pumpIsOn() && inState > PUMP_MAX_ON_MS) pumpSet(false);
        if (dbFar) beginMove(NX_R_MIST_BACK, -1, true, false, sprayFirstRun ? 30 : 80);
        else if (inState > TRAVEL_TIMEOUT_MS) fault("mist pass out: far switch not reached");
        break;
      case NX_R_MIST_BACK:
        if (dbPark) {
          if (sprayFirstRun) beginMove(NX_R_DRY_OUT, +1, true, false, 55);   // two dry passes to finish
          else finishRun();
        } else if (inState > TRAVEL_TIMEOUT_MS) fault("mist pass back: dock switch not reached");
        break;
      case NX_R_ABORTING:
        if (dbPark) {
          // Home after a Stop: the run is over (the main loop reports it as aborted).
          stopAll();
          portENTER_CRITICAL(&mux);
          st.lastRunMs = millis() - st.runStartedMs;
          portEXIT_CRITICAL(&mux);
          setState(NX_R_DOCKED, 0);
          runFinished = true;
          Serial.println("[robot] stopped run, docked");
        } else if (inState > HOMING_TIMEOUT_MS) fault("abort: dock switch not reached");
        break;
      case NX_R_DOCKED:
      case NX_R_FAULT:
      default:
        if (manual) {
          // Bench jog: still stops at the switches and after its time limit.
          if ((driveGet() > 0 && dbFar) || (driveGet() < 0 && dbPark)) driveSet(0);
          if ((int32_t)(now - manualUntil) > 0) { manual = false; stopAll(); }
        } else if (driveGet() != 0 || pumpIsOn()) {
          stopAll();                                     // belt and braces
        }
        break;
    }
    // A moving carriage must never press into the switch it is heading for.
    if ((targetDuty > 0 && dbFar) || (targetDuty < 0 && dbPark)) { targetDuty = 0; }
    // Cut the motor the moment the switch ahead closes, without waiting for the
    // 30 ms debounce (the state machine still moves on only on the debounced
    // switch). At 0.2 m/s the debounce alone would carry it ~7 mm past the switch.
    bool blocked = ((targetDuty > 0 || driveGet() > 0) && farPressed()) ||
                   ((targetDuty < 0 || driveGet() < 0) && parkPressed());
    if (blocked) { currentDuty = 0; if (driveGet() != 0) driveSet(0); }
    else rampDrive(dt);
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

void robotBegin() {
  cmdQueue = xQueueCreate(8, sizeof(RobotCmd));
  stateSince = millis();
  dbPark = parkPressed(); dbFar = farPressed();
  st.atPark = dbPark; st.atFar = dbFar;
  st.state = NX_R_DOCKED;
  // Core 1 like loop(), higher priority so it pre-empts Wi-Fi uploads.
  xTaskCreatePinnedToCore(robotTask, "robot", 4096, nullptr, 3, nullptr, 1);
  if (!dbPark) Serial.println("[robot] carriage is not at the dock switch; it will home before the next run");
}

bool robotStartClean(const char **reason) {
  RobotStatus s = robotStatus();
  if (s.state == NX_R_FAULT) { if (reason) *reason = "robot fault: check it, then clear"; return false; }
  if (s.state != NX_R_DOCKED) { if (reason) *reason = "already cleaning"; return false; }
  if (tracerBusy()) { if (reason) *reason = "I-V sweep running, try in 5 s"; return false; }
  RobotCmd c = settings.sprayFirst ? RC_START_SPRAY : RC_START;
  xQueueSend(cmdQueue, &c, 0);
  if (reason) *reason = "cleaning started";
  return true;
}

void robotAbort() { RobotCmd c = RC_ABORT; xQueueSend(cmdQueue, &c, 0); }
void robotClearFault() { RobotCmd c = RC_CLEAR; xQueueSend(cmdQueue, &c, 0); }
void robotContinueAfterCheck(bool mist) { RobotCmd c = mist ? RC_MIST : RC_NOMIST; xQueueSend(cmdQueue, &c, 0); }

RobotStatus robotStatus() {
  portENTER_CRITICAL(&mux);
  RobotStatus s = st;
  portEXIT_CRITICAL(&mux);
  return s;
}

bool robotManual(int drive, uint8_t roller, bool pump, uint32_t ms) {
  NxRobotState s = robotStatus().state;
  if (s != NX_R_DOCKED && s != NX_R_FAULT) return false;
  if (tracerBusy()) return false;
  if (ms > 10000) ms = 10000;
  manualUntil = millis() + ms;
  manual = true;
  driveSet(drive); rollerSet(roller); pumpSet(pump);
  return true;
}

bool robotBusy() {
  NxRobotState s = robotStatus().state;
  return s != NX_R_DOCKED && s != NX_R_FAULT;
}

bool robotTakeRunFinished() {
  if (!runFinished) return false;
  runFinished = false;
  return true;
}
