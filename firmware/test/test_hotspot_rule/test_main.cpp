#include <unity.h>
#include <initializer_list>
#include "core/hotspot_rule.h"

void setUp() {}
void tearDown() {}

constexpr uint32_t MIN = 60000;
constexpr uint32_t HOUR = 60 * MIN;

// Steps in 1000 ms steps from `t` (exclusive) to `until` (inclusive). Returns the time step() first said to
// open the hotspot, or 0 when it never did; `t` is left at the time reached.
static uint32_t run(HotspotRule& r, uint32_t& t, uint32_t until, bool online, bool onWifi) {
  while (t != until) {
    t += 1000;
    if (r.step(t, online, onWifi)) return t;
  }
  return 0;
}

// Online until minute 2, then the display re-joins by itself.
static void rejoinAtMinute2(HotspotRule& r, uint32_t& t) {
  r.restart(t);
  const uint32_t start = t;
  TEST_ASSERT_EQUAL_UINT32(0, run(r, t, start + 2 * MIN, true, true));
  r.onOwnRejoin(t);
}

void test_opens_after_5_minutes_from_power_on() {
  HotspotRule r;
  uint32_t t = 0;
  r.restart(t);
  TEST_ASSERT_EQUAL_UINT32(5 * MIN, run(r, t, 60 * MIN, false, false));
}

void test_ordinary_drop_opens_after_5_minutes_even_on_the_wifi() {
  for (bool onWifi : {false, true}) {  // no re-join of its own: no hold
    HotspotRule r;
    uint32_t t = 0;
    r.restart(t);
    run(r, t, 10 * MIN, true, true);
    TEST_ASSERT_EQUAL_UINT32(15 * MIN + 1000, run(r, t, 60 * MIN, false, onWifi));
    TEST_ASSERT_FALSE(r.waitingForAddress());
  }
}

void test_held_after_own_rejoin_until_the_cap() {
  HotspotRule r;
  uint32_t t = 0;
  rejoinAtMinute2(r, t);
  TEST_ASSERT_EQUAL_UINT32(0, run(r, t, 2 * MIN + 10000, false, false));  // joining
  TEST_ASSERT_FALSE(r.waitingForAddress());
  TEST_ASSERT_EQUAL_UINT32(0, run(r, t, 20 * HOUR, false, true));
  TEST_ASSERT_TRUE(r.waitingForAddress());
  TEST_ASSERT_EQUAL_UINT32(24 * HOUR + 2 * MIN + 1000, run(r, t, 30 * HOUR, false, true));
  TEST_ASSERT_FALSE(r.waitingForAddress());
}

void test_own_rejoin_that_never_gets_back_on_opens_after_5_minutes() {
  HotspotRule r;
  uint32_t t = 0;
  rejoinAtMinute2(r, t);
  TEST_ASSERT_EQUAL_UINT32(7 * MIN + 1000, run(r, t, 60 * MIN, false, false));
}

void test_losing_the_wifi_during_the_hold_opens_5_minutes_later() {
  HotspotRule r;
  uint32_t t = 0;
  rejoinAtMinute2(r, t);
  TEST_ASSERT_EQUAL_UINT32(0, run(r, t, 12 * MIN, false, true));
  TEST_ASSERT_EQUAL_UINT32(17 * MIN, run(r, t, 60 * MIN, false, false));
}

void test_a_second_rejoin_during_the_hold_does_not_open_it() {
  HotspotRule r;
  uint32_t t = 0;
  rejoinAtMinute2(r, t);
  TEST_ASSERT_EQUAL_UINT32(0, run(r, t, 7 * MIN + 1000, false, true));
  r.onOwnRejoin(t);
  TEST_ASSERT_EQUAL_UINT32(0, run(r, t, 7 * MIN + 11000, false, false));  // leaving and joining
  // The cap still counts from the first time it went off the network.
  TEST_ASSERT_EQUAL_UINT32(24 * HOUR + 2 * MIN + 1000, run(r, t, 30 * HOUR, false, true));
}

void test_lost_wifi_cannot_outlast_the_cap() {
  HotspotRule r;
  uint32_t t = 0;
  rejoinAtMinute2(r, t);
  TEST_ASSERT_EQUAL_UINT32(0, run(r, t, 24 * HOUR, false, true));
  TEST_ASSERT_EQUAL_UINT32(24 * HOUR + 2 * MIN + 1000, run(r, t, 30 * HOUR, false, false));
}

