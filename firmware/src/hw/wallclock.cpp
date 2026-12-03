#include "wallclock.h"

#include <Arduino.h>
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

}  // namespace wallclock
