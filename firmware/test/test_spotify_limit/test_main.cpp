#include <unity.h>

#include <string>

#include "core/spotify_limit.h"

void setUp() {}
void tearDown() {}

namespace {
constexpr int64_t T0 = 7000000;        // monotonic ms at the first event
constexpr int64_t E0 = 1797000000;     // wall clock at T0, s since 1970 (December 2026)
constexpr int64_t MIN = 60000, HOUR = 3600000;
int64_t epochAt(int64_t ms) { return E0 + (ms - T0) / 1000; }
}  // namespace

void test_fresh_is_normal() {
  SpotifyLimit l;
  l.restore("", T0);
  TEST_ASSERT_FALSE(l.update(T0, E0));
  TEST_ASSERT_TRUE(l.mode(T0) == LimitMode::Normal);
  TEST_ASSERT_EQUAL_UINT32(0, l.holdRemainingMs(T0));
  TEST_ASSERT_EQUAL_UINT32(0, l.floorMs(T0));
  TEST_ASSERT_TRUE(l.extrasAllowed(T0));
  LimitReadout r = l.readout(T0);
  TEST_ASSERT_TRUE(r.lastKind == LimitKind::None);
  TEST_ASSERT_FALSE(r.hasLastAgo);
  TEST_ASSERT_EQUAL_UINT32(0, r.hits);
}

void test_quota_hold_is_exactly_retry_after_then_ramps() {
  SpotifyLimit l;
  l.restore("", T0);
  TEST_ASSERT_EQUAL_UINT32(17867, l.on429(T0, E0, true, 17867));
  TEST_ASSERT_TRUE(l.mode(T0) == LimitMode::Held);
  TEST_ASSERT_EQUAL_UINT32(17867000, l.holdRemainingMs(T0));
  TEST_ASSERT_FALSE(l.extrasAllowed(T0));
  const int64_t end = T0 + 17867000;
  TEST_ASSERT_EQUAL_UINT32(1, l.holdRemainingMs(end - 1));
  TEST_ASSERT_EQUAL_UINT32(0, l.holdRemainingMs(end));
  TEST_ASSERT_TRUE(l.mode(end) == LimitMode::Ramp);
  TEST_ASSERT_EQUAL_UINT32(60000, l.floorMs(end));
  TEST_ASSERT_EQUAL_UINT32(60000, l.floorMs(end + 10 * MIN - 1));
  TEST_ASSERT_EQUAL_UINT32(30000, l.floorMs(end + 10 * MIN));
  TEST_ASSERT_FALSE(l.extrasAllowed(end + 29 * MIN));
  TEST_ASSERT_TRUE(l.mode(end + 30 * MIN) == LimitMode::Normal);
  TEST_ASSERT_EQUAL_UINT32(0, l.floorMs(end + 30 * MIN));
  TEST_ASSERT_TRUE(l.extrasAllowed(end + 30 * MIN));
  LimitReadout r = l.readout(T0 + 1000);
  TEST_ASSERT_TRUE(r.lastKind == LimitKind::Quota);
  TEST_ASSERT_EQUAL_UINT32(17867, r.lastRetryAfterS);
  TEST_ASSERT_EQUAL_UINT32(17866, r.holdS);
  TEST_ASSERT_TRUE(r.hasLastAgo);
  TEST_ASSERT_EQUAL_UINT32(1, r.lastAgoS);
  TEST_ASSERT_EQUAL_UINT32(1, r.hits);
}

void test_missing_retry_after() {
  SpotifyLimit q;
  q.restore("", T0);
  TEST_ASSERT_EQUAL_UINT32(3600, q.on429(T0, E0, true, 0));
  SpotifyLimit r;
  r.restore("", T0);
  TEST_ASSERT_EQUAL_UINT32(30, r.on429(T0, E0, false, 0));
}

void test_plain_rate_limit_adds_a_second() {
  SpotifyLimit l;
  l.restore("", T0);
  TEST_ASSERT_EQUAL_UINT32(6, l.on429(T0, E0, false, 5));
  TEST_ASSERT_EQUAL_UINT32(6000, l.holdRemainingMs(T0));
  TEST_ASSERT_TRUE(l.readout(T0).lastKind == LimitKind::Rate);
  TEST_ASSERT_EQUAL_UINT32(5, l.readout(T0).lastRetryAfterS);
  TEST_ASSERT_TRUE(l.mode(T0 + 6000) == LimitMode::Ramp);  // even a short hold is followed by the ramp
}

