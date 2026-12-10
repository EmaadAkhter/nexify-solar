// sim_core.cpp — time, the simulated FreeRTOS tasks, pins and PWM, the serial
// port, the ESP32 system calls and the clock the firmware reads with time().
#include "sim.h"
#include "sim_internal.h"
#include <ucontext.h>
#include <deque>
#include <stdexcept>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_sntp.h>
#include "robot.h"
#include "outputs.h"

namespace sim {
uint64_t nowUs = 0;
int64_t trueAtBootUs = 0;
int64_t sysBaseUs = 0;              // the ESP32's own clock (what time() reads) at this boot's power-on
int resetReason = ESP_RST_POWERON;
std::string serialLog;
std::deque<char> serialIn;
bool verbose = false;
bool restartPending = false;
bool restartByGuard = false;
static std::string lineBuf;

int64_t trueUnixUs() { return trueAtBootUs + (int64_t)nowUs; }
double trueUnix() { return trueUnixUs() / 1e6; }
double localHour() { double s = trueUnix() + 5.5 * 3600; return fmod(s, 86400.0) / 3600.0; }
int localDay() { return (int)floor((trueUnix() - cfg.day0Utc) / 86400.0); }

// ------------------------------------------------------------------ tasks (ucontext coroutines)
struct Task {
  ucontext_t ctx;
  void (*fn)(void *);
  void *arg;
  uint64_t wakeAt = 0;
  bool dead = false, idle = false, hideQueue = false;
  std::string name;
  std::vector<char> stack;
};
static std::vector<Task *> tasks;
static Task *cur = nullptr;
static ucontext_t mainCtx;
static Task *robotTaskPtr = nullptr;

static void trampoline(int i) {
  Task *t = tasks[i];
  t->fn(t->arg);
  t->dead = true;
  swapcontext(&t->ctx, &mainCtx);
}

static void setNow(uint64_t t) {
  if (t < nowUs) return;
  nowUs = t;
  worldAdvance(t);
  netAdvance();
}

static void runDue(uint64_t upTo) {
  for (;;) {
    Task *next = nullptr;
    for (Task *t : tasks)
      if (!t->dead && t->wakeAt <= upTo && (!next || t->wakeAt < next->wakeAt)) next = t;
    if (!next) return;
    if (next->wakeAt > nowUs) setNow(next->wakeAt);
    cur = next;
    swapcontext(&mainCtx, &next->ctx);
    cur = nullptr;
    if (restartPending) throw SimRestart();
  }
}

void advanceUs(uint64_t us) {
  if (cur) {                          // a task waits: it sleeps, everything else runs
    cur->wakeAt = nowUs + (us ? us : 1);
    Task *t = cur;
    swapcontext(&t->ctx, &mainCtx);
    return;
  }
  uint64_t target = nowUs + us;
  runDue(target);
  setNow(target);
}

void wakeRobotTask() {
  if (robotTaskPtr && robotTaskPtr->idle) { robotTaskPtr->idle = false; robotTaskPtr->wakeAt = nowUs; }
}

// The robot task checks its switches every 5 ms. While it is parked with
// nothing to do, it sleeps until something can matter to it (a command, an
// output or a switch changing), so a simulated day takes seconds, not minutes.
static bool robotIdle();
bool robotQueueEmpty();
}  // namespace sim

using namespace sim;

// ------------------------------------------------------------------ Arduino time
uint32_t millis() { return (uint32_t)(nowUs / 1000); }
uint32_t micros() { return (uint32_t)nowUs; }
void delay(uint32_t ms) { advanceUs((uint64_t)ms * 1000); }
void delayMicroseconds(uint32_t us) { advanceUs(us); }
int64_t esp_timer_get_time() { return (int64_t)nowUs; }

