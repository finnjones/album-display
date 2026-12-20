#include <unity.h>
#include <initializer_list>
#include "core/link_watch.h"

void setUp() {}
void tearDown() {}

struct Hit {
  LinkAction action;
  uint32_t at;
};

// Steps time forward in 1000 ms steps from `t` (exclusive) up to `until` (inclusive). Every Probe is answered
// with onProbeDone(answer) one second later. Returns the first Rejoin (or, when stopAtProbe, the first non-None
// action) with its time; `t` is left at the time reached.
static Hit run(LinkWatch& w, uint32_t& t, uint32_t until, bool answer = false, bool stopAtProbe = false,
               bool joined = true, bool blocked = false) {
  while (t - until != 0 && (uint32_t)(until - t) <= 0x80000000u) {
    t += 1000;
    LinkAction a = w.step(t, joined, blocked);
    if (a == LinkAction::Probe) {
      if (stopAtProbe) return {a, t};
      w.onProbeDone(t + 1000 > until ? t : t + 1000, answer);
    } else if (a == LinkAction::Rejoin) {
      return {a, t};
    }
  }
  return {LinkAction::None, t};
}

void test_probe_after_30s_quiet_then_every_30s() {
  LinkWatch w;
  w.onJoined(0);
  uint32_t t = 0;
  Hit h = run(w, t, 100000, false, true);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Probe, (uint8_t)h.action);
  TEST_ASSERT_EQUAL_UINT32(30000, h.at);
  w.onProbeDone(31000, false);
  h = run(w, t, 100000, false, true);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Probe, (uint8_t)h.action);
  TEST_ASSERT_EQUAL_UINT32(60000, h.at);
}

void test_no_probe_while_traffic_flows() {
  LinkWatch w;
  w.onJoined(0);
  for (uint32_t t = 1000; t <= 600000; t += 1000) {
    if (t % 5000 == 0) w.onProof(t);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)w.step(t, true, false));
  }
}

void test_rejoin_after_120s_and_two_failures() {
  LinkWatch w;
  w.onJoined(0);
  w.onProof(1000);
  w.onProbeDone(1000, true);  // the router has answered once
  uint32_t t = 1000;
  Hit h = run(w, t, 50000);
  w.onFailure(50000);
  h = run(w, t, 90000);
  w.onFailure(90000);
  h = run(w, t, 300000);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)h.action);
  TEST_ASSERT_EQUAL_UINT32(121000, h.at);
  TEST_ASSERT_EQUAL_UINT32(1, w.rejoins());
}

void test_one_failure_is_not_enough() {
  LinkWatch w;
  w.onJoined(0);
  uint32_t t = 0;
  w.onFailure(10000);
  Hit h = run(w, t, 600000);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)h.action);
  TEST_ASSERT_EQUAL_UINT32(0, w.rejoins());
}

void test_idle_display_never_rejoins() {
  LinkWatch w;
  w.onJoined(0);
  uint32_t t = 0;
  Hit h = run(w, t, 3600000, false);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)h.action);
  TEST_ASSERT_EQUAL_UINT32(0, w.rejoins());
}

void test_never_answered_router_does_not_count() {
  LinkWatch w;
  w.onJoined(0);
  uint32_t t = 0;
  for (int i = 0; i < 40; i++) {
    Hit h = run(w, t, t + 30000, false, true);
    if (h.action == LinkAction::Probe) w.onProbeDone(t, false);
    TEST_ASSERT_NOT_EQUAL((int)LinkAction::Rejoin, (int)h.action);
  }
  TEST_ASSERT_FALSE(w.probeEverOk());
  TEST_ASSERT_EQUAL_UINT32(0, w.rejoins());
}

void test_outbound_failures_alone_trigger() {
  LinkWatch w;
  w.onJoined(0);
  uint32_t t = 0;
  w.onFailure(10000);
  w.onFailure(20000);
  Hit h = run(w, t, 300000, false);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)h.action);
  TEST_ASSERT_EQUAL_UINT32(120000, h.at);
}

