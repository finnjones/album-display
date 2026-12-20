#include <unity.h>
#include "core/wifi_history.h"

void setUp() {}
void tearDown() {}

static uint32_t m(uint32_t n) { return n * 60000u; }

void test_minute_keeps_weakest_sample_and_ok() {
  WifiHistory h;
  h.tick(0);
  h.noteSample(-70);
  h.noteSample(-88);
  h.noteSample(-75);
  h.noteOk();
  h.tick(m(1));
  TEST_ASSERT_EQUAL_INT(1, (int)h.size());
  TEST_ASSERT_EQUAL_INT(-88, h.rssiMin(0));
  TEST_ASSERT_EQUAL_INT(1, h.ok(0));
}

void test_failed_minute_is_false_and_ok_wins() {
  WifiHistory h;
  h.tick(0);
  h.noteFailed();
  h.tick(m(1));
  h.noteFailed();
  h.noteOk();
  h.noteFailed();
  h.tick(m(2));
  TEST_ASSERT_EQUAL_INT(2, (int)h.size());
  TEST_ASSERT_EQUAL_INT(0, h.ok(0));
  TEST_ASSERT_EQUAL_INT(1, h.ok(1));
}

void test_untried_minute_is_null() {
  WifiHistory h;
  h.tick(0);
  h.noteSample(-70);
  h.tick(m(1));
  TEST_ASSERT_EQUAL_INT(1, (int)h.size());
  TEST_ASSERT_EQUAL_INT(-70, h.rssiMin(0));
  TEST_ASSERT_EQUAL_INT(-1, h.ok(0));
}

void test_minute_without_sample_has_no_rssi() {
  WifiHistory h;
  h.tick(0);
  h.noteFailed();
  h.tick(m(1));
  TEST_ASSERT_EQUAL_INT(1, (int)h.size());
  TEST_ASSERT_EQUAL_INT(WifiHistory::NO_RSSI, h.rssiMin(0));
  TEST_ASSERT_EQUAL_INT(0, h.ok(0));
}

void test_open_minute_is_not_reported() {
  WifiHistory h;
  h.tick(0);
  h.noteSample(-70);
  h.tick(59999);
  TEST_ASSERT_EQUAL_INT(0, (int)h.size());
}

void test_fewer_than_120_then_oldest_dropped() {
  WifiHistory h;
  h.tick(0);
  for (int i = 0; i < 5; i++) {
    h.noteSample((int8_t)(-50 - i));
    h.tick(m(i + 1));
  }
  TEST_ASSERT_EQUAL_INT(5, (int)h.size());
  for (int i = 0; i < 5; i++) TEST_ASSERT_EQUAL_INT(-50 - i, h.rssiMin(i));

  WifiHistory g;
  g.tick(0);
  for (int i = 0; i < 125; i++) {
    g.noteSample((int8_t)(-(i % 100) - 1));  // minute i holds -(i+1) for i < 100
    g.tick(m(i + 1));
  }
  TEST_ASSERT_EQUAL_INT(120, (int)g.size());
  // [0] is minute 5's (the sixth minute, index 5): -6.
  TEST_ASSERT_EQUAL_INT(-6, g.rssiMin(0));
  TEST_ASSERT_EQUAL_INT(-(124 % 100) - 1, g.rssiMin(119));
}

void test_tick_across_millis_wrap() {
  WifiHistory h;
  h.tick(0xFFFFFFFFu - 29999u);
  h.noteSample(-70);
  h.tick(30000u);  // 60000 ms later, across the wrap
  TEST_ASSERT_EQUAL_INT(1, (int)h.size());
  TEST_ASSERT_EQUAL_INT(-70, h.rssiMin(0));
}

void test_late_tick_closes_every_elapsed_minute() {
  WifiHistory h;
  h.tick(0);
  h.noteSample(-70);
  h.tick(m(3));
  TEST_ASSERT_EQUAL_INT(3, (int)h.size());
  TEST_ASSERT_EQUAL_INT(-70, h.rssiMin(0));
  TEST_ASSERT_EQUAL_INT(WifiHistory::NO_RSSI, h.rssiMin(1));
  TEST_ASSERT_EQUAL_INT(WifiHistory::NO_RSSI, h.rssiMin(2));
  TEST_ASSERT_EQUAL_INT(-1, h.ok(1));
  TEST_ASSERT_EQUAL_INT(-1, h.ok(2));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_minute_keeps_weakest_sample_and_ok);
  RUN_TEST(test_failed_minute_is_false_and_ok_wins);
  RUN_TEST(test_untried_minute_is_null);
  RUN_TEST(test_minute_without_sample_has_no_rssi);
  RUN_TEST(test_open_minute_is_not_reported);
  RUN_TEST(test_fewer_than_120_then_oldest_dropped);
  RUN_TEST(test_tick_across_millis_wrap);
  RUN_TEST(test_late_tick_closes_every_elapsed_minute);
  return UNITY_END();
}
