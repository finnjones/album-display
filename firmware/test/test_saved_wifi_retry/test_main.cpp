#include <unity.h>
#include "core/saved_wifi_retry.h"

void setUp() {}
void tearDown() {}

constexpr uint32_t MIN = 60000;

// Steps in 1000 ms steps from `t` (exclusive) to `until` (inclusive) and returns the first action that is not
// None (None when there was none); `t` is left at the time reached.
static RetryAction run(SavedWifiRetry& r, uint32_t& t, uint32_t until, bool phone) {
  while (t != until) {
    t += 1000;
    const RetryAction a = r.step(t, phone);
    if (a != RetryAction::None) return a;
  }
  return RetryAction::None;
}

#define CHECK(expected, actual) TEST_ASSERT_EQUAL_UINT8((uint8_t)(expected), (uint8_t)(actual))

void test_joins_the_saved_network_every_minute() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  for (uint32_t n = 1; n <= 3; n++) {
    CHECK(RetryAction::Join, run(r, t, 60 * MIN, false));
    TEST_ASSERT_EQUAL_UINT32(n * MIN, t);
  }
}

void test_a_phone_stops_the_attempt_and_pauses_them() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  CHECK(RetryAction::Join, run(r, t, 60 * MIN, false));
  t += 1000;
  CHECK(RetryAction::Leave, r.step(t, true));  // at once, and only once
  CHECK(RetryAction::None, run(r, t, 10 * MIN, true));
}

void test_attempts_go_on_as_soon_as_the_phone_has_left() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  CHECK(RetryAction::Leave, run(r, t, 60 * MIN, true));
  CHECK(RetryAction::None, run(r, t, 5 * MIN, true));
  CHECK(RetryAction::Join, r.step(t + 1000, false));
  CHECK(RetryAction::None, r.step(t + 2000, false));
}

void test_a_phone_that_stays_cannot_stop_them_for_good() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  CHECK(RetryAction::Leave, run(r, t, 60 * MIN, true));
  const uint32_t joined = t;
  CHECK(RetryAction::Join, run(r, t, 60 * MIN, true));
  TEST_ASSERT_EQUAL_UINT32(joined + 10 * MIN, t);
  CHECK(RetryAction::Join, run(r, t, 60 * MIN, true));
  TEST_ASSERT_EQUAL_UINT32(joined + 11 * MIN, t);
}

void test_a_failed_setup_gives_the_phone_its_full_time_again() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  CHECK(RetryAction::Leave, run(r, t, 60 * MIN, true));
  CHECK(RetryAction::None, run(r, t, 9 * MIN, true));
  r.restart(t);
  CHECK(RetryAction::Join, run(r, t, 60 * MIN, true));
  TEST_ASSERT_EQUAL_UINT32(19 * MIN, t);
}

void test_a_second_phone_visit_stops_the_attempt_again() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  CHECK(RetryAction::Leave, run(r, t, 60 * MIN, true));
  CHECK(RetryAction::None, r.step(t + 1000, false));
  CHECK(RetryAction::Leave, r.step(t + 2000, true));
}

void test_holds_across_millis_wrap() {
  SavedWifiRetry r;
  uint32_t t = 0u - 30000;
  const uint32_t start = t;
  r.restart(t);
  CHECK(RetryAction::Join, run(r, t, start + 60 * MIN, false));
  TEST_ASSERT_EQUAL_UINT32(start + MIN, t);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_joins_the_saved_network_every_minute);
  RUN_TEST(test_a_phone_stops_the_attempt_and_pauses_them);
  RUN_TEST(test_attempts_go_on_as_soon_as_the_phone_has_left);
  RUN_TEST(test_a_phone_that_stays_cannot_stop_them_for_good);
  RUN_TEST(test_a_failed_setup_gives_the_phone_its_full_time_again);
  RUN_TEST(test_a_second_phone_visit_stops_the_attempt_again);
  RUN_TEST(test_holds_across_millis_wrap);
  return UNITY_END();
}