void test_an_address_ends_the_hold() {
  HotspotRule r;
  uint32_t t = 0;
  rejoinAtMinute2(r, t);
  run(r, t, 4 * MIN, false, true);
  TEST_ASSERT_TRUE(r.waitingForAddress());
  TEST_ASSERT_EQUAL_UINT32(0, run(r, t, 10 * MIN, true, true));
  TEST_ASSERT_FALSE(r.waitingForAddress());
  // A later ordinary drop is back to the plain rule.
  TEST_ASSERT_EQUAL_UINT32(15 * MIN + 1000, run(r, t, 60 * MIN, false, true));
}

void test_rejoin_noted_while_still_reading_online_is_kept() {
  // The station can read as online for a pass after the re-join was asked for.
  HotspotRule r;
  uint32_t t = 0;
  rejoinAtMinute2(r, t);
  run(r, t, 2 * MIN + 2000, true, true);
  TEST_ASSERT_EQUAL_UINT32(0, run(r, t, 20 * MIN, false, true));
  TEST_ASSERT_TRUE(r.waitingForAddress());
}

void test_rejoin_that_never_left_is_forgotten() {
  // Both ways of leaving failed and it stayed online: a later ordinary drop follows the plain rule.
  HotspotRule r;
  uint32_t t = 0;
  rejoinAtMinute2(r, t);
  run(r, t, 3 * MIN, true, true);
  TEST_ASSERT_EQUAL_UINT32(8 * MIN + 1000, run(r, t, 60 * MIN, false, true));
}

void test_rejoin_is_forgotten_10_seconds_later_across_millis_wrap() {
  for (uint32_t onlineFor : {9000u, 10000u}) {
    HotspotRule r;
    uint32_t t = 0u - 2 * MIN - 5000;  // the re-join is 5 s before the wrap
    rejoinAtMinute2(r, t);
    run(r, t, t + onlineFor, true, true);
    r.step(t + 1000, false, true);
    TEST_ASSERT_EQUAL(onlineFor < 10000, r.waitingForAddress());
  }
}

void test_second_outage_starts_its_own_5_minutes() {
  // Held once, back online, then a re-join that never gets back on the Wi-Fi: 5 minutes from this loss.
  HotspotRule r;
  uint32_t t = 0;
  rejoinAtMinute2(r, t);
  run(r, t, 4 * MIN, false, true);
  run(r, t, 20 * MIN, true, true);
  r.onOwnRejoin(t);
  TEST_ASSERT_EQUAL_UINT32(25 * MIN + 1000, run(r, t, 60 * MIN, false, false));
}

void test_restart_counts_5_minutes_again_without_a_hold() {
  // The hotspot closed, or failed to start.
  HotspotRule r;
  uint32_t t = 0;
  rejoinAtMinute2(r, t);
  run(r, t, 60 * MIN, false, true);
  r.restart(t);
  const uint32_t from = t;
  TEST_ASSERT_EQUAL_UINT32(from + 5 * MIN, run(r, t, from + 60 * MIN, false, true));
}

void test_holds_across_millis_wrap() {
  HotspotRule r;
  uint32_t t = 0u - 10 * MIN;
  const uint32_t start = t;
  rejoinAtMinute2(r, t);
  TEST_ASSERT_EQUAL_UINT32(start + 24 * HOUR + 2 * MIN + 1000, run(r, t, start + 30 * HOUR, false, true));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_opens_after_5_minutes_from_power_on);
  RUN_TEST(test_ordinary_drop_opens_after_5_minutes_even_on_the_wifi);
  RUN_TEST(test_held_after_own_rejoin_until_the_cap);
  RUN_TEST(test_own_rejoin_that_never_gets_back_on_opens_after_5_minutes);
  RUN_TEST(test_losing_the_wifi_during_the_hold_opens_5_minutes_later);
  RUN_TEST(test_a_second_rejoin_during_the_hold_does_not_open_it);
  RUN_TEST(test_lost_wifi_cannot_outlast_the_cap);
  RUN_TEST(test_an_address_ends_the_hold);
  RUN_TEST(test_rejoin_noted_while_still_reading_online_is_kept);
  RUN_TEST(test_rejoin_that_never_left_is_forgotten);
  RUN_TEST(test_rejoin_is_forgotten_10_seconds_later_across_millis_wrap);
  RUN_TEST(test_second_outage_starts_its_own_5_minutes);
  RUN_TEST(test_restart_counts_5_minutes_again_without_a_hold);
  RUN_TEST(test_holds_across_millis_wrap);
  return UNITY_END();
}
