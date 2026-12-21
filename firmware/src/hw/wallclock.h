#pragma once
#include <stdint.h>

#include <string>

#include "../core/power.h"

// Wall clock from NTP. (Not named `clock`: that clashes with C's clock().)
namespace wallclock {

// Starts SNTP (pool.ntp.org, time.google.com) with a POSIX TZ string, e.g. "AEST-10AEDT,M10.1.0,M4.1.0/3".
void begin(const std::string& tz);

// Changes the time zone; keeps SNTP running.
void setTz(const std::string& tz);

// synced is true once time() is past 2024-01-01. weekday 0 = Sunday, local time.
ClockState now();

// Local time to the millisecond, for the clock when off. synced false (other fields 0) until the clock
// is set, by the same rule as now(). weekday 0 = Sunday; day is the day of the month (1-31).
struct LocalTime {
  bool synced;
  uint8_t hour, minute, second;
  uint16_t ms;
  uint8_t weekday, day;
};
LocalTime localNow();

// Milliseconds since 1970 (UTC), or 0 while the clock is not set.
int64_t epochMs();

}  // namespace wallclock
