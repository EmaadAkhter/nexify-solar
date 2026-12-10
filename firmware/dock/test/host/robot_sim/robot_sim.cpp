// Host simulation of the robot task (src/robot.cpp): a carriage on a 1.37 m rail with a
// limit switch at each end. Checks both cleaning orders, homing and Stop. From firmware/dock:
//   g++ -std=c++17 -Itest/host/robot_sim/stub -Iinclude -Isrc -Ilib/nexify_core test/host/robot_sim/robot_sim.cpp src/robot.cpp -o robot_sim && ./robot_sim
#include <Arduino.h>
#include <deque>
#include <vector>
#include <stdexcept>
#include <cstring>
#include "robot.h"
#include "outputs.h"
#include "settings.h"
#include "pins.h"
#include "config.h"

SerialStub Serial;
Settings settings;
static uint32_t now_ms = 0;
uint32_t millis() { return now_ms; }
static double pos = 0;              // m from the park switch
static const double RAIL = 1.37;
static int drive = 0, roller = 0; static bool pump = false;
static double pumpOnMs = 0;
struct Pass { char dir; bool pump; int duty; };
static std::vector<Pass> passes;
int digitalRead(int pin) {
  if (pin == PIN_LIMIT_PARK) return pos <= 0.0 ? LOW : HIGH;
  if (pin == PIN_LIMIT_FAR) return pos >= RAIL ? LOW : HIGH;
  return HIGH;
}
void driveSet(int d) {
  if (d != 0 && (drive == 0 || (d > 0) != (drive > 0))) passes.push_back({d > 0 ? '>' : '<', pump, 0});
  drive = d;
  if (d && !passes.empty()) passes.back().duty = std::max(passes.back().duty, abs(d));
}
int driveGet() { return drive; }
void rollerSet(uint8_t d) { roller = d; }
void pumpSet(bool on) { pump = on; }
bool pumpIsOn() { return pump; }
bool tracerBusy() { return false; }
static std::deque<std::vector<uint8_t>> q;
QueueHandle_t xQueueCreate(int, int) { return &q; }
int xQueueSend(QueueHandle_t, const void *item, int) { q.push_back({*(const uint8_t *)item}); return 1; }
int xQueueReceive(QueueHandle_t, void *item, int) { if (q.empty()) return 0; *(uint8_t *)item = q.front()[0]; q.pop_front(); return 1; }
static void (*task)(void *) = nullptr;
void xTaskCreatePinnedToCore(void (*fn)(void *), const char *, int, void *, int, void *, int) { task = fn; }
static uint32_t stopAt = 0;
static std::vector<int> stateLog;
void vTaskDelay(int ms) {
  // 0.25 m/s at full duty: speed scales with duty
  double v = 0.25 * drive / 255.0;
  pos += v * ms / 1000.0;
  if (pos < 0) pos = 0;
  if (pos > RAIL) pos = RAIL;
  if (pump) { pumpOnMs += ms; if (passes.size()) passes.back().pump = true; }
  now_ms += ms;
  int s = robotStatus().state;
  if (stateLog.empty() || stateLog.back() != s) stateLog.push_back(s);
  if (now_ms >= stopAt) throw std::runtime_error("done");
}
static void runFor(uint32_t ms) { stopAt = now_ms + ms; try { task(nullptr); } catch (std::runtime_error &) {} }

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void reset(bool sprayFirst) {
  pos = 0; drive = 0; pump = false; pumpOnMs = 0; passes.clear(); stateLog.clear();
  settings.sprayFirst = sprayFirst;
}
static std::string passStr() { std::string s; for (auto &p : passes) { s += p.dir; if (p.pump) s += "w"; s += " "; } return s; }

int main() {
  robotBegin();
  runFor(100);

  // 1. Dry first: out, back, check → mist out (wet), back
  reset(false);
  const char *why; CHECK(robotStartClean(&why), "start dry");
  runFor(15000);   // until CHECKING
  CHECK(robotStatus().state == NX_R_CHECKING, "dry-first reaches CHECKING, state %d", robotStatus().state);
  robotContinueAfterCheck(true);
  runFor(30000);
  CHECK(robotStatus().state == NX_R_DOCKED && robotTakeRunFinished(), "dry-first+mist finishes docked");
  CHECK(passStr() == "> < >w < ", "dry-first passes: %s", passStr().c_str());
  CHECK(passes.size() == 4 && passes[2].duty == DRIVE_DUTY_WET && passes[0].duty == DRIVE_DUTY, "wet pass slower");
  CHECK(robotStatus().misted, "misted flag");

  // 2. Dry first, no dust left: done after two passes
  reset(false);
  CHECK(robotStartClean(&why), "start dry 2");
  runFor(15000);
  robotContinueAfterCheck(false);
  runFor(1000);
  CHECK(robotStatus().state == NX_R_DOCKED && robotTakeRunFinished() && passStr() == "> < ", "dry only: %s", passStr().c_str());

  // 3. Spray first: wet out, back, dry out, back, no check
  reset(true);
  CHECK(robotStartClean(&why), "start spray");
  runFor(40000);
  CHECK(robotStatus().state == NX_R_DOCKED && robotTakeRunFinished(), "spray-first finishes docked, state %d", robotStatus().state);
  CHECK(passStr() == ">w < > < ", "spray-first passes: %s", passStr().c_str());
  bool sawChecking = false; for (int s : stateLog) if (s == NX_R_CHECKING) sawChecking = true;
  CHECK(!sawChecking, "spray-first never stops to check");
  CHECK(robotStatus().misted, "spray-first misted");
  CHECK(pumpOnMs > 0 && pumpOnMs < PUMP_MAX_ON_MS, "pump %.0f ms", pumpOnMs);

  // 4. Spray first, starting away from the dock: homes first, then the same four passes
  reset(true); pos = 0.6; runFor(100);   // someone pushed it off the dock; let the switch debounce
  CHECK(robotStartClean(&why), "start spray from mid-rail");
  runFor(50000);
  CHECK(robotStatus().state == NX_R_DOCKED && robotTakeRunFinished(), "homed then cleaned");
  CHECK(passStr() == "< >w < > < ", "home + spray-first passes: %s", passStr().c_str());

  // 5. Abort during the spray pass: pump off, goes home, no finished run
  reset(true);
  CHECK(robotStartClean(&why), "start spray 3");
  runFor(2000);
  CHECK(pump, "pump on in the first pass");
  robotAbort();
  runFor(20000);
  CHECK(!pump && robotStatus().state == NX_R_DOCKED && pos == 0, "abort goes home with the pump off");

  printf(fails ? "%d FAILED\n" : "robot sim: all passed\n", fails);
  return fails ? 1 : 0;
}
