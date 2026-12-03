#include <unity.h>
#include "core/power.h"

void setUp() {}
void tearDown() {}

static ClockState at(uint8_t weekday, int h, int m) {
  return ClockState{true, weekday, static_cast<uint16_t>(h * 60 + m)};
}

void test_unsynced_clock_is_dark() {
  PowerController pc;
  PowerDecision d = pc.tick(defaultSchedule(), ClockState{false, 0, 0}, 10);
  TEST_ASSERT_FALSE(d.on);
  TEST_ASSERT_EQUAL(static_cast<int>(PowerReason::ClockNotSynced), static_cast<int>(d.reason));
}

void test_manual_on_at_night_lasts_one_hour() {
  PowerController pc;
  Schedule s = defaultSchedule();
  pc.manualOn(1000);
  PowerDecision d = pc.tick(s, at(2, 23, 0), 4599);
  TEST_ASSERT_TRUE(d.on);
  TEST_ASSERT_EQUAL(static_cast<int>(PowerReason::ManualOn), static_cast<int>(d.reason));
  TEST_ASSERT_EQUAL_UINT32(1, d.manualOnRemainingS);
  d = pc.tick(s, at(2, 23, 0), 4600);
  TEST_ASSERT_FALSE(d.on);
  TEST_ASSERT_EQUAL(static_cast<int>(PowerReason::Schedule), static_cast<int>(d.reason));
}

void test_manual_on_ends_at_scheduled_on_time() {
  PowerController pc;
  Schedule s = defaultSchedule();
  pc.manualOn(0);
  PowerDecision d = pc.tick(s, at(3, 6, 50), 1);
  TEST_ASSERT_TRUE(d.on);
  TEST_ASSERT_EQUAL(static_cast<int>(PowerReason::ManualOn), static_cast<int>(d.reason));
  d = pc.tick(s, at(3, 7, 0), 600);
  TEST_ASSERT_TRUE(d.on);
  TEST_ASSERT_EQUAL(static_cast<int>(PowerReason::Schedule), static_cast<int>(d.reason));
  // Override is gone: back at night it is dark again.
  d = pc.tick(s, at(3, 23, 0), 700);
  TEST_ASSERT_FALSE(d.on);
}

void test_manual_on_works_without_clock() {
  PowerController pc;
  pc.manualOn(0);
  PowerDecision d = pc.tick(defaultSchedule(), ClockState{false, 0, 0}, 10);
  TEST_ASSERT_TRUE(d.on);
  TEST_ASSERT_EQUAL(static_cast<int>(PowerReason::ManualOn), static_cast<int>(d.reason));
}

void test_manual_off_lasts_until_morning() {
  PowerController pc;
  Schedule s = defaultSchedule();
  pc.tick(s, at(2, 19, 59), 1);
  pc.manualOff();
  PowerDecision d = pc.tick(s, at(2, 20, 0), 2);
  TEST_ASSERT_FALSE(d.on);
  TEST_ASSERT_EQUAL(static_cast<int>(PowerReason::ManualOff), static_cast<int>(d.reason));
  d = pc.tick(s, at(2, 22, 30), 9000);
  TEST_ASSERT_FALSE(d.on);
  TEST_ASSERT_EQUAL(static_cast<int>(PowerReason::ManualOff), static_cast<int>(d.reason));
  d = pc.tick(s, at(3, 7, 0), 30000);
  TEST_ASSERT_TRUE(d.on);
  TEST_ASSERT_EQUAL(static_cast<int>(PowerReason::Schedule), static_cast<int>(d.reason));
}

void test_schedule_disabled_follows_manual_only() {
  PowerController pc;
  Schedule s = defaultSchedule();
  s.enabled = false;
  PowerDecision d = pc.tick(s, at(2, 3, 0), 1);
  TEST_ASSERT_TRUE(d.on);
  TEST_ASSERT_EQUAL(static_cast<int>(PowerReason::ScheduleDisabled), static_cast<int>(d.reason));
  pc.manualOff();
  d = pc.tick(s, at(2, 3, 0), 2);
  TEST_ASSERT_FALSE(d.on);
  TEST_ASSERT_EQUAL(static_cast<int>(PowerReason::ManualOff), static_cast<int>(d.reason));
  for (int day = 0; day < 3; ++day) {
    for (int h = 0; h < 24; h += 6) {
      d = pc.tick(s, at(static_cast<uint8_t>((2 + day) % 7), h, 0), 100 + day * 86400 + h * 3600);
      TEST_ASSERT_FALSE(d.on);
      TEST_ASSERT_EQUAL(static_cast<int>(PowerReason::ManualOff), static_cast<int>(d.reason));
    }
  }
}

void test_cancel_override_returns_to_schedule() {
  PowerController pc;
  Schedule s = defaultSchedule();
  pc.manualOn(0);
  PowerDecision d = pc.tick(s, at(2, 23, 0), 1);
  TEST_ASSERT_TRUE(d.on);
  pc.cancelOverride();
  d = pc.tick(s, at(2, 23, 0), 2);
  TEST_ASSERT_FALSE(d.on);
  TEST_ASSERT_EQUAL(static_cast<int>(PowerReason::Schedule), static_cast<int>(d.reason));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_unsynced_clock_is_dark);
  RUN_TEST(test_manual_on_at_night_lasts_one_hour);
  RUN_TEST(test_manual_on_ends_at_scheduled_on_time);
  RUN_TEST(test_manual_on_works_without_clock);
  RUN_TEST(test_manual_off_lasts_until_morning);
  RUN_TEST(test_schedule_disabled_follows_manual_only);
  RUN_TEST(test_cancel_override_returns_to_schedule);
  return UNITY_END();
}
