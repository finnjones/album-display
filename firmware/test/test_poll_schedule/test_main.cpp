#include <unity.h>

#include <string>

#include "core/poll_schedule.h"

void setUp() {}
void tearDown() {}

namespace {

constexpr int64_t T0 = 5000000;  // an arbitrary monotonic start, far from 0
constexpr uint32_t REPLY_MS = 300;  // how long each request takes in these tests

NowPlaying playing(const char* id, int64_t progressMs, int64_t durationMs) {
  NowPlaying np;
  np.state = PlayState::Playing;
  np.itemId = id;
  np.progressMs = progressMs;
  np.durationMs = durationMs;
  return np;
}

NowPlaying paused(const char* id) {
  NowPlaying np = playing(id, 1000, 200000);
  np.state = PlayState::Paused;
  return np;
}

NowPlaying nothing() { return NowPlaying(); }

// Makes the check planned (or at `at`) and feeds it np; returns when that check went out.
int64_t check(PollSchedule& s, int64_t at, const NowPlaying& np) {
  s.onReply(at, at + REPLY_MS, np);
  return at;
}

}  // namespace

void test_playing_checks_every_15_s_start_to_start() {
  PollSchedule s;
  s.restart(T0);
  int64_t t = check(s, T0, playing("a", 10000, 200000));
  TEST_ASSERT_EQUAL_INT64(t + 15000, s.plan(0, true));
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::Ordinary);
}

void test_check_just_after_the_song_ends() {
  PollSchedule s;
  s.restart(T0);
  int64_t t = check(s, T0, playing("a", 190000, 200000));  // 10 s left when the answer came in
  TEST_ASSERT_EQUAL_INT64(t + REPLY_MS + 10000 + 1000, s.plan(0, true));
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::SongEnd);
}

void test_song_end_later_than_the_rhythm_waits_for_the_rhythm() {
  PollSchedule s;
  s.restart(T0);
  int64_t t = check(s, T0, playing("a", 180000, 200000));  // 20 s left: the 15 s check comes first
  TEST_ASSERT_EQUAL_INT64(t + 15000, s.plan(0, true));
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::Ordinary);
}

void test_song_still_playing_at_its_end_is_checked_twice_more_then_left() {
  PollSchedule s;
  s.restart(T0);
  check(s, T0, playing("a", 195000, 200000));
  int64_t at = s.plan(0, true);
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::SongEnd);
  check(s, at, playing("a", 200000, 200000));  // Spotify has not moved on yet
  int64_t again = s.plan(0, true);
  TEST_ASSERT_EQUAL_INT64(at + REPLY_MS + 3000, again);
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::Recheck);
  check(s, again, playing("a", 200000, 200000));
  int64_t third = s.plan(0, true);
  TEST_ASSERT_EQUAL_INT64(again + REPLY_MS + 6000, third);
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::Recheck);
  check(s, third, playing("a", 200000, 200000));
  TEST_ASSERT_EQUAL_INT64(third + 15000, s.plan(0, true));  // no more song-end checks for this song
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::Ordinary);
  int64_t t = third + 15000;
  check(s, t, playing("a", 200000, 200000));
  TEST_ASSERT_EQUAL_INT64(t + 15000, s.plan(0, true));
}

void test_seek_back_arms_the_song_end_check_again() {
  PollSchedule s;
  s.restart(T0);
  check(s, T0, playing("a", 199000, 200000));
  int64_t at = s.plan(0, true);
  check(s, at, playing("a", 200000, 200000));
  at = s.plan(0, true);
  check(s, at, playing("a", 200000, 200000));
  at = s.plan(0, true);
  check(s, at, playing("a", 200000, 200000));  // rechecks used up
  at = s.plan(0, true);
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::Ordinary);
  check(s, at, playing("a", 190000, 200000));  // moved back: 10 s left, but within the re-arm margin
  TEST_ASSERT_EQUAL_INT64(at + 15000, s.plan(0, true));
  int64_t t = at + 15000;
  check(s, t, playing("a", 5000, 200000));  // played again from the start
  t += 15000;
  check(s, t, playing("a", 190000, 200000));
  TEST_ASSERT_EQUAL_INT64(t + REPLY_MS + 11000, s.plan(0, true));
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::SongEnd);
}

void test_next_song_found_at_the_song_end_gets_no_follow_up() {
  PollSchedule s;
  s.restart(T0);
  check(s, T0, playing("a", 195000, 200000));
  int64_t at = s.plan(0, true);
  check(s, at, playing("b", 900, 240000));
  TEST_ASSERT_EQUAL_INT64(at + 15000, s.plan(0, true));
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::Ordinary);
}

void test_skip_found_by_an_ordinary_check_gets_one_follow_up() {
  PollSchedule s;
  s.restart(T0);
  int64_t t = check(s, T0, playing("a", 10000, 200000));
  t = s.plan(0, true);
  check(s, t, playing("b", 4000, 200000));  // skipped
  int64_t f = s.plan(0, true);
  TEST_ASSERT_EQUAL_INT64(t + REPLY_MS + 5000, f);
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::FollowUp);
  check(s, f, playing("b", 9000, 200000));  // no further skip
  TEST_ASSERT_EQUAL_INT64(f + 15000, s.plan(0, true));
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::Ordinary);
}

