#include "schedule.h"

namespace {

constexpr uint16_t NOON = 12 * 60;
constexpr uint16_t MINUTES_PER_DAY = 24 * 60;
constexpr uint8_t FRIDAY = 5;
constexpr uint8_t SATURDAY = 6;
constexpr uint8_t SUNDAY = 0;

// Minutes since noon.
uint16_t sinceNoon(uint16_t minuteOfDay) {
  return minuteOfDay >= NOON ? minuteOfDay - NOON : minuteOfDay + NOON;
}

}  // namespace

uint16_t minutes(TimeOfDay t) {
  return static_cast<uint16_t>(t.h * 60 + t.m);
}

Schedule defaultSchedule() {
  return Schedule{true, {true, {22, 30}, {7, 0}}, {false, {0, 0}, {0, 0}}};
}

bool pairValid(const SchedulePair& pair) {
  return sinceNoon(minutes(pair.off)) < sinceNoon(minutes(pair.on));
}

bool scheduleSaysOn(const Schedule& schedule, uint8_t weekday, uint16_t minuteOfDay) {
  if (!schedule.enabled) return true;

  // The evening on which the current night started.
  const uint8_t night = minuteOfDay >= NOON ? weekday : static_cast<uint8_t>((weekday + 6) % 7);
  const uint8_t morning = static_cast<uint8_t>((night + 1) % 7);
  const bool weekendSet = schedule.weekend.set;

  const SchedulePair& offPair =
      (weekendSet && (night == FRIDAY || night == SATURDAY)) ? schedule.weekend : schedule.everyday;
  const SchedulePair& onPair =
      (weekendSet && (morning == SATURDAY || morning == SUNDAY)) ? schedule.weekend : schedule.everyday;

  const uint16_t off = sinceNoon(minutes(offPair.off));
  const uint16_t on = sinceNoon(minutes(onPair.on));
  const uint16_t now = sinceNoon(minuteOfDay);
  return !(off <= now && now < on);
}

uint16_t nextChangeMinute(const Schedule& schedule, uint8_t weekday, uint16_t minuteOfDay) {
  if (!schedule.enabled) return NO_SCHEDULED_CHANGE;

  const bool current = scheduleSaysOn(schedule, weekday, minuteOfDay);
  for (uint16_t step = 0; step < 2 * MINUTES_PER_DAY; ++step) {
    if (++minuteOfDay == MINUTES_PER_DAY) {
      minuteOfDay = 0;
      weekday = static_cast<uint8_t>((weekday + 1) % 7);
    }
    if (scheduleSaysOn(schedule, weekday, minuteOfDay) != current) return minuteOfDay;
  }
  return NO_SCHEDULED_CHANGE;
}