// ------------------------------------------------------------------ FreeRTOS
struct SimQueue { int cap, size; std::deque<std::vector<uint8_t>> q; Task *owner = nullptr; };
static std::vector<SimQueue *> queues;
QueueHandle_t xQueueCreate(int n, int size) { auto *q = new SimQueue(); q->cap = n; q->size = size; queues.push_back(q); return q; }
int xQueueSend(QueueHandle_t h, const void *item, uint32_t) {
  auto *q = (SimQueue *)h;
  if ((int)q->q.size() >= q->cap) return pdFALSE;
  q->q.emplace_back((const uint8_t *)item, (const uint8_t *)item + q->size);
  if (q->owner && q->owner->idle) { q->owner->idle = false; q->owner->hideQueue = true; q->owner->wakeAt = nowUs; }
  return pdTRUE;
}
int xQueueReceive(QueueHandle_t h, void *item, uint32_t) {
  auto *q = (SimQueue *)h;
  if (cur) {
    q->owner = cur;
    if (cur->hideQueue) { cur->hideQueue = false; return pdFALSE; }
  }
  if (q->q.empty()) return pdFALSE;
  memcpy(item, q->q.front().data(), q->size);
  q->q.pop_front();
  return pdTRUE;
}
namespace sim {
static bool robotIdle() {
  RobotStatus s = robotStatus();
  if (s.state != NX_R_DOCKED && s.state != NX_R_FAULT) return false;
  if (driveGet() != 0 || ledcDutyOf(0) || ledcDutyOf(1) || ledcDutyOf(2) || pinLevel(16)) return false;
  if (!switchesSettled()) return false;
  return true;
}
}  // namespace sim

void vTaskDelay(uint32_t ms) {
  if (!cur) { delay(ms); return; }
  if (cur == robotTaskPtr && robotIdle() && robotQueueEmpty()) {
    cur->idle = true;                 // nothing can change for it until something wakes it
    cur->wakeAt = UINT64_MAX;
    Task *t = cur;
    swapcontext(&t->ctx, &mainCtx);
    return;
  }
  advanceUs((uint64_t)ms * 1000);
}

BaseType_t xTaskCreatePinnedToCore(void (*fn)(void *), const char *name, uint32_t, void *arg, int, TaskHandle_t *h, int) {
  Task *t = new Task();
  t->fn = fn; t->arg = arg; t->name = name; t->wakeAt = nowUs;
  t->stack.resize(512 * 1024);
  getcontext(&t->ctx);
  t->ctx.uc_stack.ss_sp = t->stack.data();
  t->ctx.uc_stack.ss_size = t->stack.size();
  t->ctx.uc_link = nullptr;
  tasks.push_back(t);
  makecontext(&t->ctx, (void (*)())trampoline, 1, (int)tasks.size() - 1);
  if (t->name == "robot") robotTaskPtr = t;
  if (h) *h = t;
  return pdPASS;
}

namespace sim {
bool robotQueueEmpty() {
  for (SimQueue *q : queues) if (q->owner == robotTaskPtr && !q->q.empty()) return false;
  return true;
}
bool inTask() { return cur != nullptr; }
bool inGuardTask() { return cur && cur->name == "guard"; }
}  // namespace sim

// ------------------------------------------------------------------ pins and PWM
static uint8_t levels[40], modes[40];
static int pinCh[40];
static uint32_t chDuty[16];
static bool pinsInit = false;
static void initPins() {
  if (pinsInit) return;
  pinsInit = true;
  for (int k = 0; k < 40; k++) { levels[k] = 0; modes[k] = INPUT; pinCh[k] = -1; }
}
namespace sim {
uint8_t pinLevel(uint8_t pin) { return pin < 40 ? levels[pin] : 0; }
uint32_t ledcDutyOf(uint8_t ch) { return ch < 16 ? chDuty[ch] : 0; }
uint8_t pinModeOf(uint8_t pin) { return pin < 40 ? modes[pin] : 0; }
}
void pinMode(uint8_t pin, uint8_t mode) { initPins(); if (pin < 40) modes[pin] = mode; worldPinChanged(pin); }
void digitalWrite(uint8_t pin, uint8_t level) {
  initPins();
  if (pin >= 40) return;
  uint8_t l = level ? 1 : 0;
  if (levels[pin] == l) return;
  levels[pin] = l;
  worldPinChanged(pin);
}
int digitalRead(uint8_t pin) { initPins(); return worldDigitalRead(pin); }
void ledcSetup(uint8_t, uint32_t, uint8_t) { initPins(); }
void ledcAttachPin(uint8_t pin, uint8_t ch) { initPins(); if (pin < 40) pinCh[pin] = ch; }
void ledcWrite(uint8_t ch, uint32_t duty) {
  initPins();
  if (ch >= 16 || chDuty[ch] == duty) return;
  chDuty[ch] = duty;
  worldPinChanged(200 + ch);
}