void test_a_new_song_after_a_restart_is_not_a_skip() {
  PollSchedule s;
  s.restart(T0);
  check(s, T0, playing("a", 10000, 200000));
  const int64_t w = T0 + 3600000;  // the panel wakes an hour later
  s.restart(w);
  check(s, s.plan(0, true), playing("b", 4000, 200000));
  TEST_ASSERT_EQUAL_INT64(w + 15000, s.plan(0, true));
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::Ordinary);
}

void test_chained_skips_keep_the_follow_up() {
  PollSchedule s;
  s.restart(T0);
  check(s, T0, playing("a", 10000, 200000));
  int64_t t = s.plan(0, true);
  check(s, t, playing("b", 4000, 200000));
  int64_t f = s.plan(0, true);
  check(s, f, playing("c", 1000, 200000));  // skipped again
  TEST_ASSERT_EQUAL_INT64(f + REPLY_MS + 5000, s.plan(0, true));
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::FollowUp);
}

void test_resume_or_start_gets_no_follow_up() {
  PollSchedule s;
  s.restart(T0);
  check(s, T0, paused("a"));
  int64_t t = T0 + 30000;
  check(s, t, playing("b", 1000, 200000));
  TEST_ASSERT_EQUAL_INT64(t + 15000, s.plan(0, true));
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::Ordinary);
}

void test_no_extras_when_not_allowed_and_floor_slows_the_rhythm() {
  PollSchedule s;
  s.restart(T0);
  int64_t t = check(s, T0, playing("a", 195000, 200000));
  TEST_ASSERT_EQUAL_INT64(t + 15000, s.plan(0, false));
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::Ordinary);
  TEST_ASSERT_EQUAL_INT64(t + 60000, s.plan(60000, false));
  TEST_ASSERT_EQUAL_INT64(t + 30000, s.plan(30000, false));
  // A floor below the schedule's own interval changes nothing.
  TEST_ASSERT_EQUAL_INT64(t + 15000, s.plan(5000, false));
  // Paused: the floor only ever lengthens.
  check(s, t, paused("a"));
  TEST_ASSERT_EQUAL_INT64(t + 60000, s.plan(60000, true));
  TEST_ASSERT_EQUAL_INT64(t + 30000, s.plan(20000, true));
}

void test_unknown_or_odd_song_times_give_only_the_rhythm() {
  PollSchedule s;
  s.restart(T0);
  int64_t t = check(s, T0, playing("", 1200, -1));  // an ad: no id, no length
  TEST_ASSERT_EQUAL_INT64(t + 15000, s.plan(0, true));
  t += 15000;
  check(s, t, playing("a", 210000, 200000));  // position past the end
  TEST_ASSERT_EQUAL_INT64(t + 15000, s.plan(0, true));
  t += 15000;
  check(s, t, playing("a", -1, 200000));
  TEST_ASSERT_EQUAL_INT64(t + 15000, s.plan(0, true));
  t += 15000;
  check(s, t, playing("a", 0, 0));
  TEST_ASSERT_EQUAL_INT64(t + 15000, s.plan(0, true));
}

void test_never_sooner_than_1_s_after_the_answer() {
  PollSchedule s;
  s.restart(T0);
  check(s, T0, playing("a", 200000, 200000));  // 0 s left
  TEST_ASSERT_EQUAL_INT64(T0 + REPLY_MS + 1000, s.plan(0, true));
  // A request that took longer than the interval still leaves a 1 s gap.
  PollSchedule slow;
  slow.restart(T0);
  slow.onReply(T0, T0 + 20000, playing("a", 10000, 200000));
  TEST_ASSERT_EQUAL_INT64(T0 + 21000, slow.plan(0, true));
}

void test_paused_ladder() {
  PollSchedule s;
  s.restart(T0);
  check(s, T0, paused("a"));
  TEST_ASSERT_EQUAL_INT64(T0 + 30000, s.plan(0, true));
  int64_t t = T0 + 9 * 60000;
  check(s, t, paused("a"));
  TEST_ASSERT_EQUAL_INT64(t + 30000, s.plan(0, true));
  t = T0 + 10 * 60000;
  check(s, t, paused("a"));
  TEST_ASSERT_EQUAL_INT64(t + 60000, s.plan(0, true));
  t = T0 + 5 * 3600000LL;
  check(s, t, paused("a"));
  TEST_ASSERT_EQUAL_INT64(t + 60000, s.plan(0, true));
}

