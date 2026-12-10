// harness.cpp — boots of the simulated dock and the scenario runner.
//
// Each boot runs in its own child process, forked from a process that never
// ran firmware code, so every static in the firmware starts fresh, as after a
// real restart. What a real ESP32 keeps across a restart goes from one boot to
// the next: NVS, LittleFS, the RTC-memory section, the ESP32's clock (soft
// restarts only), and of course the world: dust, the carriage, the DS3231.
#include "sim.h"
#include "sim_internal.h"
#include "harness.h"
#include <unistd.h>
#include <sys/wait.h>
#include <poll.h>
#include <stdarg.h>
#include <esp_system.h>
#include "app.h"
#include "robot.h"

void setup();
void loop();
extern "C" char __start_sim_rtc_noinit[], __stop_sim_rtc_noinit[];

namespace sim {
int failures = 0;
bool expectRestart = false;
static std::string rtcMem;                // RTC slow memory between boots
static int64_t sysAtEndUs = 0;            // the ESP32's clock at the end of the last boot
static int64_t trueNowUs = 0;             // real time between boots
static bool inBoot = false;
static uint64_t maxLoopGapUs = 0;
std::map<std::string, double> notes;

static void vlog(const char *tag, const char *f, va_list a) {
  char b[1024];
  vsnprintf(b, sizeof b, f, a);
  if (inBoot) {
    double lh = localHour();
    printf("    %s [day %d %02d:%02d, up %.0f s] %s\n", tag, localDay(), (int)lh, (int)(fmod(lh, 1) * 60), nowUs / 1e6, b);
  } else {
    printf("    %s %s\n", tag, b);
  }
}
void fail(const char *f, ...) { va_list a; va_start(a, f); vlog("FAIL", f, a); va_end(a); failures++; }
void expect(bool ok, const char *f, ...) {
  va_list a; va_start(a, f);
  vlog(ok ? "ok  " : "FAIL", f, a);
  va_end(a);
  if (!ok) failures++;
}
void note(const char *f, ...) { va_list a; va_start(a, f); vlog("    ", f, a); va_end(a); }

// ------------------------------------------------------------------ running the firmware
static uint64_t nextCheck = 0;
static bool dustAtNightSeen = false;
static void checks() {
  if (nowUs < nextCheck) return;
  nextCheck = nowUs + 1000000;
  if (!nightGuard || dustAtNightSeen) return;
  if (app.diag.verdict == NX_V_DUST && poaNow() < 250) {
    dustAtNightSeen = true;
    fail("DUST verdict with only %.0f W/m2 of real sunlight (sun %.1f deg)", poaNow(), sunElevation(trueUnix()));
  }
}

static void loopOnce() {
  uint64_t t0 = nowUs;
  loop();
  maxLoopGapUs = std::max(maxLoopGapUs, nowUs - t0);
  checks();
}

void runFor(double s) {
  uint64_t end = nowUs + (uint64_t)(s * 1e6);
  while (nowUs < end) loopOnce();
}

bool runUntil(const std::function<bool()> &cond, double maxS, double stepS) {
  uint64_t end = nowUs + (uint64_t)(maxS * 1e6);
  while (nowUs < end) {
    if (cond()) return true;
    uint64_t next = nowUs + (uint64_t)(stepS * 1e6);
    while (nowUs < next) loopOnce();
  }
  return cond();
}

void runUntilLocal(int day, double hour) {
  double target = cfg.day0Utc + day * 86400.0 + hour * 3600.0;
  double now = trueUnix();
  if (target > now) runFor(target - now);
}

// ------------------------------------------------------------------ state between boots
template <typename T> static void putPod(std::string &o, const T &v) { o.append((const char *)&v, sizeof v); }
template <typename T> static void getPod(const char *&p, T &v) { memcpy(&v, p, sizeof v); p += sizeof v; }
static void putStr(std::string &o, const std::string &s) { putPod(o, (uint64_t)s.size()); o += s; }
static std::string getStr(const char *&p) { uint64_t n; getPod(p, n); std::string s(p, n); p += n; return s; }
static void putMap(std::string &o, const std::map<std::string, std::string> &m) {
  putPod(o, (uint64_t)m.size());
  for (auto &kv : m) { putStr(o, kv.first); putStr(o, kv.second); }
}
static void getMap(const char *&p, std::map<std::string, std::string> &m) {
  uint64_t n; getPod(p, n); m.clear();
  for (uint64_t k = 0; k < n; k++) { std::string a = getStr(p); m[a] = getStr(p); }
}

static std::string pack(bool restarted, bool byGuard) {
  std::string o;
  putPod(o, cfg); putPod(o, W);
  putPod(o, (uint64_t)runs.size()); for (auto &r : runs) putPod(o, r);
  putPod(o, srv.readings); putPod(o, srv.sweeps); putPod(o, srv.events); putPod(o, srv.rejected);
  putPod(o, srv.badItems); putPod(o, srv.uploads); putPod(o, srv.staleItems); putPod(o, srv.lastReadingT);
  putStr(o, srv.lastVerdict);
  putPod(o, (uint64_t)srv.ev.size());
  for (auto &e : srv.ev) { putPod(o, e.t); putStr(o, e.type); putStr(o, e.data); }
  putPod(o, (uint64_t)srv.queued.size());
  for (auto &q : srv.queued) { putStr(o, q.first); putStr(o, q.second); }
  putMap(o, nvs); putMap(o, files); putStr(o, rtcMem);
  putPod(o, sysAtEndUs); putPod(o, trueNowUs); putPod(o, lastManualCmd);
  putPod(o, failures); putPod(o, restarted); putPod(o, byGuard);
  putPod(o, (uint64_t)notes.size());
  for (auto &n : notes) { putStr(o, n.first); putPod(o, n.second); }
  return o;
}
static void unpack(const std::string &s, bool &restarted, bool &byGuard) {
  const char *p = s.data();
  getPod(p, cfg); getPod(p, W);
  uint64_t n; getPod(p, n); runs.resize(n); for (auto &r : runs) getPod(p, r);
  getPod(p, srv.readings); getPod(p, srv.sweeps); getPod(p, srv.events); getPod(p, srv.rejected);
  getPod(p, srv.badItems); getPod(p, srv.uploads); getPod(p, srv.staleItems); getPod(p, srv.lastReadingT);
  srv.lastVerdict = getStr(p);
  getPod(p, n); srv.ev.resize(n);
  for (auto &e : srv.ev) { getPod(p, e.t); e.type = getStr(p); e.data = getStr(p); }
  getPod(p, n); srv.queued.resize(n);
  for (auto &q : srv.queued) { q.first = getStr(p); q.second = getStr(p); }
  getMap(p, nvs); getMap(p, files); rtcMem = getStr(p);
  getPod(p, sysAtEndUs); getPod(p, trueNowUs); getPod(p, lastManualCmd);
  getPod(p, failures); getPod(p, restarted); getPod(p, byGuard);
  getPod(p, n); notes.clear();
  for (uint64_t k = 0; k < n; k++) { std::string a = getStr(p); getPod(p, notes[a]); }
}

void fsLoad();
void fsSave();

void startAt(int day, double hour) { trueNowUs = (int64_t)((cfg.day0Utc + day * 86400.0 + hour * 3600.0) * 1e6); }
void offFor(double s) { trueNowUs += (int64_t)(s * 1e6); }
double realNow() { return trueNowUs / 1e6; }

BootOutcome boot(BootKind kind, const std::function<void()> &fn) {
  BootOutcome out;
  size_t rtcLen = __stop_sim_rtc_noinit - __start_sim_rtc_noinit;
  if (kind == POWER_ON || rtcMem.size() != rtcLen) {
    rtcMem.resize(rtcLen);
    for (auto &c : rtcMem) c = (char)(rnd() * 256);          // RTC memory after a power cut: garbage
  }
  int pipefd[2];
  if (pipe(pipefd)) { perror("pipe"); exit(2); }
  fflush(stdout);
  pid_t pid = fork();
  if (pid == 0) {
    close(pipefd[0]);
    inBoot = true;
    memcpy(__start_sim_rtc_noinit, rtcMem.data(), rtcLen);
    nowUs = 0;
    trueAtBootUs = trueNowUs;
    if (kind == POWER_ON) sysBaseUs = 0;
    else sysBaseUs = sysAtEndUs + 300000 - 0;            // the ESP32's clock kept running through the restart
    resetReason = kind == POWER_ON ? ESP_RST_POWERON : kind == BROWNOUT ? ESP_RST_BROWNOUT : ESP_RST_SW;
    seed((uint64_t)trueNowUs ^ (uint64_t)kind);
    worldBootInit(kind == POWER_ON || kind == BROWNOUT);
    netBootInit();
    fsLoad();
    if (kind != POWER_ON) trueAtBootUs += 300000;
    bool restarted = false;
    expectRestart = false;
    try {
      setup();
      fn();
    } catch (SimRestart &) {
      restarted = true;
    }
    if (restarted && (!expectRestart || restartByGuard))
      fail("unexpected restart%s", restartByGuard ? " by the loop watchdog (main loop stalled 30 s)" : "");
    if (maxLoopGapUs > 20000000ULL) fail("main loop blocked for %.1f s at once", maxLoopGapUs / 1e6);
    notes["maxLoopGapS"] = std::max(notes["maxLoopGapS"], maxLoopGapUs / 1e6);
    if (failures && !verbose) {
      // the last lines the dock printed, to see what it was doing
      std::string tail = serialLog.size() > 2500 ? serialLog.substr(serialLog.size() - 2500) : serialLog;
      size_t nl = tail.find('\n');
      if (nl != std::string::npos && serialLog.size() > 2500) tail = tail.substr(nl + 1);
      printf("      --- last serial output ---\n");
      size_t a = 0;
      while (a < tail.size()) { size_t b = tail.find('\n', a); if (b == std::string::npos) b = tail.size(); printf("      | %s\n", tail.substr(a, b - a).c_str()); a = b + 1; }
    }
    fsSave();
    rtcMem.assign(__start_sim_rtc_noinit, rtcLen);
    sysAtEndUs = sysBaseUs + (int64_t)nowUs;
    trueNowUs = trueUnixUs();
    std::string blob = pack(restarted, restartByGuard);
    fflush(stdout);
    size_t off = 0;
    while (off < blob.size()) { ssize_t w = write(pipefd[1], blob.data() + off, blob.size() - off); if (w <= 0) break; off += w; }
    close(pipefd[1]);
    _exit(0);
  }
  close(pipefd[1]);
  std::string blob;
  char buf[65536];
  ssize_t r;
  while ((r = read(pipefd[0], buf, sizeof buf)) > 0) blob.append(buf, r);
  close(pipefd[0]);
  int st = 0;
  waitpid(pid, &st, 0);
  if (!WIFEXITED(st) || WEXITSTATUS(st) != 0 || blob.empty()) {
    printf("    FAIL the simulated boot crashed (%s %d)\n", WIFSIGNALED(st) ? "signal" : "exit", WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st));
    failures++;
    out.crashed = true;
    return out;
  }
  unpack(blob, out.restarted, out.byGuard);
  return out;
}
}  // namespace sim