void test_a_second_429_within_2_h_of_the_end_escalates() {
  SpotifyLimit l;
  l.restore("", T0);
  l.on429(T0, E0, false, 5);
  const int64_t t = T0 + 6000 + 90 * MIN;  // 90 min after that hold ended
  TEST_ASSERT_EQUAL_UINT32(3600, l.on429(t, epochAt(t), false, 5));
  const int64_t end = t + HOUR;
  TEST_ASSERT_TRUE(l.mode(end - 1) == LimitMode::Held);
  TEST_ASSERT_TRUE(l.mode(end) == LimitMode::Slow);
  TEST_ASSERT_EQUAL_UINT32(60000, l.floorMs(end + 23 * HOUR));
  TEST_ASSERT_FALSE(l.extrasAllowed(end + 23 * HOUR));
  TEST_ASSERT_TRUE(l.mode(end + 24 * HOUR) == LimitMode::Normal);
  // A longer Retry-After than the escalated minimum wins.
  SpotifyLimit m;
  m.restore("", T0);
  m.on429(T0, E0, true, 600);
  const int64_t u = T0 + 600000 + MIN;
  TEST_ASSERT_EQUAL_UINT32(20000, m.on429(u, epochAt(u), true, 20000));
}

void test_a_429_long_after_the_last_hold_does_not_escalate() {
  SpotifyLimit l;
  l.restore("", T0);
  l.on429(T0, E0, false, 5);
  const int64_t t = T0 + 6000 + 2 * HOUR;
  TEST_ASSERT_EQUAL_UINT32(6, l.on429(t, epochAt(t), false, 5));
  TEST_ASSERT_TRUE(l.mode(t + 6000) == LimitMode::Ramp);
  TEST_ASSERT_TRUE(l.mode(t + 6000 + 30 * MIN) == LimitMode::Normal);
  TEST_ASSERT_EQUAL_UINT32(2, l.readout(t).hits);
}

void test_dev_holds_never_escalate() {
  SpotifyLimit l;
  l.restore("", T0);
  TEST_ASSERT_EQUAL_UINT32(6, l.devHold(T0, E0, 5));
  TEST_ASSERT_TRUE(l.mode(T0) == LimitMode::Held);
  TEST_ASSERT_TRUE(l.mode(T0 + 6000) == LimitMode::Ramp);  // it ends like a real one
  // A second development hold 10 min after the first ended: no 1 h minimum, no slow spell.
  const int64_t t = T0 + 6000 + 10 * MIN;
  TEST_ASSERT_EQUAL_UINT32(6, l.devHold(t, epochAt(t), 5));
  TEST_ASSERT_TRUE(l.mode(t + 6000 + 30 * MIN) == LimitMode::Normal);
  // A real 429 after them: a development hold is not a real hold, so this does not escalate either.
  const int64_t u = t + 6000 + 40 * MIN;
  TEST_ASSERT_EQUAL_UINT32(6, l.on429(u, epochAt(u), false, 5));
  TEST_ASSERT_TRUE(l.mode(u + 6000 + 30 * MIN) == LimitMode::Normal);
  // A real 429 within 2 h of that real hold still escalates.
  const int64_t v = u + 6000 + 50 * MIN;
  TEST_ASSERT_EQUAL_UINT32(3600, l.on429(v, epochAt(v), false, 5));
  TEST_ASSERT_TRUE(l.mode(v + HOUR) == LimitMode::Slow);
}

void test_a_dev_hold_between_two_real_429s_does_not_hide_the_first() {
  SpotifyLimit l;
  l.restore("", T0);
  l.on429(T0, E0, false, 5);
  const int64_t t = T0 + 6000 + 20 * MIN;
  TEST_ASSERT_EQUAL_UINT32(121, l.devHold(t, epochAt(t), 120));
  const int64_t u = T0 + 6000 + 90 * MIN;  // 90 min after the real hold ended
  TEST_ASSERT_EQUAL_UINT32(3600, l.on429(u, epochAt(u), false, 5));
  TEST_ASSERT_TRUE(l.mode(u + HOUR) == LimitMode::Slow);
}