void test_probe_answers_prevent_rejoin_during_spotify_outage() {
  LinkWatch w;
  w.onJoined(0);
  for (uint32_t t = 1000; t <= 1800000; t += 1000) {
    if (t % 30000 == 0) {
      w.onFailure(t);
      w.onProbeDone(t, true);
    }
    TEST_ASSERT_NOT_EQUAL((int)LinkAction::Rejoin, (int)w.step(t, true, false));
  }
  TEST_ASSERT_EQUAL_UINT32(0, w.rejoins());
}

void test_waits_grow_2_5_15_and_stay() {
  LinkWatch w;
  w.onJoined(0);
  uint32_t t = 0;
  uint32_t at[4] = {0, 0, 0, 0};
  for (int i = 0; i < 4; i++) {
    // Constant failures until the next Rejoin.
    Hit h = {LinkAction::None, t};
    uint32_t limit = t + 2000000;
    while (h.action != LinkAction::Rejoin && t != limit) {
      w.onFailure(t);
      w.onFailure(t);
      h = run(w, t, t + 1000, false);
    }
    TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)h.action);
    at[i] = h.at;
    w.onJoined(h.at + 3000);
    t = h.at + 3000;
  }
  TEST_ASSERT_EQUAL_UINT32(4, w.rejoins());
  TEST_ASSERT_TRUE(at[1] - at[0] >= 300000);
  TEST_ASSERT_TRUE(at[2] - at[1] >= 900000);
  TEST_ASSERT_TRUE(at[3] - at[2] >= 900000);
}

void test_wait_returns_to_first_after_30_calm_minutes() {
  LinkWatch w;
  w.onJoined(0);
  uint32_t t = 0;
  uint32_t at[2];
  for (int i = 0; i < 2; i++) {
    Hit h = {LinkAction::None, t};
    uint32_t limit = t + 2000000;
    while (h.action != LinkAction::Rejoin && t != limit) {
      w.onFailure(t);
      w.onFailure(t);
      h = run(w, t, t + 1000, false);
    }
    TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)h.action);
    at[i] = h.at;
    w.onJoined(h.at + 3000);
    t = h.at + 3000;
  }
  TEST_ASSERT_EQUAL_UINT32(2, w.rejoins());
  // 30 minutes of steady traffic.
  uint32_t end = t + 1800000 + 10000;
  while (t != end) {
    t += 1000;
    if (t % 10000 == 0) w.onProof(t);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)w.step(t, true, false));
  }
  uint32_t lastProof = t - (t % 10000);
  w.onFailure(t);
  w.onFailure(t);
  Hit h = run(w, t, lastProof + 300000, false);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)h.action);
  TEST_ASSERT_EQUAL_UINT32(lastProof + 120000, h.at);
  // The wait really went back to the first level: the next gap is 5 min, not 15.
  uint32_t calmRejoin = h.at;
  w.onJoined(calmRejoin + 3000);
  t = calmRejoin + 3000;
  h = {LinkAction::None, t};
  uint32_t limit = t + 2000000;
  while (h.action != LinkAction::Rejoin && t != limit) {
    w.onFailure(t);
    w.onFailure(t);
    h = run(w, t, t + 1000, false);
  }
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)h.action);
  TEST_ASSERT_TRUE(h.at - calmRejoin >= 300000);
  TEST_ASSERT_TRUE(h.at - calmRejoin < 900000);
}

