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
    if (r.step(t, online, onWifi, true)) return t;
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

void test_opens_5_minutes_after_power_on_without_the_network() {
  for (bool onWifi : {false, true}) {
    HotspotRule r;
    uint32_t t = 0;
    r.restart(t);
    TEST_ASSERT_EQUAL_UINT32(5 * MIN, run(r, t, HOUR, false, onWifi));
  }
}

void test_once_online_opens_only_after_a_day() {
  for (bool onWifi : {false, true}) {
    HotspotRule r;
    uint32_t t = 0;
    r.restart(t);
    TEST_ASSERT_EQUAL_UINT32(0, run(r, t, 10 * MIN, true, true));
    TEST_ASSERT_EQUAL_UINT32(10 * MIN + 1000 + 24 * HOUR, run(r, t, 30 * HOUR, false, onWifi));
  }
}

void test_an_address_starts_the_day_again() {
  HotspotRule r;
  uint32_t t = 0;
  r.restart(t);
  run(r, t, 10 * MIN, true, true);
  TEST_ASSERT_EQUAL_UINT32(0, run(r, t, 20 * HOUR, false, false));
  TEST_ASSERT_EQUAL_UINT32(0, run(r, t, 21 * HOUR, true, true));
  TEST_ASSERT_EQUAL_UINT32(45 * HOUR + 1000, run(r, t, 60 * HOUR, false, false));
}

void test_stays_due_until_it_opens() {
  HotspotRule r;
  uint32_t t = 0;
  r.restart(t);
  run(r, t, 5 * MIN, false, false);
  TEST_ASSERT_TRUE(r.step(t + 1000, false, false, true));
  TEST_ASSERT_TRUE(r.step(t + 2000, false, true, true));
  TEST_ASSERT_FALSE(r.step(t + 3000, true, true, true));  // the network came back first
}

void test_failed_start_is_tried_again_after_5_minutes() {
  for (bool beenOnline : {false, true}) {
    HotspotRule r;
    uint32_t t = 0;
    r.restart(t);
    if (beenOnline) run(r, t, MIN, true, true);
    const uint32_t due = run(r, t, 30 * HOUR, false, false);
    TEST_ASSERT_NOT_EQUAL(0, due);
    r.startFailed(t);
    TEST_ASSERT_EQUAL_UINT32(due + 5 * MIN, run(r, t, due + HOUR, false, false));
    r.startFailed(t);
    TEST_ASSERT_EQUAL_UINT32(due + 10 * MIN, run(r, t, due + HOUR, false, false));
  }
}

void test_restart_counts_again() {  // the hotspot closed while off the network
  HotspotRule r;
  uint32_t t = 0;
  r.restart(t);
  run(r, t, 5 * MIN, false, false);
  r.restart(t);
  TEST_ASSERT_EQUAL_UINT32(10 * MIN, run(r, t, HOUR, false, false));
}

void test_waiting_for_address_only_after_own_rejoin_and_on_the_wifi() {
  HotspotRule r;
  uint32_t t = 0;
  rejoinAtMinute2(r, t);
  run(r, t, 2 * MIN + 10000, false, false);  // joining
  TEST_ASSERT_FALSE(r.waitingForAddress());
  run(r, t, 20 * HOUR, false, true);
  TEST_ASSERT_TRUE(r.waitingForAddress());
  run(r, t, 20 * HOUR + MIN, false, false);  // lost the Wi-Fi itself
  TEST_ASSERT_FALSE(r.waitingForAddress());
  run(r, t, 20 * HOUR + 2 * MIN, false, true);
  TEST_ASSERT_TRUE(r.waitingForAddress());
  run(r, t, 20 * HOUR + 3 * MIN, true, true);  // an address
  TEST_ASSERT_FALSE(r.waitingForAddress());
  run(r, t, 20 * HOUR + 9 * MIN, false, true);  // an ordinary drop
  TEST_ASSERT_FALSE(r.waitingForAddress());
}

void test_rejoin_noted_while_still_reading_online_is_kept() {
  // The station can read as online for a pass after the re-join was asked for.
  HotspotRule r;
  uint32_t t = 0;
  rejoinAtMinute2(r, t);
  run(r, t, 2 * MIN + 2000, true, true);
  run(r, t, 20 * MIN, false, true);
  TEST_ASSERT_TRUE(r.waitingForAddress());
}

void test_rejoin_that_never_left_is_forgotten_after_10_seconds() {
  for (uint32_t onlineFor : {9000u, 10000u}) {
    HotspotRule r;
    uint32_t t = 0u - 2 * MIN - 5000;  // the re-join is 5 s before the millis() wrap
    rejoinAtMinute2(r, t);
    run(r, t, t + onlineFor, true, true);
    r.step(t + 1000, false, true, true);
    TEST_ASSERT_EQUAL(onlineFor < 10000, r.waitingForAddress());
  }
}

void test_a_day_across_millis_wrap() {
  HotspotRule r;
  uint32_t t = 0u - 10 * MIN;
  const uint32_t start = t;
  r.restart(t);
  run(r, t, start + 2 * MIN, true, true);
  TEST_ASSERT_EQUAL_UINT32(start + 2 * MIN + 1000 + 24 * HOUR, run(r, t, start + 30 * HOUR, false, false));
}

// Nothing to wait a day for: the hotspot is the only way back.
void test_without_a_saved_network_opens_after_5_minutes() {
  HotspotRule r;
  uint32_t t = 0;
  r.restart(t);
  TEST_ASSERT_EQUAL_UINT32(0, run(r, t, 10 * MIN, true, true));
  TEST_ASSERT_FALSE(r.step(t += 1000, false, false, false));
  TEST_ASSERT_FALSE(r.step(t += 5 * MIN - 1000, false, false, false));
  TEST_ASSERT_TRUE(r.step(t += 1000, false, false, false));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_opens_5_minutes_after_power_on_without_the_network);
  RUN_TEST(test_once_online_opens_only_after_a_day);
  RUN_TEST(test_an_address_starts_the_day_again);
  RUN_TEST(test_stays_due_until_it_opens);
  RUN_TEST(test_failed_start_is_tried_again_after_5_minutes);
  RUN_TEST(test_restart_counts_again);
  RUN_TEST(test_waiting_for_address_only_after_own_rejoin_and_on_the_wifi);
  RUN_TEST(test_rejoin_noted_while_still_reading_online_is_kept);
  RUN_TEST(test_rejoin_that_never_left_is_forgotten_after_10_seconds);
  RUN_TEST(test_a_day_across_millis_wrap);
  RUN_TEST(test_without_a_saved_network_opens_after_5_minutes);
  return UNITY_END();
}