void test_nothing_ladder_and_restart() {
  PollSchedule s;
  s.restart(T0);
  check(s, T0, nothing());
  TEST_ASSERT_EQUAL_INT64(T0 + 30000, s.plan(0, true));
  int64_t t = T0 + 4 * 60000;
  check(s, t, nothing());
  TEST_ASSERT_EQUAL_INT64(t + 30000, s.plan(0, true));
  t = T0 + 5 * 60000;
  check(s, t, nothing());
  TEST_ASSERT_EQUAL_INT64(t + 60000, s.plan(0, true));
  t = T0 + 29 * 60000;
  check(s, t, nothing());
  TEST_ASSERT_EQUAL_INT64(t + 60000, s.plan(0, true));
  t = T0 + 30 * 60000;
  check(s, t, nothing());
  TEST_ASSERT_EQUAL_INT64(t + 120000, s.plan(0, true));
  // The panel woke or Wi-Fi came back: a check at once, then the ladder from its first step.
  t = T0 + 8 * 3600000LL;
  s.restart(t);
  TEST_ASSERT_EQUAL_INT64(t, s.plan(0, true));
  check(s, t, nothing());
  TEST_ASSERT_EQUAL_INT64(t + 30000, s.plan(0, true));
}

void test_ladder_counts_from_the_change_of_state() {
  PollSchedule s;
  s.restart(T0);
  check(s, T0, playing("a", 10000, 200000));
  int64_t stop = T0 + 3600000;  // an hour of music, then it stops
  check(s, stop, nothing());
  TEST_ASSERT_EQUAL_INT64(stop + 30000, s.plan(0, true));
  check(s, stop + 6 * 60000, nothing());
  TEST_ASSERT_EQUAL_INT64(stop + 6 * 60000 + 60000, s.plan(0, true));
}

void test_a_late_or_unplanned_check_is_read_as_ordinary() {
  PollSchedule s;
  s.restart(T0);
  check(s, T0, playing("a", 195000, 200000));
  int64_t at = s.plan(0, true);
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::SongEnd);
  // The planned song-end check was held up (an error backoff ran in between) and went out much later.
  check(s, at + 60000, playing("a", 200000, 200000));
  // Read as an ordinary check, it does not start the re-check steps... but a song with 0 s left is still
  // checked at its end.
  int64_t next = s.plan(0, true);
  TEST_ASSERT_EQUAL_INT64(at + 60000 + REPLY_MS + 1000, next);
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::SongEnd);
}

void test_an_expected_song_end_starts_the_recheck_steps() {
  PollSchedule s;
  s.restart(T0);
  check(s, T0, playing("a", 10000, 200000));
  const int64_t at = T0 + 195000;  // nothing was planned here: the phone said when the song ends
  s.expectSongEnd(at);
  check(s, at, playing("a", 196000, 200000));  // Spotify is behind
  const int64_t again = s.plan(0, true);
  TEST_ASSERT_EQUAL_INT64(at + REPLY_MS + 3000, again);
  TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::Recheck);
  check(s, again, playing("a", 199000, 200000));
  const int64_t third = s.plan(0, true);
  TEST_ASSERT_EQUAL_INT64(again + REPLY_MS + 6000, third);
  check(s, third, playing("b", 3000, 200000));  // found: no follow-up, it was no skip
  TEST_ASSERT_EQUAL_INT64(third + 15000, s.plan(0, true));
}

void test_an_expected_song_end_checked_at_another_time_is_ordinary() {
  for (const int64_t offset : {-1000, 60000}) {  // sooner (Wi-Fi came back), or much later
    PollSchedule s;
    s.restart(T0);
    check(s, T0, playing("a", 10000, 200000));
    s.expectSongEnd(T0 + 195000);
    check(s, T0 + 195000 + offset, playing("b", 3000, 200000));
    s.plan(0, true);
    TEST_ASSERT_TRUE(s.plannedKind() == PollSchedule::Kind::FollowUp);
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_playing_checks_every_15_s_start_to_start);
  RUN_TEST(test_check_just_after_the_song_ends);
  RUN_TEST(test_song_end_later_than_the_rhythm_waits_for_the_rhythm);
  RUN_TEST(test_song_still_playing_at_its_end_is_checked_twice_more_then_left);
  RUN_TEST(test_seek_back_arms_the_song_end_check_again);
  RUN_TEST(test_next_song_found_at_the_song_end_gets_no_follow_up);
  RUN_TEST(test_skip_found_by_an_ordinary_check_gets_one_follow_up);
  RUN_TEST(test_chained_skips_keep_the_follow_up);
  RUN_TEST(test_a_new_song_after_a_restart_is_not_a_skip);
  RUN_TEST(test_resume_or_start_gets_no_follow_up);
  RUN_TEST(test_no_extras_when_not_allowed_and_floor_slows_the_rhythm);
  RUN_TEST(test_unknown_or_odd_song_times_give_only_the_rhythm);
  RUN_TEST(test_never_sooner_than_1_s_after_the_answer);
  RUN_TEST(test_paused_ladder);
  RUN_TEST(test_nothing_ladder_and_restart);
  RUN_TEST(test_ladder_counts_from_the_change_of_state);
  RUN_TEST(test_a_late_or_unplanned_check_is_read_as_ordinary);
  RUN_TEST(test_an_expected_song_end_starts_the_recheck_steps);
  RUN_TEST(test_an_expected_song_end_checked_at_another_time_is_ordinary);
  return UNITY_END();
}