void test_floor_can_be_read_ahead() {
  // The phone's "Spotify free at" reads the floor at the end of a hold, before that moment comes.
  SpotifyLimit l;
  l.restore("", T0);
  l.count(T0, SpotifyLimit::HOUR_CAP);
  TEST_ASSERT_EQUAL_UINT32(60000, l.floorMs(T0));               // capped now
  TEST_ASSERT_EQUAL_UINT32(0, l.floorMs(T0 + HOUR + 10 * MIN));  // those requests have left the last hour by then
  const uint32_t s = l.on429(T0, E0, false, 100);
  TEST_ASSERT_EQUAL_UINT32(60000, l.floorMs(T0 + (int64_t)s * 1000));  // the ramp's first 10 min
}

void test_hour_cap() {
  SpotifyLimit l;
  l.restore("", T0);
  l.count(T0, 449);
  TEST_ASSERT_TRUE(l.mode(T0) == LimitMode::Normal);
  l.count(T0 + 30 * MIN, 1);
  TEST_ASSERT_EQUAL_UINT32(450, l.lastHour(T0 + 30 * MIN));
  TEST_ASSERT_TRUE(l.mode(T0 + 30 * MIN) == LimitMode::Capped);
  TEST_ASSERT_EQUAL_UINT32(60000, l.floorMs(T0 + 30 * MIN));
  TEST_ASSERT_FALSE(l.extrasAllowed(T0 + 30 * MIN));
  // The 449 fall out of the hour once their bucket is more than 5 buckets old.
  TEST_ASSERT_TRUE(l.mode(T0 + 70 * MIN) == LimitMode::Normal);
  TEST_ASSERT_EQUAL_UINT32(450, l.lastDay(T0 + 70 * MIN));
}

void test_day_cap() {
  SpotifyLimit l;
  l.restore("", T0);
  for (int i = 0; i < 20; i++) l.count(T0 + i * HOUR, 200);  // 4,000 over 20 hours, 200 an hour
  const int64_t t = T0 + 19 * HOUR;
  TEST_ASSERT_EQUAL_UINT32(4000, l.lastDay(t));
  TEST_ASSERT_TRUE(l.mode(t) == LimitMode::Capped);
  const int64_t u = T0 + 24 * HOUR + 5 * MIN;  // the first hour's requests have left the day
  TEST_ASSERT_EQUAL_UINT32(3800, l.lastDay(u));
  TEST_ASSERT_TRUE(l.mode(u) == LimitMode::Normal);
}

void test_counts_survive_a_long_gap_and_saturate() {
  SpotifyLimit l;
  l.restore("", T0);
  l.count(T0, 100);
  l.count(T0 + 3 * 24 * HOUR, 5);  // three days later: everything older is gone
  TEST_ASSERT_EQUAL_UINT32(5, l.lastDay(T0 + 3 * 24 * HOUR));
  l.count(T0 + 3 * 24 * HOUR, 70000);
  TEST_ASSERT_EQUAL_UINT32(65535, l.lastHour(T0 + 3 * 24 * HOUR));
}

void test_hold_survives_a_restart_with_the_clock_set() {
  SpotifyLimit l;
  l.restore("", T0);
  l.on429(T0, E0, true, 17867);
  const std::string saved = l.storedForm();

  // Power cut; back 2 h later. The new monotonic clock starts near 0.
  const int64_t b = 5000;
  SpotifyLimit after;
  after.restore(saved, b);
  // Before the wall clock is set: blocked for the full saved length.
  TEST_ASSERT_TRUE(after.mode(b) == LimitMode::Held);
  TEST_ASSERT_EQUAL_UINT32(17867000, after.holdRemainingMs(b));
  // The clock is set: the hold ends when it was always going to.
  const int64_t nowS = E0 + 2 * 3600;
  after.update(b + 1000, nowS);
  // (1 s late: the clock readings are whole seconds.)
  TEST_ASSERT_EQUAL_UINT32((17867 - 2 * 3600 + 1) * 1000, after.holdRemainingMs(b + 1000));
  const int64_t end = b + 1000 + (17867 - 2 * 3600 + 1) * 1000LL;
  TEST_ASSERT_TRUE(after.mode(end) == LimitMode::Ramp);
  LimitReadout r = after.readout(b + 1000);
  TEST_ASSERT_TRUE(r.lastKind == LimitKind::Quota);
  TEST_ASSERT_EQUAL_UINT32(17867, r.lastRetryAfterS);
  TEST_ASSERT_TRUE(r.hasLastAgo);
  TEST_ASSERT_EQUAL_UINT32(2 * 3600, r.lastAgoS);
  TEST_ASSERT_EQUAL_UINT32(0, r.hits);  // 429s since this start
}

