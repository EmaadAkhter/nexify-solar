#include "rtc.h"
#include <Wire.h>
#include <time.h>
#include <sys/time.h>
#include <esp_sntp.h>
#include <esp_system.h>
#include <esp_attr.h>
#include "pins.h"
#include "config.h"
#include "rtc_codec.h"

static const uint8_t REG_TIME = 0x00, REG_CONTROL = 0x0E, REG_STATUS = 0x0F;
static const uint8_t CTRL_EOSC = 0x80;   // 1 = oscillator stops on battery
static const uint8_t STAT_OSF = 0x80;    // 1 = oscillator stopped at some point: time is not valid

static bool present = false, lostPower = false, wroteFromNtp = false, kept = false;
static ClockSource source = CLOCK_NONE;

// The ESP32's own clock keeps running through a software restart, a crash or a
// watchdog reset (ESP-IDF keeps the time in the RTC block), and only a power
// cut clears it. Where the time came from is kept beside it, in RTC memory.
RTC_NOINIT_ATTR static uint32_t keptMagic;
RTC_NOINIT_ATTR static uint8_t keptSource;
static const uint32_t KEPT_MAGIC = 0x4E58434BUL;   // "NXCK"
static bool timeSet = false;
static volatile bool ntpSynced = false;

static bool readRegs(uint8_t reg, uint8_t *buf, uint8_t n) {
  Wire.beginTransmission(I2C_ADDR_DS3231);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)I2C_ADDR_DS3231, n) != n) return false;
  for (uint8_t k = 0; k < n; k++) buf[k] = Wire.read();
  return true;
}

static bool writeRegs(uint8_t reg, const uint8_t *buf, uint8_t n) {
  Wire.beginTransmission(I2C_ADDR_DS3231);
  Wire.write(reg);
  Wire.write(buf, n);
  return Wire.endTransmission() == 0;
}

// Set the chip, make sure it keeps running on the coin cell, and clear "lost power".
static bool writeChip(uint32_t epoch) {
  uint8_t r[7];
  rtcEncode(epoch, r);
  if (!writeRegs(REG_TIME, r, 7)) return false;
  uint8_t c;
  if (readRegs(REG_CONTROL, &c, 1) && (c & CTRL_EOSC)) { c &= ~CTRL_EOSC; writeRegs(REG_CONTROL, &c, 1); }
  uint8_t st;
  if (readRegs(REG_STATUS, &st, 1) && (st & STAT_OSF)) { st &= ~STAT_OSF; writeRegs(REG_STATUS, &st, 1); }
  lostPower = false;
  return true;
}

static void setSource(ClockSource s) {
  if (s != source || s == CLOCK_MANUAL) timeSet = true;
  source = s;
  kept = false;
  keptSource = (uint8_t)s;
  keptMagic = KEPT_MAGIC;
}

// Restarts after which the ESP32's clock is known to have kept running.
static bool clockSurvived(esp_reset_reason_t why) {
  return why == ESP_RST_SW || why == ESP_RST_PANIC || why == ESP_RST_INT_WDT ||
         why == ESP_RST_TASK_WDT || why == ESP_RST_DEEPSLEEP;
}

// Runs in the SNTP task: only raise a flag, the I²C write happens in loop().
static void onSntp(struct timeval *) { ntpSynced = true; }

void rtcBegin() {
  setenv("TZ", TZ_INFO, 1);              // local time for 'clock set' and the console
  tzset();
  sntp_set_time_sync_notification_cb(onSntp);

  // 1. The ESP32's own clock, if it was set before a software restart.
  if (time(nullptr) > 1700000000) {
    if (clockSurvived(esp_reset_reason()) && keptMagic == KEPT_MAGIC &&
        keptSource > CLOCK_NONE && keptSource <= CLOCK_MANUAL) {
      source = (ClockSource)keptSource;
      kept = true;
      timeSet = true;
      Serial.printf("[clock] kept through the restart: %s (from %s)\n", rtcLocalStamp().c_str(), rtcSourceName());
    } else {
      timeval zero = {0, 0};             // a brownout or reset button may have stopped it: don't trust it
      settimeofday(&zero, nullptr);
    }
  }

  // 2. The DS3231, if fitted.
  uint8_t st;
  present = readRegs(REG_STATUS, &st, 1);
  if (!present) {
    if (!kept) Serial.println("[clock] no DS3231 at 0x68: waiting for internet time or 'clock set'");
    return;
  }
  lostPower = st & STAT_OSF;
  uint8_t r[7];
  uint32_t t;
  if (kept) {
    // The running clock is at least as good as the chip: if the chip had stopped, set it from the clock.
    if (lostPower && writeChip((uint32_t)time(nullptr))) Serial.println("[clock] DS3231 had stopped: set from the kept time");
  } else if (lostPower) {
    Serial.println("[clock] DS3231 lost power (coin cell flat or missing): waiting for internet time or 'clock set'");
  } else if (readRegs(REG_TIME, r, 7) && rtcDecode(r, t)) {
    timeval tv = {(time_t)t, 0};
    settimeofday(&tv, nullptr);
    setSource(CLOCK_RTC);
    Serial.printf("[clock] DS3231: %s\n", rtcLocalStamp().c_str());
  } else {
    Serial.println("[clock] DS3231 holds no valid date: waiting for internet time or 'clock set'");
  }
}

