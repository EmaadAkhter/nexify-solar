#include "rtc_codec.h"

static uint8_t fromBcd(uint8_t b) { return (uint8_t)((b >> 4) * 10 + (b & 0x0F)); }
static uint8_t toBcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

// H. Hinnant's algorithms (public domain), valid far beyond the DS3231's range.
int32_t daysFromCivil(int32_t y, uint32_t m, uint32_t d) {
  y -= m <= 2;
  const int32_t era = (y >= 0 ? y : y - 399) / 400;
  const uint32_t yoe = (uint32_t)(y - era * 400);
  const uint32_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int32_t)doe - 719468;
}

void civilFromDays(int32_t z, int32_t &y, uint32_t &m, uint32_t &d) {
  z += 719468;
  const int32_t era = (z >= 0 ? z : z - 146096) / 146097;
  const uint32_t doe = (uint32_t)(z - era * 146097);
  const uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const uint32_t mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = (int32_t)yoe + era * 400 + (m <= 2);
}

bool rtcDecode(const uint8_t r[7], uint32_t &epoch) {
  uint8_t sec = fromBcd(r[0] & 0x7F), min = fromBcd(r[1] & 0x7F), hour;
  if (r[2] & 0x40) {                         // 12-hour mode: bit 5 = PM
    hour = (uint8_t)(fromBcd(r[2] & 0x1F) % 12 + ((r[2] & 0x20) ? 12 : 0));
  } else {
    hour = fromBcd(r[2] & 0x3F);
  }
  uint8_t date = fromBcd(r[4] & 0x3F), month = fromBcd(r[5] & 0x1F);
  int32_t year = 2000 + fromBcd(r[6]) + ((r[5] & 0x80) ? 100 : 0);
  if (sec > 59 || min > 59 || hour > 23 || month < 1 || month > 12 || date < 1 || year < 2024 || year > 2099)
    return false;
  static const uint8_t mdays[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
  if (date > mdays[month - 1] || (month == 2 && date == 29 && !leap)) return false;
  int32_t days = daysFromCivil(year, month, date);
  epoch = (uint32_t)days * 86400UL + hour * 3600UL + min * 60UL + sec;
  return true;
}

void rtcEncode(uint32_t epoch, uint8_t r[7]) {
  int32_t days = (int32_t)(epoch / 86400UL);
  uint32_t rem = epoch % 86400UL;
  int32_t y; uint32_t m, d;
  civilFromDays(days, y, m, d);
  r[0] = toBcd((uint8_t)(rem % 60));
  r[1] = toBcd((uint8_t)(rem / 60 % 60));
  r[2] = toBcd((uint8_t)(rem / 3600));          // 24-hour mode
  r[3] = (uint8_t)((days + 3) % 7 + 1);         // 1 = Monday (1970-01-01 was a Thursday)
  r[4] = toBcd((uint8_t)d);
  r[5] = (uint8_t)(toBcd((uint8_t)m) | (y >= 2100 ? 0x80 : 0));
  r[6] = toBcd((uint8_t)(y % 100));
}
