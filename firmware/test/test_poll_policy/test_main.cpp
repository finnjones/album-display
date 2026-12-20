#include <unity.h>
#include "core/poll_policy.h"

void setUp() {}
void tearDown() {}

void test_poll_delays() {
  TEST_ASSERT_EQUAL_UINT32(NO_POLL, nextPollDelayMs({false, PlayState::Playing, 3, 17}));
  TEST_ASSERT_EQUAL_UINT32(17000, nextPollDelayMs({true, PlayState::Playing, 3, 17}));
  TEST_ASSERT_EQUAL_UINT32(30000, nextPollDelayMs({true, PlayState::Playing, 1, 0}));
  TEST_ASSERT_EQUAL_UINT32(60000, nextPollDelayMs({true, PlayState::Playing, 2, 0}));
  TEST_ASSERT_EQUAL_UINT32(300000, nextPollDelayMs({true, PlayState::Playing, 5, 0}));
  TEST_ASSERT_EQUAL_UINT32(300000, nextPollDelayMs({true, PlayState::Playing, 255, 0}));
  TEST_ASSERT_EQUAL_UINT32(1000, nextPollDelayMs({true, PlayState::Playing, 0, 0}));
  TEST_ASSERT_EQUAL_UINT32(2000, nextPollDelayMs({true, PlayState::Paused, 0, 0}));
  TEST_ASSERT_EQUAL_UINT32(2000, nextPollDelayMs({true, PlayState::Nothing, 0, 0}));
  // A huge Retry-After saturates rather than wrapping or turning into NO_POLL.
  TEST_ASSERT_EQUAL_UINT32(NO_POLL - 1, nextPollDelayMs({true, PlayState::Playing, 0, UINT32_MAX}));
}

void test_start_to_start_delay() {
  TEST_ASSERT_EQUAL_UINT32(1000, delayAfterPollMs(1000, 0));
  TEST_ASSERT_EQUAL_UINT32(300, delayAfterPollMs(1000, 700));
  TEST_ASSERT_EQUAL_UINT32(250, delayAfterPollMs(1000, 999));
  TEST_ASSERT_EQUAL_UINT32(250, delayAfterPollMs(1000, 1000));
  TEST_ASSERT_EQUAL_UINT32(250, delayAfterPollMs(1000, 5000));
  TEST_ASSERT_EQUAL_UINT32(2000, delayAfterPollMs(2000, 0));
  TEST_ASSERT_EQUAL_UINT32(1300, delayAfterPollMs(2000, 700));
  TEST_ASSERT_EQUAL_UINT32(250, delayAfterPollMs(2000, 4000));
  TEST_ASSERT_EQUAL_UINT32(NO_POLL, delayAfterPollMs(NO_POLL, 700));
  TEST_ASSERT_EQUAL_UINT32(250, delayAfterPollMs(100, 0));  // an interval below the floor still yields
}

void test_elapsed_only_shortens_the_steady_interval() {
  TEST_ASSERT_EQUAL_UINT32(300, nextPollDelayAfterMs({true, PlayState::Playing, 0, 0}, 700));
  TEST_ASSERT_EQUAL_UINT32(1300, nextPollDelayAfterMs({true, PlayState::Nothing, 0, 0}, 700));
  TEST_ASSERT_EQUAL_UINT32(250, nextPollDelayAfterMs({true, PlayState::Paused, 0, 0}, 9000));
  // Error backoff and Retry-After are waits, not intervals: elapsed time must not shorten them.
  TEST_ASSERT_EQUAL_UINT32(30000, nextPollDelayAfterMs({true, PlayState::Playing, 1, 0}, 700));
  TEST_ASSERT_EQUAL_UINT32(60000, nextPollDelayAfterMs({true, PlayState::Playing, 2, 0}, 29000));
  TEST_ASSERT_EQUAL_UINT32(300000, nextPollDelayAfterMs({true, PlayState::Playing, 9, 0}, 299000));
  TEST_ASSERT_EQUAL_UINT32(17000, nextPollDelayAfterMs({true, PlayState::Playing, 0, 17}, 16000));
  TEST_ASSERT_EQUAL_UINT32(17000, nextPollDelayAfterMs({true, PlayState::Playing, 3, 17}, 16000));
  TEST_ASSERT_EQUAL_UINT32(NO_POLL, nextPollDelayAfterMs({false, PlayState::Playing, 0, 0}, 700));
}

void test_wake_cuts_backoff_only() {
  TEST_ASSERT_TRUE(wakeCutsWait(1, false));
  TEST_ASSERT_FALSE(wakeCutsWait(0, false));
  TEST_ASSERT_FALSE(wakeCutsWait(3, true));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_poll_delays);
  RUN_TEST(test_start_to_start_delay);
  RUN_TEST(test_elapsed_only_shortens_the_steady_interval);
  RUN_TEST(test_wake_cuts_backoff_only);
  return UNITY_END();
}