void test_never_when_blocked_and_clock_restarts() {
  LinkWatch w;
  w.onJoined(0);
  w.onFailure(1000);
  w.onFailure(2000);
  uint32_t t = 0;
  Hit h = run(w, t, 100000);  // not yet 120 s
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)h.action);
  h = run(w, t, 700000, false, false, true, true);  // blocked for 10 minutes
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)h.action);
  // Unblocked: the old failures are forgotten, so nothing happens however long it stays quiet ...
  h = run(w, t, 900000);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)h.action);
  // ... until two new failures arrive, long after the 120 s since the clock restarted.
  w.onFailure(t);
  w.onFailure(t);
  h = run(w, t, 1200000);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)h.action);
  TEST_ASSERT_EQUAL_UINT32(901000, h.at);
  // And the clock did restart: failures at 700000 + 119000 are not yet enough.
  LinkWatch v;
  v.onJoined(0);
  uint32_t u = 0;
  run(v, u, 700000, false, false, true, true);
  v.onFailure(u);
  v.onFailure(u);
  Hit g = run(v, u, 700000 + 119000);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)g.action);
  g = run(v, u, 700000 + 125000);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)g.action);
  TEST_ASSERT_EQUAL_UINT32(700000 + 120000, g.at);
}

void test_never_when_not_joined() {
  LinkWatch w;
  w.onJoined(0);
  w.onFailure(1000);
  w.onFailure(2000);
  uint32_t t = 0;
  Hit h = run(w, t, 600000, false, false, false);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)h.action);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)w.step(t + 1000, false, false));
}

// Joined with nothing getting through until the first re-join at 120 s, which leaves the display on the Wi-Fi
// with no address.
static uint32_t firstRejoin(LinkWatch& w, uint32_t& t) {
  w.onJoined(0);
  w.onProof(0);
  w.onProbeDone(0, true);
  Hit h = run(w, t, 300000);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)h.action);
  return h.at;
}

void test_waiting_for_address_rejoins_after_5_then_15_minutes() {
  LinkWatch w;
  uint32_t t = 0;
  uint32_t last = firstRejoin(w, t);
  for (uint32_t gap : {300000u, 900000u, 900000u}) {
    LinkAction a = LinkAction::None;
    while (a == LinkAction::None && t - last < 2000000) {
      t += 1000;
      a = w.step(t, false, false, true);
    }
    TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)a);  // never a probe: there is no address
    TEST_ASSERT_EQUAL_UINT32(gap, t - last);
    last = t;
  }
  TEST_ASSERT_EQUAL_UINT32(4, w.rejoins());
}

void test_waiting_for_address_never_rejoins_when_blocked() {
  LinkWatch w;
  uint32_t t = 0;
  const uint32_t first = firstRejoin(w, t);
  for (t = first + 1000; t <= first + 1200000; t += 1000)
    TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)w.step(t, false, true, true));
}

void test_waiting_for_address_without_an_own_rejoin_does_nothing() {
  LinkWatch w;
  for (uint32_t t = 1000; t <= 1200000; t += 1000)
    TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)w.step(t, false, false, true));
}

void test_wait_stays_long_after_rejoins_without_an_address() {
  // Re-joins at 2, 7 and 22 minutes, then the address comes back but still nothing gets through: the next one
  // waits the full 15 minutes, not 2.
  LinkWatch w;
  uint32_t t = 0;
  const uint32_t first = firstRejoin(w, t);
  while (w.rejoins() < 3) w.step(t += 1000, false, false, true);
  const uint32_t third = t;
  TEST_ASSERT_EQUAL_UINT32(first + 1200000, third);
  w.onJoined(t);
  Hit h = run(w, t, third + 2000000);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)h.action);
  TEST_ASSERT_EQUAL_UINT32(third + 900000, h.at);
}

void test_probe_skipped_is_not_a_failure() {
  LinkWatch w;
  w.onJoined(0);
  w.onProbeDone(0, true);
  uint32_t t = 0;
  Hit h = run(w, t, 100000, false, true);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Probe, (uint8_t)h.action);
  TEST_ASSERT_EQUAL_UINT32(30000, h.at);
  w.onProbeSkipped();
  // No Probe again before PROBE_GAP_MS after the first.
  h = run(w, t, 59000, false, true);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)h.action);
  h = run(w, t, 100000, false, true);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Probe, (uint8_t)h.action);
  TEST_ASSERT_EQUAL_UINT32(60000, h.at);
  // Skipped rounds never count: with one real failure on top there is still no Rejoin.
  w.onProbeSkipped();
  w.onFailure(t);
  while (t != 900000) {
    t += 1000;
    LinkAction a = w.step(t, true, false);
    TEST_ASSERT_NOT_EQUAL((int)LinkAction::Rejoin, (int)a);
    if (a == LinkAction::Probe) w.onProbeSkipped();
  }
}

