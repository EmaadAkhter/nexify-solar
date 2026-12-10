// sim_internal.h — between the parts of the simulation (not seen by scenarios).
#pragma once
#include <string>
#include <deque>
#include <map>
#include <stdint.h>

namespace sim {
struct SimRestart {};
extern int64_t trueAtBootUs;
extern int64_t sysBaseUs;
extern int resetReason;
extern std::string serialLog;
extern std::deque<char> serialIn;
extern bool restartPending, restartByGuard;
extern std::map<std::string, std::string> nvs;     // "namespace/key" → bytes
extern std::map<std::string, std::string> files;   // LittleFS path → contents
bool inTask();
bool inGuardTask();
bool switchesSettled();
uint8_t pinModeOf(uint8_t pin);
void seed(uint64_t s);
void netBootInit();
}
