// sim.h — whole-device simulation of the dock. The real firmware (src/, lib/)
// runs unchanged on a PC; everything it touches is simulated underneath it:
// pins, PWM, the I²C chips register by register, the 1-Wire probes, the relay
// and tracer capacitor, the carriage on its rail, the panel's I–V curve, the
// sun, clouds, dust, Wi-Fi, internet time and the cloud API.
// See README.md in this folder.
#pragma once
#include <Arduino.h>
#include <stdint.h>
#include <string>
#include <vector>
#include <map>
#include <functional>

namespace sim {

// ------------------------------------------------------------------ time
extern uint64_t nowUs;                 // since this boot's power-on (esp_timer, millis)
int64_t trueUnixUs();                  // the real time (UTC), µs
double trueUnix();                     // same, seconds
double localHour();                    // real local time (IST), hours 0..24
int localDay();                        // real local day number since the scenario's day 0
void advanceUs(uint64_t us);           // time passes (yields to the simulated tasks)

// ------------------------------------------------------------------ the world, as a scenario sets it up
enum Sky : uint8_t { SKY_CLEAR, SKY_PASSING, SKY_OVERCAST };
enum { N_STRIPS = 12, S_TWIN = 12, S_COUPON = 13, N_SURF = 14 };

struct DustEvent { int day; double fromH, toH; double loss; };   // extra dust: `loss` spread over the hours

struct WorldCfg {
  int64_t day0Utc = 0;                 // unix time of day 0, 00:00 local (IST)
  Sky sky[32] = {};                    // per local day
  double forecastErr = 0.05;           // Open-Meteo vs reality (fraction)
  // Panel and wiring as built (the firmware's config.h holds estimates of these)
  double iscStc = 1.26, vocStc = 22.3, rsPanel = 0.45, rshSub = 400, ideality = 1.4;   // not the firmware's assumed 1.3
  double loadOhm = 20.3, shuntOhm = 0.0340, wireOhm = 0.05;
  double cleanCellGain = 1.03, twinCellGain = 0.95;
  double dustB0 = 0.060, dustGain = 5.0;   // dust sensor: raw = b0 (1 + gain × coupon loss)
  double dustPerDay = 0.004;           // transmission loss gained per day, everywhere
  double stickyFrac = 0.4;             // share of new dust that a dry brush can't lift
  DustEvent dust[4] = {};
  int nDust = 0;
  // Faults
  double extraSeriesOhm = 0; double faultFromDayH = -1;   // corroded connector from this (day*24+h)
  bool openFrom = false; double openFromDayH = -1;        // connector pulled out
  double shadeFromH = -1, shadeToH = -1, shadeRampMin = 10, shadeT = 0.3;  // pole shadow on substring 2, daily
  double cleanCellDirt = 0;            // loss on the clean reference cell (bird dropping)
  double stuckAtM = -1;                // carriage jams here, m from the dock
  bool ds3231 = false, ds3231Battery = true;
  bool airProbeFirst = false;
  bool relayModuleActiveLow = true;
  // Network
  bool wifiAp = true;                  // the home network is up
  bool serverUp = true;
  double phoneJoinsPortalS = 40;       // first boot: someone joins the setup hotspot after this; <0 never
};

struct Surface { double x, loose, sticky, wetUntil; };

struct WorldState {
  int64_t trueUs = 0;                  // real time at the end of the last boot
  double lastDustT = 0;                // real seconds, dust settled up to here
  Surface s[N_SURF] = {};
  double x = -0.004, v = 0;            // carriage: m from the park switch, m/s
  double capV = 0;
  double tBack = 25, tBackAt = 0;      // panel back temperature (lags the sun)
  bool wifiSaved = false;
  // DS3231
  bool rtcOsf = true; uint8_t rtcCtrl = 0x1C; double rtcMinusTrue = 0; bool rtcEverPowered = false;
  // Stats across boots
  double maxOvertravelMm = 0; int endStopHits = 0; int shootThrough = 0; double pumpMaxOnS = 0;
  double pumpStillS = 0; double waterL = 0; int hotRelaySwitches = 0; int panelShortedByTracer = 0;
};

struct RunRec {                        // one cleaning run as seen by the hardware
  double start, end;                   // real unix seconds
  double sunElev;                      // true sun elevation at the start
  int passes; bool wet; bool manual;
  double lossBefore, lossAfter;        // panel transmission loss, %
};

extern WorldCfg cfg;
extern WorldState W;
extern std::vector<RunRec> runs;
extern double lastManualCmd;           // real unix time a person asked for a clean (console, web, box)

double sunElevation(double unixS);     // true sun, degrees
double poaClear(double unixS);         // clear-sky sunlight on the panel plane, W/m²
double poaNow();                       // sunlight on the panel plane now, clouds included
double panelLossPct();                 // average transmission loss of the panel glass, %
double surfLoss(int k);
double trueLoadCurrent();              // what a multimeter in the panel lead reads now, A
double truePanelVoc();                 // the panel's open-circuit voltage now
double truePanelIsc();
bool relayOnCapacitor();               // K1's contact is on the capacitor side (the click)
bool rollerRunning();
void addDust(double loss, int surfFrom, int surfTo, double sticky);   // dust on surfaces [from, to)

// ------------------------------------------------------------------ cloud API (fake server)
struct SrvEvent { double t; std::string type, data; };
struct Server {
  int readings = 0, sweeps = 0, events = 0, rejected = 0, badItems = 0, uploads = 0, staleItems = 0;
  std::vector<SrvEvent> ev;            // every event, in order
  std::vector<std::pair<std::string, std::string>> queued;   // console commands waiting (id, kind)
  std::string lastVerdict; double lastReadingT = 0;
};
extern Server srv;
std::string serverQueueCommand(const char *kind);
int countEvents(const char *type, const char *contains = nullptr, double since = 0);

// ------------------------------------------------------------------ console and log
void type(const std::string &line);            // typed into the serial console
size_t logMark();
std::string logSince(size_t mark);
bool logHas(const std::string &s, size_t from = 0);
extern bool verbose;

// ------------------------------------------------------------------ running
void runFor(double seconds);
bool runUntil(const std::function<bool()> &cond, double maxSeconds, double stepS = 1.0);
void runUntilLocal(int day, double hour);      // real local time
extern bool expectRestart;

// ------------------------------------------------------------------ checks
void fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void expect(bool ok, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void note(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
extern int failures;
extern bool nightGuard;                // global invariant checks (on unless a scenario turns one off)

// ------------------------------------------------------------------ inside the sim (cores call these)
void worldAdvance(uint64_t toUs);
void worldPinChanged(uint8_t pin);
int worldDigitalRead(uint8_t pin);
bool i2cWrite(uint8_t addr, const uint8_t *b, size_t n);
bool i2cRead(uint8_t addr, uint8_t *b, size_t n);
float dsTempC(int index);
int dsCount();
void dsRequest();
void dsRom(int index, uint8_t rom[8]);
void netAdvance();                     // SNTP, Wi-Fi state
void wakeRobotTask();
uint8_t pinLevel(uint8_t pin);
uint32_t ledcDutyOf(uint8_t ch);
void worldBootInit(bool powerOn);
double rnd();                          // 0..1
double gauss();
}  // namespace sim
