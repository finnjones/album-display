#include <unity.h>
#include <string>
#include "core/cover_recency.h"

void setUp() {}
void tearDown() {}

constexpr int64_t MIN = 60000;
constexpr int64_t T = 1796264799595LL;  // 2026-12-03T02:26:39.595Z

void test_parses_spotify_times() {
  TEST_ASSERT_EQUAL_INT64(T, parseUtcMs("2026-12-03T02:26:39.595Z"));
  TEST_ASSERT_EQUAL_INT64(946684800000LL, parseUtcMs("2000-01-01T00:00:00Z"));
  TEST_ASSERT_EQUAL_INT64(1709208000000LL, parseUtcMs("2024-02-29T12:00:00Z"));
  TEST_ASSERT_EQUAL_INT64(4107542400000LL, parseUtcMs("2100-03-01T00:00:00Z"));
  TEST_ASSERT_EQUAL_INT64(946684800500LL, parseUtcMs("2000-01-01T00:00:00.5Z"));
  TEST_ASSERT_EQUAL_INT64(946684800123LL, parseUtcMs("2000-01-01T00:00:00.123456Z"));
}

void test_rejects_other_text() {
  for (const char* s : {"", "garbage", "2026-12-03", "2026-12-03T02:26:39", "2026-13-03T02:26:39Z",
                        "2026-12-32T02:26:39Z", "2026-12-03T24:00:00Z", "2026-12-03T02:26:39+01:00",
                        "2026-12-03T02:26:39.Z", "2026-12-03T02:26:39Zx"}) {
    TEST_ASSERT_EQUAL_INT64_MESSAGE(0, parseUtcMs(s), s);
  }
}

void test_anything_may_replace_no_cover() {
  CoverRecency r;
  TEST_ASSERT_TRUE(r.recentMayReplace(T));
  TEST_ASSERT_TRUE(r.recentMayReplace(0));
}

void test_only_a_later_album_replaces_the_cover() {
  CoverRecency r;
  r.shown("B", 0);
  r.seenPlaying(T, 0);
  TEST_ASSERT_FALSE(r.recentMayReplace(T - 5 * MIN));  // finished before B was last seen playing
  TEST_ASSERT_FALSE(r.recentMayReplace(T + RECENT_MARGIN_MS));  // logged as B started: A's last track
  TEST_ASSERT_TRUE(r.recentMayReplace(T + RECENT_MARGIN_MS + 1));  // played after: while the display could not see
}

void test_a_cover_with_no_known_time_is_kept() {
  CoverRecency r;
  r.shown("B", 0);
  TEST_ASSERT_FALSE(r.recentMayReplace(T));
}

void test_an_answer_with_no_time_does_not_replace() {
  CoverRecency r;
  r.shown("B", T);
  TEST_ASSERT_FALSE(r.recentMayReplace(0));
}

void test_a_cover_from_the_history_counts_from_when_it_was_played() {
  CoverRecency r;
  r.shown("A", T);
  TEST_ASSERT_FALSE(r.recentMayReplace(T - 1));
  TEST_ASSERT_TRUE(r.recentMayReplace(T + RECENT_MARGIN_MS + 1));
}

// Spotify's own time counts when the clock is not set yet, and the later of the two wins.
void test_seen_playing_takes_the_latest_time() {
  CoverRecency r;
  r.shown("B", 0);
  r.seenPlaying(0, T);
  TEST_ASSERT_EQUAL_INT64(T, r.seenAt());
  r.seenPlaying(T + MIN, T);
  TEST_ASSERT_EQUAL_INT64(T + MIN, r.seenAt());
  r.seenPlaying(T, T + 2 * MIN);
  TEST_ASSERT_EQUAL_INT64(T + 2 * MIN, r.seenAt());
  r.seenPlaying(T, T);  // never goes back
  TEST_ASSERT_EQUAL_INT64(T + 2 * MIN, r.seenAt());
  r.seenPlaying(0, 0);
  TEST_ASSERT_EQUAL_INT64(T + 2 * MIN, r.seenAt());
}

void test_a_new_cover_starts_from_its_own_time() {
  CoverRecency r;
  r.shown("B", 0);
  r.seenPlaying(T + 10 * MIN, 0);
  r.shown("C", T);
  TEST_ASSERT_EQUAL_INT64(T, r.seenAt());
}

void test_storing_on_a_new_cover_and_every_10_minutes() {
  CoverRecency r;
  r.shown("B", 0);
  TEST_ASSERT_FALSE(r.storeDue());  // nothing known to store
  r.seenPlaying(T, 0);
  TEST_ASSERT_TRUE(r.storeDue());
  TEST_ASSERT_EQUAL_STRING("B 1796264799595", r.storedForm().c_str());
  r.stored();
  TEST_ASSERT_FALSE(r.storeDue());
  r.seenPlaying(T + 10 * MIN - 1, 0);
  TEST_ASSERT_FALSE(r.storeDue());
  r.seenPlaying(T + 10 * MIN, 0);
  TEST_ASSERT_TRUE(r.storeDue());
  r.stored();
  r.shown("C", T + 10 * MIN);
  TEST_ASSERT_TRUE(r.storeDue());  // same time, new cover
}

void test_restores_the_stored_time_for_the_same_cover_only() {
  CoverRecency r;
  r.restore("B", "B 1796264799595");
  TEST_ASSERT_EQUAL_INT64(T, r.seenAt());
  TEST_ASSERT_FALSE(r.storeDue());
  TEST_ASSERT_FALSE(r.recentMayReplace(T - 1));

  CoverRecency other;
  other.restore("C", "B 1796264799595");
  TEST_ASSERT_EQUAL_INT64(0, other.seenAt());
  TEST_ASSERT_FALSE(other.recentMayReplace(T));

  for (const char* bad : {"", "B", "B x", "B 12x", "B -5", "B  1796264799595"}) {
    CoverRecency b;
    b.restore("B", bad);
    TEST_ASSERT_EQUAL_INT64_MESSAGE(0, b.seenAt(), bad);
  }
}

// A redraw from flash (after a pattern) must not lose a later time only this run has seen.
void test_restoring_the_cover_already_shown_keeps_the_later_time() {
  CoverRecency r;
  r.shown("B", 0);
  r.seenPlaying(T + 5 * MIN, 0);
  r.restore("B", "B 1796264799595");
  TEST_ASSERT_EQUAL_INT64(T + 5 * MIN, r.seenAt());
}

void test_no_saved_cover_clears_it() {
  CoverRecency r;
  r.shown("B", T);
  r.restore("", "B 1796264799595");
  TEST_ASSERT_TRUE(r.recentMayReplace(0));
  TEST_ASSERT_FALSE(r.storeDue());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_parses_spotify_times);
  RUN_TEST(test_rejects_other_text);
  RUN_TEST(test_anything_may_replace_no_cover);
  RUN_TEST(test_only_a_later_album_replaces_the_cover);
  RUN_TEST(test_a_cover_with_no_known_time_is_kept);
  RUN_TEST(test_an_answer_with_no_time_does_not_replace);
  RUN_TEST(test_a_cover_from_the_history_counts_from_when_it_was_played);
  RUN_TEST(test_seen_playing_takes_the_latest_time);
  RUN_TEST(test_a_new_cover_starts_from_its_own_time);
  RUN_TEST(test_storing_on_a_new_cover_and_every_10_minutes);
  RUN_TEST(test_restores_the_stored_time_for_the_same_cover_only);
  RUN_TEST(test_restoring_the_cover_already_shown_keeps_the_later_time);
  RUN_TEST(test_no_saved_cover_clears_it);
  return UNITY_END();
}