void test_wake_after_30s_quiet_proof() {
  LinkWatch w;
  w.onProof(0);
  TEST_ASSERT_FALSE(w.takeWakePoll());
  w.onProof(31000);
  TEST_ASSERT_TRUE(w.takeWakePoll());
  TEST_ASSERT_FALSE(w.takeWakePoll());
}

void test_no_wake_for_steady_traffic() {
  LinkWatch w;
  w.onJoined(0);
  TEST_ASSERT_TRUE(w.takeWakePoll());
  for (uint32_t t = 5000; t <= 300000; t += 5000) {
    w.onProof(t);
    TEST_ASSERT_FALSE(w.takeWakePoll());
  }
}

void test_wake_on_join() {
  LinkWatch w;
  TEST_ASSERT_FALSE(w.takeWakePoll());
  w.onJoined(5000);
  TEST_ASSERT_TRUE(w.takeWakePoll());
  TEST_ASSERT_FALSE(w.takeWakePoll());
}

void test_since_proof() {
  LinkWatch w;
  TEST_ASSERT_FALSE(w.everProof());
  w.onProof(1000);
  TEST_ASSERT_TRUE(w.everProof());
  TEST_ASSERT_EQUAL_UINT32(3000, w.sinceProofMs(4000));
}

void test_rules_hold_across_millis_wrap() {
  LinkWatch w;
  uint32_t t = 0xFFFFFFFFu - 60000;
  w.onJoined(t);
  w.onProbeDone(t, true);
  w.onFailure(t + 10000);
  w.onFailure(t + 20000);
  Hit h = run(w, t, t + 300000, false);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)h.action);
  TEST_ASSERT_EQUAL_UINT32((0xFFFFFFFFu - 60000) + 120000, h.at);
  TEST_ASSERT_EQUAL_UINT32(1, w.rejoins());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_probe_after_30s_quiet_then_every_30s);
  RUN_TEST(test_no_probe_while_traffic_flows);
  RUN_TEST(test_rejoin_after_120s_and_two_failures);
  RUN_TEST(test_one_failure_is_not_enough);
  RUN_TEST(test_idle_display_never_rejoins);
  RUN_TEST(test_never_answered_router_does_not_count);
  RUN_TEST(test_outbound_failures_alone_trigger);
  RUN_TEST(test_probe_answers_prevent_rejoin_during_spotify_outage);
  RUN_TEST(test_waits_grow_2_5_15_and_stay);
  RUN_TEST(test_wait_returns_to_first_after_30_calm_minutes);
  RUN_TEST(test_never_when_blocked_and_clock_restarts);
  RUN_TEST(test_never_when_not_joined);
  RUN_TEST(test_probe_skipped_is_not_a_failure);
  RUN_TEST(test_waiting_for_address_rejoins_after_5_then_15_minutes);
  RUN_TEST(test_waiting_for_address_never_rejoins_when_blocked);
  RUN_TEST(test_waiting_for_address_without_an_own_rejoin_does_nothing);
  RUN_TEST(test_wait_stays_long_after_rejoins_without_an_address);
  RUN_TEST(test_wake_after_30s_quiet_proof);
  RUN_TEST(test_no_wake_for_steady_traffic);
  RUN_TEST(test_wake_on_join);
  RUN_TEST(test_since_proof);
  RUN_TEST(test_rules_hold_across_millis_wrap);
  return UNITY_END();
}
