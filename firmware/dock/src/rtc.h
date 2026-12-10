// rtc.h — where the dock's clock comes from.
//
// The dock needs the time of day to know where the sun is: it only judges
// dust with the sun up, and only cleans at dawn or dusk. Internet time (NTP)
// sets the clock whenever Wi-Fi is up. An optional DS3231 clock module on the
// I²C bus keeps it through power cuts and on sites with no internet. Once set,
// the ESP32's own clock keeps it while the board has power, through software
// restarts and firmware updates too. With no clock at all, the dock judges
// sunlight on the cells and cleans at dusk seen by the cells (lib/nexify_core/dusk.h).
#pragma once
#include <Arduino.h>

enum ClockSource : uint8_t { CLOCK_NONE, CLOCK_RTC, CLOCK_NTP, CLOCK_MANUAL };

void rtcBegin();                 // after sensors.begin() (Wire is up), before cloudBegin()
void rtcTick();                  // from loop(): copies internet time into the DS3231
bool rtcPresent();               // a DS3231 answered at 0x68
bool rtcLostPower();
bool rtcKept();                  // the time was carried over a software restart             // it had stopped (flat or missing coin cell) and has not been set since
ClockSource rtcSource();
const char *rtcSourceName();
// True once after the clock was set from a new source or by hand.
bool rtcTakeTimeSet();
// Set the clock by hand, in local time (config.h TZ_INFO). For sites that never go online.
bool rtcSetLocal(int year, int month, int day, int hour, int minute, String &msg);
String rtcLocalStamp();          // "2026-12-10 14:02:33 IST", or "not set"
void rtcPrint(Stream &s);
