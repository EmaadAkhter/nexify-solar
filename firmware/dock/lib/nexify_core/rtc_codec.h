// rtc_codec.h — DS3231 time registers (0x00–0x06) ⇄ Unix time. Pure C++, so the
// host tests check it. The dock keeps the chip in UTC; the time zone is applied
// by the ESP32 (TZ_INFO), the same way as internet time.
#pragma once
#include <stdint.h>

// regs[0..6] = seconds, minutes, hours, weekday, date, month (+century bit), year,
// all BCD. Returns false for an unset or impossible time (year outside 2024–2099).
bool rtcDecode(const uint8_t regs[7], uint32_t &epoch);
void rtcEncode(uint32_t epoch, uint8_t regs[7]);

// Days since 1970-01-01 for a civil date, and back (proleptic Gregorian).
int32_t daysFromCivil(int32_t y, uint32_t m, uint32_t d);
void civilFromDays(int32_t z, int32_t &y, uint32_t &m, uint32_t &d);