// ------------------------------------------------------------------ scenario runner
using namespace sim;
std::vector<Scenario> &scenarios() { static std::vector<Scenario> v; return v; }
Reg::Reg(const char *n, const char *d, void (*f)()) { scenarios().push_back({n, d, f}); }

int main(int argc, char **argv) {
  std::string only;
  int jobs = (int)sysconf(_SC_NPROCESSORS_ONLN);
  for (int k = 1; k < argc; k++) {
    std::string a = argv[k];
    if (a == "-v") verbose = true;
    else if (a == "-j" && k + 1 < argc) jobs = atoi(argv[++k]);
    else if (a == "-l") { for (auto &s : scenarios()) printf("%-28s %s\n", s.name, s.desc); return 0; }
    else only = a;
  }
  if (jobs < 1) jobs = 1;
  struct Job { const Scenario *s; pid_t pid; int fd; std::string out; int status; double secs; };
  std::vector<Job> js;
  for (auto &s : scenarios()) if (only.empty() || std::string(s.name).find(only) != std::string::npos) js.push_back({&s, 0, -1, "", 0, 0});
  if (verbose) jobs = 1;
  size_t next = 0, running = 0, done = 0;
  std::vector<double> started(js.size());
  while (done < js.size()) {
    while (running < (size_t)jobs && next < js.size()) {
      Job &j = js[next];
      int fd[2];
      if (pipe(fd)) return 2;
      fflush(stdout);
      started[next] = clock_gettime_s();
      pid_t pid = fork();
      if (pid == 0) {
        close(fd[0]);
        if (!verbose) { dup2(fd[1], 1); }
        printf("%s: %s\n", j.s->name, j.s->desc);
        cfg = WorldCfg();
        j.s->fn();
        fflush(stdout);
        _exit(failures ? 1 : 0);
      }
      close(fd[1]);
      j.pid = pid; j.fd = fd[0];
      next++; running++;
    }
    // read whatever the running jobs printed; reap the ones that finished
    std::vector<struct pollfd> pf;
    std::vector<size_t> idx;
    for (size_t k = 0; k < next; k++) if (js[k].fd >= 0) { pf.push_back({js[k].fd, POLLIN, 0}); idx.push_back(k); }
    if (pf.empty()) continue;
    poll(pf.data(), pf.size(), -1);
    for (size_t q = 0; q < pf.size(); q++) {
      if (!pf[q].revents) continue;
      Job &j = js[idx[q]];
      char buf[65536];
      ssize_t r = read(j.fd, buf, sizeof buf);
      if (r > 0) { j.out.append(buf, r); continue; }
      close(j.fd); j.fd = -1;
      waitpid(j.pid, &j.status, 0);
      j.secs = clock_gettime_s() - started[idx[q]];
      running--; done++;
    }
  }
  int bad = 0;
  for (auto &j : js) {
    bool ok = WIFEXITED(j.status) && WEXITSTATUS(j.status) == 0;
    if (!ok) bad++;
    printf("%s", j.out.c_str());
    printf("  => %s (%.1f s)\n\n", ok ? "PASS" : WIFSIGNALED(j.status) ? "CRASHED" : "FAIL", j.secs);
  }
  printf("%zu scenarios, %d failed\n", js.size(), bad);
  return bad ? 1 : 0;
}
