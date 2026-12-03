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
  TEST_ASSERT_EQUAL_UINT32(5000, nextPollDelayMs({true, PlayState::Playing, 0, 0}));
  TEST_ASSERT_EQUAL_UINT32(30000, nextPollDelayMs({true, PlayState::Paused, 0, 0}));
  TEST_ASSERT_EQUAL_UINT32(30000, nextPollDelayMs({true, PlayState::Nothing, 0, 0}));
  // A huge Retry-After saturates rather than wrapping or turning into NO_POLL.
  TEST_ASSERT_EQUAL_UINT32(NO_POLL - 1, nextPollDelayMs({true, PlayState::Playing, 0, UINT32_MAX}));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_poll_delays);
  return UNITY_END();
}
