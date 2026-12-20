#include <unity.h>
#include <initializer_list>
#include "core/saved_wifi_retry.h"

void setUp() {}
void tearDown() {}

constexpr uint32_t MIN = 60000;

static HotspotNow phone(bool joined) {
  HotspotNow in;
  in.phoneJoined = joined;
  return in;
}

// Steps in 1000 ms steps from `t` (exclusive) to `until` (inclusive) and returns the first action that is not
// None (None when there was none); `t` is left at the time reached.
static RetryAction run(SavedWifiRetry& r, uint32_t& t, uint32_t until, const HotspotNow& in) {
  while (t != until) {
    t += 1000;
    const RetryAction a = r.step(t, in);
    if (a != RetryAction::None) return a;
  }
  return RetryAction::None;
}

static RetryAction run(SavedWifiRetry& r, uint32_t& t, uint32_t until, bool joined) {
  return run(r, t, until, phone(joined));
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

void test_a_phone_pauses_the_attempts_and_ends_one_that_lasts() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  CHECK(RetryAction::Join, run(r, t, 60 * MIN, false));
  CHECK(RetryAction::Leave, run(r, t, 60 * MIN, true));  // once
  TEST_ASSERT_EQUAL_UINT32(MIN + 15000, t);
  CHECK(RetryAction::None, run(r, t, 10 * MIN, true));
}

// An attempt that finds the saved network moves the hotspot to its channel, which can throw the phone off. The
// phone coming back must not end that attempt, or it would keep the display off its network for good.
void test_a_phone_thrown_off_by_an_attempt_does_not_end_it() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  CHECK(RetryAction::Leave, run(r, t, 60 * MIN, true));
  CHECK(RetryAction::Join, run(r, t, 60 * MIN, true));
  const uint32_t tried = t;
  CHECK(RetryAction::None, run(r, t, tried + 3000, false));
  CHECK(RetryAction::None, run(r, t, tried + 14000, true));
}

void test_a_phone_that_comes_and_goes_cannot_stop_them() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  for (int visit = 0; visit < 3; visit++) {
    CHECK(RetryAction::Leave, run(r, t, t + 60 * MIN, true));
    CHECK(RetryAction::None, run(r, t, t + 2 * MIN, true));
    CHECK(RetryAction::Join, r.step(t += 1000, phone(false)));
  }
}

void test_attempts_go_on_as_soon_as_the_phone_has_left() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  CHECK(RetryAction::Leave, run(r, t, 60 * MIN, true));
  CHECK(RetryAction::None, run(r, t, 5 * MIN, true));
  CHECK(RetryAction::Join, r.step(t + 1000, phone(false)));
  CHECK(RetryAction::None, r.step(t + 2000, phone(false)));
}

void test_a_phone_that_stays_cannot_stop_them_for_good() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  CHECK(RetryAction::Leave, run(r, t, 60 * MIN, true));
  const uint32_t joined = 1000;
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

void test_puts_the_saved_network_back_before_anything_else() {
  SavedWifiRetry r;
  r.restart(0);
  for (bool joined : {false, true}) {
    HotspotNow in = phone(joined);
    in.savedBlank = true;
    CHECK(RetryAction::PutBack, r.step(1000, in));
    CHECK(RetryAction::PutBack, r.step(2 * MIN, in));  // until it has worked
  }
}

void test_leaves_the_details_from_the_app_alone_while_they_are_tried() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  t = 5 * MIN;
  for (bool blank : {false, true}) {
    HotspotNow in = phone(true);
    in.detailsPending = true;
    in.detailsAt = 5 * MIN;
    in.savedBlank = blank;
    t = 5 * MIN;
    CHECK(RetryAction::None, run(r, t, 6 * MIN - 1000, in));
    CHECK(RetryAction::DropDetails, r.step(6 * MIN, in));
    CHECK(RetryAction::DropDetails, r.step(6 * MIN + 1000, in));  // until it has worked
  }
}

void test_details_that_arrived_after_the_pass_began_are_not_late() {
  SavedWifiRetry r;
  r.restart(0);
  HotspotNow in = phone(true);
  in.detailsPending = true;
  in.detailsAt = 5 * MIN + 3;
  CHECK(RetryAction::None, r.step(5 * MIN, in));
}

void test_keeps_details_that_worked() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  HotspotNow in = phone(false);
  in.detailsOk = true;
  in.savedBlank = true;
  CHECK(RetryAction::None, run(r, t, 10 * MIN, in));
}

void test_nothing_to_do_once_online() {
  SavedWifiRetry r;
  uint32_t t = 0;
  r.restart(t);
  HotspotNow in = phone(false);
  in.online = true;
  CHECK(RetryAction::None, run(r, t, 10 * MIN, in));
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
  RUN_TEST(test_a_phone_pauses_the_attempts_and_ends_one_that_lasts);
  RUN_TEST(test_a_phone_thrown_off_by_an_attempt_does_not_end_it);
  RUN_TEST(test_a_phone_that_comes_and_goes_cannot_stop_them);
  RUN_TEST(test_attempts_go_on_as_soon_as_the_phone_has_left);
  RUN_TEST(test_a_phone_that_stays_cannot_stop_them_for_good);
  RUN_TEST(test_a_failed_setup_gives_the_phone_its_full_time_again);
  RUN_TEST(test_puts_the_saved_network_back_before_anything_else);
  RUN_TEST(test_leaves_the_details_from_the_app_alone_while_they_are_tried);
  RUN_TEST(test_details_that_arrived_after_the_pass_began_are_not_late);
  RUN_TEST(test_keeps_details_that_worked);
  RUN_TEST(test_nothing_to_do_once_online);
  RUN_TEST(test_holds_across_millis_wrap);
  return UNITY_END();
}