void test_restart_after_the_hold_ended_does_not_block_once_the_clock_is_set() {
  SpotifyLimit l;
  l.restore("", T0);
  l.on429(T0, E0, true, 600);
  SpotifyLimit after;
  after.restore(l.storedForm(), 1000);
  TEST_ASSERT_TRUE(after.mode(1000) == LimitMode::Held);  // clock not set yet
  after.update(2000, E0 + 3 * 3600);
  TEST_ASSERT_EQUAL_UINT32(0, after.holdRemainingMs(2000));
  TEST_ASSERT_TRUE(after.mode(2000) == LimitMode::Normal);
}

void test_escalation_survives_a_restart() {
  SpotifyLimit l;
  l.restore("", T0);
  l.on429(T0, E0, true, 600);
  SpotifyLimit after;
  after.restore(l.storedForm(), 1000);
  const int64_t nowS = E0 + 600 + 3600;  // an hour after that hold ended
  after.update(1000, nowS);
  TEST_ASSERT_EQUAL_UINT32(3600, after.on429(2000, nowS + 1, true, 60));
}

void test_slow_spell_survives_a_restart() {
  SpotifyLimit l;
  l.restore("", T0);
  l.on429(T0, E0, false, 5);
  const int64_t t = T0 + 6000 + MIN;
  l.on429(t, epochAt(t), false, 5);  // escalated: 1 h hold, then 24 h slow
  SpotifyLimit after;
  after.restore(l.storedForm(), 1000);
  const int64_t nowS = epochAt(t) + 3 * 3600;  // 2 h after that hold ended
  after.update(1000, nowS);
  TEST_ASSERT_TRUE(after.mode(1000) == LimitMode::Slow);
  TEST_ASSERT_TRUE(after.mode(1000 + 22 * HOUR - 1000) == LimitMode::Slow);
  TEST_ASSERT_TRUE(after.mode(1000 + 22 * HOUR + 2000) == LimitMode::Normal);
}

void test_a_429_before_the_clock_is_set_is_kept_and_dated_later() {
  SpotifyLimit l;
  l.restore("", T0);
  l.on429(T0, 0, true, 7200);
  // Restarted at once, still no clock: the full length from start.
  SpotifyLimit early;
  early.restore(l.storedForm(), 100);
  TEST_ASSERT_EQUAL_UINT32(7200000, early.holdRemainingMs(100));
  // In the first run the clock arrives 10 min later: the record gets its wall-clock end.
  TEST_ASSERT_TRUE(l.update(T0 + 10 * MIN, E0 + 600));
  SpotifyLimit later;
  later.restore(l.storedForm(), 100);
  later.update(200, E0 + 3600);
  TEST_ASSERT_EQUAL_UINT32(3601 * 1000, later.holdRemainingMs(200));
}

void test_a_hold_over_before_the_clock_was_set_does_not_block_a_later_restart() {
  SpotifyLimit l;
  l.restore("", T0);
  l.on429(T0, 0, false, 5);  // 6 s, no clock yet
  TEST_ASSERT_TRUE(l.update(T0 + MIN, E0 + 60));  // the clock arrives after the hold ended
  SpotifyLimit after;
  after.restore(l.storedForm(), 1000);  // restarted soon after
  TEST_ASSERT_TRUE(after.mode(1000) == LimitMode::Held);  // no clock yet: the full saved length
  after.update(2000, E0 + 120);
  TEST_ASSERT_EQUAL_UINT32(0, after.holdRemainingMs(2000));
  TEST_ASSERT_TRUE(after.mode(2000) == LimitMode::Ramp);  // it ended under 2 min ago
}

