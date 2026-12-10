// harness.h — boots and scenarios (see harness.cpp).
#pragma once
#include <functional>
#include <time.h>

namespace sim {
enum BootKind { POWER_ON, SOFT_RESTART, BROWNOUT };
struct BootOutcome { bool restarted = false, byGuard = false, crashed = false; };
// Run one boot of the dock: setup(), then fn() drives it (runFor, type, ...).
// A restart ends the boot; fn sets expectRestart first if it means one.
BootOutcome boot(BootKind kind, const std::function<void()> &fn);
void startAt(int day, double hour);    // real local time of the first boot
void offFor(double seconds);           // the dock is off (or restarting) this long
double realNow();                      // real unix time between boots
extern std::map<std::string, double> notes;
}

struct Scenario { const char *name; const char *desc; void (*fn)(); };
struct Reg { Reg(const char *n, const char *d, void (*f)()); };
#define SCENARIO(id, desc) static void id(); static Reg reg_##id(#id, desc, id); static void id()

static inline double clock_gettime_s() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
