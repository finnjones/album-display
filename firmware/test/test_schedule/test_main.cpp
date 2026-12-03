#include <unity.h>
#include "core/schedule.h"

// weekday: 0 Sun … 6 Sat; minutes: h*60+m
void test_default_switches_on_the_minute() {
  Schedule s = defaultSchedule();
  TEST_ASSERT_TRUE (scheduleSaysOn(s, 2, 22*60+29));
  TEST_ASSERT_FALSE(scheduleSaysOn(s, 2, 22*60+30));
  TEST_ASSERT_FALSE(scheduleSaysOn(s, 3, 6*60+59));
  TEST_ASSERT_TRUE (scheduleSaysOn(s, 3, 7*60));
}
void test_friday_night_uses_weekend_off_and_saturday_morning_weekend_on() {
  Schedule s = defaultSchedule();
  s.weekend = {true, {23,30}, {9,0}};
  TEST_ASSERT_TRUE (scheduleSaysOn(s, 5, 23*60));      // Fri 23:00: weekend off is 23:30
  TEST_ASSERT_FALSE(scheduleSaysOn(s, 6, 8*60));       // Sat 08:00: weekend on is 09:00
  TEST_ASSERT_FALSE(scheduleSaysOn(s, 0, 23*60));      // Sun night: everyday off 22:30
}
void test_sunday_morning_weekend_monday_morning_everyday() {
  Schedule s = defaultSchedule();
  s.weekend = {true, {23,30}, {9,0}};
  TEST_ASSERT_FALSE(scheduleSaysOn(s, 0, 8*60+30));    // Sun 08:30 still off
  TEST_ASSERT_TRUE (scheduleSaysOn(s, 1, 8*60+30));    // Mon 08:30 on (everyday on 07:00)
}
void test_off_time_after_midnight() {
  Schedule s = defaultSchedule();
  s.everyday = {true, {0,30}, {7,0}};
  TEST_ASSERT_TRUE (scheduleSaysOn(s, 2, 23*60+50));
  TEST_ASSERT_FALSE(scheduleSaysOn(s, 3, 0*60+45));
}
void test_disabled_schedule_always_on() {
  Schedule s = defaultSchedule(); s.enabled = false;
  TEST_ASSERT_TRUE(scheduleSaysOn(s, 3, 3*60));
}
void test_pair_valid_rejects_window_crossing_noon() {
  TEST_ASSERT_TRUE (pairValid({true, {22,30}, {7,0}}));
  TEST_ASSERT_FALSE(pairValid({true, {7,0}, {13,0}}));
  TEST_ASSERT_FALSE(pairValid({true, {22,30}, {22,30}}));
}
void test_next_change() {
  Schedule s = defaultSchedule();
  TEST_ASSERT_EQUAL_UINT16(7*60,     nextChangeMinute(s, 2, 23*60));
  TEST_ASSERT_EQUAL_UINT16(22*60+30, nextChangeMinute(s, 2, 12*60));
}
void test_next_change_uses_weekend_pair() {
  Schedule s = defaultSchedule();
  s.weekend = {true, {23,30}, {9,0}};
  TEST_ASSERT_EQUAL_UINT16(23*60+30, nextChangeMinute(s, 5, 12*60));  // Fri noon → weekend off
  TEST_ASSERT_EQUAL_UINT16(9*60,     nextChangeMinute(s, 5, 23*60+45)); // Fri night → Sat 09:00
}
void test_next_change_disabled_is_never() {
  Schedule s = defaultSchedule(); s.enabled = false;
  TEST_ASSERT_EQUAL_UINT16(NO_SCHEDULED_CHANGE, nextChangeMinute(s, 2, 12*60));
}

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  UNITY_BEGIN();
  RUN_TEST(test_default_switches_on_the_minute);
  RUN_TEST(test_friday_night_uses_weekend_off_and_saturday_morning_weekend_on);
  RUN_TEST(test_sunday_morning_weekend_monday_morning_everyday);
  RUN_TEST(test_off_time_after_midnight);
  RUN_TEST(test_disabled_schedule_always_on);
  RUN_TEST(test_pair_valid_rejects_window_crossing_noon);
  RUN_TEST(test_next_change);
  RUN_TEST(test_next_change_uses_weekend_pair);
  RUN_TEST(test_next_change_disabled_is_never);
  return UNITY_END();
}
