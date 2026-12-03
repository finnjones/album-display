#pragma once
#include <stdint.h>

// Night schedule: when the panel must be dark. Pure logic, no Arduino.
// weekday: 0 = Sunday … 6 = Saturday. minuteOfDay: h*60 + m, 0-1439.

struct TimeOfDay {
  uint8_t h, m;
};

uint16_t minutes(TimeOfDay t);

// One off/on pair. The off-window [off, on) must sit inside noon-to-noon.
struct SchedulePair {
  bool set;
  TimeOfDay off, on;
};

// everyday applies every night; weekend (if set) overrides the off time on
// Friday and Saturday nights and the on time on Saturday and Sunday mornings.
struct Schedule {
  bool enabled;
  SchedulePair everyday, weekend;
};

// Returned by nextChangeMinute when the panel will never switch.
constexpr uint16_t NO_SCHEDULED_CHANGE = UINT16_MAX;

// Enabled, everyday off 22:30 / on 07:00, weekend unset.
Schedule defaultSchedule();

// True when the pair's off-window is non-empty and does not cross noon.
bool pairValid(const SchedulePair& pair);

// True when the schedule allows the panel on at this weekday and minute.
bool scheduleSaysOn(const Schedule& schedule, uint8_t weekday, uint16_t minuteOfDay);

// Minute-of-day of the next on<->off switch after (weekday, minuteOfDay),
// looking up to 48 hours ahead; NO_SCHEDULED_CHANGE if there is none.
uint16_t nextChangeMinute(const Schedule& schedule, uint8_t weekday, uint16_t minuteOfDay);
