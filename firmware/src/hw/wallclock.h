#pragma once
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

// Milliseconds since 1970 (UTC), or 0 while the clock is not set.
int64_t epochMs();

}  // namespace wallclock