void test_a_garbled_retry_after_holds_at_most_48_h() {
  SpotifyLimit l;
  l.restore("", T0);
  TEST_ASSERT_EQUAL_UINT32(48 * 3600, l.on429(T0, E0, true, 4294967295u));
  TEST_ASSERT_EQUAL_UINT32(4294967295u, l.readout(T0).lastRetryAfterS);  // reported as sent
  TEST_ASSERT_EQUAL_UINT32(0, l.holdRemainingMs(T0 + 48 * HOUR));
}

void test_record_is_cleared_once_it_cannot_matter() {
  SpotifyLimit l;
  l.restore("", T0);
  l.on429(T0, E0, true, 600);
  const int64_t end = T0 + 600000;
  TEST_ASSERT_FALSE(l.update(end + HOUR, epochAt(end + HOUR)));
  TEST_ASSERT_TRUE(l.update(end + 2 * HOUR, epochAt(end + 2 * HOUR)));
  TEST_ASSERT_FALSE(l.update(end + 2 * HOUR + 1000, epochAt(end + 2 * HOUR + 1000)));
  // A later start, even with no clock, is not blocked; the last 429 is still reported.
  SpotifyLimit after;
  after.restore(l.storedForm(), 1000);
  TEST_ASSERT_TRUE(after.mode(1000) == LimitMode::Normal);
  TEST_ASSERT_TRUE(after.readout(1000).lastKind == LimitKind::Quota);
  TEST_ASSERT_EQUAL_UINT32(600, after.readout(1000).lastRetryAfterS);
}

void test_garbage_record_is_nothing() {
  const char* bad[] = {"garbage", "1 2 3", "2 0 0 0 0 0 0 0", "1 a b c d e f g", "1 0 4294967296 0 0 9 0 0"};
  for (const char* s : bad) {
    SpotifyLimit l;
    l.restore(s, 1000);
    TEST_ASSERT_TRUE(l.mode(1000) == LimitMode::Normal);
    TEST_ASSERT_TRUE(l.readout(1000).lastKind == LimitKind::None);
  }
}

void test_names() {
  TEST_ASSERT_EQUAL_STRING("quota", limitKindName(LimitKind::Quota));
  TEST_ASSERT_EQUAL_STRING("rate", limitKindName(LimitKind::Rate));
  TEST_ASSERT_EQUAL_STRING("", limitKindName(LimitKind::None));
  TEST_ASSERT_EQUAL_STRING("normal", limitModeName(LimitMode::Normal));
  TEST_ASSERT_EQUAL_STRING("held", limitModeName(LimitMode::Held));
  TEST_ASSERT_EQUAL_STRING("slow", limitModeName(LimitMode::Slow));
  TEST_ASSERT_EQUAL_STRING("ramp", limitModeName(LimitMode::Ramp));
  TEST_ASSERT_EQUAL_STRING("capped", limitModeName(LimitMode::Capped));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_fresh_is_normal);
  RUN_TEST(test_quota_hold_is_exactly_retry_after_then_ramps);
  RUN_TEST(test_missing_retry_after);
  RUN_TEST(test_plain_rate_limit_adds_a_second);
  RUN_TEST(test_a_second_429_within_2_h_of_the_end_escalates);
  RUN_TEST(test_a_429_long_after_the_last_hold_does_not_escalate);
  RUN_TEST(test_dev_holds_never_escalate);
  RUN_TEST(test_a_dev_hold_between_two_real_429s_does_not_hide_the_first);
  RUN_TEST(test_floor_can_be_read_ahead);
  RUN_TEST(test_hour_cap);
  RUN_TEST(test_day_cap);
  RUN_TEST(test_counts_survive_a_long_gap_and_saturate);
  RUN_TEST(test_hold_survives_a_restart_with_the_clock_set);
  RUN_TEST(test_restart_after_the_hold_ended_does_not_block_once_the_clock_is_set);
  RUN_TEST(test_escalation_survives_a_restart);
  RUN_TEST(test_slow_spell_survives_a_restart);
  RUN_TEST(test_a_429_before_the_clock_is_set_is_kept_and_dated_later);
  RUN_TEST(test_a_hold_over_before_the_clock_was_set_does_not_block_a_later_restart);
  RUN_TEST(test_a_garbled_retry_after_holds_at_most_48_h);
  RUN_TEST(test_record_is_cleared_once_it_cannot_matter);
  RUN_TEST(test_garbage_record_is_nothing);
  RUN_TEST(test_names);
  return UNITY_END();
}