void rtcTick() {
  if (!ntpSynced) return;
  ntpSynced = false;
  setSource(CLOCK_NTP);
  // NTP repeats every hour: keep the chip within a second of it.
  if (present && writeChip((uint32_t)time(nullptr)) && !wroteFromNtp) {
    wroteFromNtp = true;
    Serial.printf("[clock] internet time %s, copied to the DS3231\n", rtcLocalStamp().c_str());
  }
}

bool rtcPresent() { return present; }
bool rtcKept() { return kept; }
bool rtcLostPower() { return lostPower; }
ClockSource rtcSource() { return source; }

const char *rtcSourceName() {
  switch (source) {
    case CLOCK_RTC: return "clock module";
    case CLOCK_NTP: return "internet";
    case CLOCK_MANUAL: return "set by hand";
    default: return "none";
  }
}

bool rtcTakeTimeSet() {
  bool b = timeSet;
  timeSet = false;
  return b;
}

bool rtcSetLocal(int year, int month, int day, int hour, int minute, String &msg) {
  if (year < 2024 || year > 2099 || month < 1 || month > 12 || day < 1 || day > 31 ||
      hour < 0 || hour > 23 || minute < 0 || minute > 59) {
    msg = "use clock set YYYY-MM-DD HH:MM (24-hour, local time)";
    return false;
  }
  struct tm tmv = {};
  tmv.tm_year = year - 1900; tmv.tm_mon = month - 1; tmv.tm_mday = day;
  tmv.tm_hour = hour; tmv.tm_min = minute; tmv.tm_isdst = 0;
  time_t t = mktime(&tmv);                 // local (TZ_INFO) → UTC seconds
  if (t < 1700000000 || tmv.tm_mday != day) { msg = "no such date"; return false; }
  timeval tv = {t, 0};
  settimeofday(&tv, nullptr);
  setSource(CLOCK_MANUAL);
  bool saved = present && writeChip((uint32_t)t);
  msg = "clock set to " + rtcLocalStamp() +
        (saved ? ", saved in the DS3231" : present ? ", but the DS3231 did not answer" : " (no DS3231: lost at the next power cut)");
  return true;
}

String rtcLocalStamp() {
  time_t now = time(nullptr);
  if (now < 1700000000) return "not set";
  struct tm lt;
  localtime_r(&now, &lt);
  char b[40];
  strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S %Z", &lt);
  return String(b);
}

void rtcPrint(Stream &s) {
  s.printf("time       %s (from %s%s)\n", rtcLocalStamp().c_str(), rtcSourceName(), kept ? ", kept through a restart" : "");
  if (source != CLOCK_NONE) s.println("ESP32      its own clock keeps this time while powered, through restarts and updates");
  if (!present) s.println("DS3231     not fitted: a power cut clears the time until Wi-Fi is back or 'clock set'");
  else {
    uint8_t r[7];
    uint32_t t = 0;
    bool ok = readRegs(REG_TIME, r, 7) && rtcDecode(r, t);
    long diff = ok ? (long)t - (long)time(nullptr) : 0;
    if (lostPower) s.println("DS3231     fitted, lost power: not trusted until the time is set");
    else if (ok) s.printf("DS3231     fitted, %+ld s from the dock's clock\n", diff);
    else s.println("DS3231     fitted, holds no valid date");
  }
}
