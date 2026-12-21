#include "wallclock.h"

#include <Arduino.h>
#include <sys/time.h>
#include <time.h>

namespace {
constexpr time_t kSyncedAfter = 1704067200;  // 2024-01-01T00:00:00Z
}

namespace wallclock {

void begin(const std::string& tz) { configTzTime(tz.c_str(), "pool.ntp.org", "time.google.com"); }

void setTz(const std::string& tz) {
  setenv("TZ", tz.c_str(), 1);
  tzset();
}

ClockState now() {
  time_t t = time(nullptr);
  if (t < kSyncedAfter) return {false, 0, 0};
  struct tm lt;
  localtime_r(&t, &lt);
  return {true, (uint8_t)lt.tm_wday, (uint16_t)(lt.tm_hour * 60 + lt.tm_min)};
}

LocalTime localNow() {
  struct timeval tv;
  if (gettimeofday(&tv, nullptr) != 0 || tv.tv_sec < kSyncedAfter) return {false, 0, 0, 0, 0, 0, 0};
  const time_t t = tv.tv_sec;
  struct tm lt;
  localtime_r(&t, &lt);
  return {true,
          (uint8_t)lt.tm_hour,
          (uint8_t)lt.tm_min,
          (uint8_t)(lt.tm_sec > 59 ? 59 : lt.tm_sec),  // a leap second is drawn as :59
          (uint16_t)(tv.tv_usec / 1000),
          (uint8_t)lt.tm_wday,
          (uint8_t)lt.tm_mday};
}

int64_t epochMs() {
  struct timeval tv;
  if (gettimeofday(&tv, nullptr) != 0 || tv.tv_sec < kSyncedAfter) return 0;
  return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

}  // namespace wallclock