// ------------------------------------------------------------------ Serial
HardwareSerial Serial;
size_t HardwareSerial::write(uint8_t c) {
  serialLog += (char)c;
  if (verbose) {
    if (c == '\n') { ::printf("    [%8.1f s] %s\n", nowUs / 1e6, lineBuf.c_str()); lineBuf.clear(); }
    else lineBuf += (char)c;
  }
  return 1;
}
size_t HardwareSerial::write(const uint8_t *b, size_t n) { for (size_t k = 0; k < n; k++) write(b[k]); return n; }
int HardwareSerial::available() { return (int)serialIn.size(); }
int HardwareSerial::read() {
  if (serialIn.empty()) return -1;
  char c = serialIn.front(); serialIn.pop_front(); return (unsigned char)c;
}

// ------------------------------------------------------------------ ESP
EspClass ESP;
void EspClass::restart() {
  restartPending = true;
  if (inGuardTask()) restartByGuard = true;
  if (cur) {                          // from a task: park it for good; the scheduler throws
    cur->dead = true;
    Task *t = cur;
    swapcontext(&t->ctx, &mainCtx);
  }
  throw SimRestart();
}
esp_reset_reason_t esp_reset_reason() { return (esp_reset_reason_t)resetReason; }
esp_err_t esp_read_mac(uint8_t *mac, esp_mac_type_t) {
  const uint8_t m[6] = {0x24, 0x6f, 0x28, 0xab, 0xcd, 0x01};
  memcpy(mac, m, 6);
  return ESP_OK;
}
void esp_fill_random(void *buf, size_t len) { for (size_t k = 0; k < len; k++) ((uint8_t *)buf)[k] = (uint8_t)(rnd() * 256); }

// ------------------------------------------------------------------ the clock time() reads
extern "C" {
time_t __wrap_time(time_t *out) {
  time_t t = (time_t)((sysBaseUs + (int64_t)nowUs) / 1000000);
  if (out) *out = t;
  return t;
}
int __wrap_gettimeofday(struct timeval *tv, void *) {
  int64_t u = sysBaseUs + (int64_t)nowUs;
  tv->tv_sec = u / 1000000; tv->tv_usec = u % 1000000;
  return 0;
}
int __wrap_settimeofday(const struct timeval *tv, const void *) {
  if (tv) sysBaseUs = (int64_t)tv->tv_sec * 1000000 + tv->tv_usec - (int64_t)nowUs;
  return 0;
}
}

// ------------------------------------------------------------------ random
namespace sim {
static uint64_t rngState = 0x9E3779B97F4A7C15ULL;
void seed(uint64_t s) { rngState = s * 0x9E3779B97F4A7C15ULL + 1; }
double rnd() {
  rngState ^= rngState << 13; rngState ^= rngState >> 7; rngState ^= rngState << 17;
  return (rngState >> 11) * (1.0 / 9007199254740992.0);
}
double gauss() { double u = rnd() + 1e-12, v = rnd(); return sqrt(-2 * log(u)) * cos(2 * M_PI * v); }

void type(const std::string &line) {
  for (char c : line) serialIn.push_back(c);
  serialIn.push_back('\n');
  if (line == "clean") lastManualCmd = trueUnix();
}
size_t logMark() { return serialLog.size(); }
std::string logSince(size_t m) { return m < serialLog.size() ? serialLog.substr(m) : std::string(); }
bool logHas(const std::string &s, size_t from) { return serialLog.find(s, from) != std::string::npos; }
}  // namespace sim
