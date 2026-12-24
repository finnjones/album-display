#include <unity.h>

#include "core/idle_watch.h"

void setUp() {}
void tearDown() {}

constexpr uint32_t WAIT = 5 * 60000;

static void test_quiet_since_the_start() {
  IdleWatch w;
  w.update(1000, false);
  TEST_ASSERT_FALSE(w.idle(WAIT - 1, WAIT));
  TEST_ASSERT_TRUE(w.idle(WAIT, WAIT));
}

static void test_never_idle_while_playing() {
  IdleWatch w;
  w.update(1000, true);
  TEST_ASSERT_FALSE(w.idle(1000, WAIT));
  TEST_ASSERT_FALSE(w.idle(1000 + 100 * (int64_t)WAIT, WAIT));
}

static void test_the_wait_counts_from_the_end_of_playing() {
  IdleWatch w;
  w.update(1000, true);
  w.update(900000, true);
  w.update(1000000, false);
  w.update(1000100, false);  // further quiet updates do not move it
  TEST_ASSERT_FALSE(w.idle(1000000 + WAIT - 1, WAIT));
  TEST_ASSERT_TRUE(w.idle(1000000 + WAIT, WAIT));
}

static void test_playing_ends_idle_at_once_and_restarts_the_wait() {
  IdleWatch w;
  const int64_t t = 10 * (int64_t)WAIT;
  TEST_ASSERT_TRUE(w.idle(t, WAIT));
  w.update(t, true);
  TEST_ASSERT_FALSE(w.idle(t, WAIT));
  w.update(t + 5000, false);  // Spotify was behind for one answer: no clock straight back
  TEST_ASSERT_FALSE(w.idle(t + 5000, WAIT));
}

static void test_a_new_wait_applies_at_once() {
  IdleWatch w;
  w.update(0, true);
  w.update(1000, false);
  TEST_ASSERT_FALSE(w.idle(1000 + 2 * 60000, WAIT));
  TEST_ASSERT_TRUE(w.idle(1000 + 2 * 60000, 60000));
}

// A Spotify check is running: nobody could redraw the cover, so an idle display stays idle until it is over.
static void test_idle_holds_while_a_check_runs() {
  IdleWatch w;
  const int64_t t = 10 * (int64_t)WAIT;
  TEST_ASSERT_TRUE(w.idle(t, WAIT, true));
  w.update(t + 100, true);
  TEST_ASSERT_TRUE(w.idle(t + 100, WAIT, true));
  TEST_ASSERT_TRUE(w.idle(t + 900, WAIT, true));
  TEST_ASSERT_FALSE(w.idle(t + 1000, WAIT, false));
  TEST_ASSERT_FALSE(w.idle(t + 1100, WAIT, true));  // the next check does not bring it back
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_quiet_since_the_start);
  RUN_TEST(test_never_idle_while_playing);
  RUN_TEST(test_the_wait_counts_from_the_end_of_playing);
  RUN_TEST(test_playing_ends_idle_at_once_and_restarts_the_wait);
  RUN_TEST(test_a_new_wait_applies_at_once);
  RUN_TEST(test_idle_holds_while_a_check_runs);
  return UNITY_END();
}
