#include <unity.h>
#include "core/poll_policy.h"

void setUp() {}
void tearDown() {}

void test_error_backoff() {
  TEST_ASSERT_EQUAL_UINT32(30000, errorBackoffMs(0));  // never called with 0; still a sane wait
  TEST_ASSERT_EQUAL_UINT32(30000, errorBackoffMs(1));
  TEST_ASSERT_EQUAL_UINT32(60000, errorBackoffMs(2));
  TEST_ASSERT_EQUAL_UINT32(120000, errorBackoffMs(3));
  TEST_ASSERT_EQUAL_UINT32(240000, errorBackoffMs(4));
  TEST_ASSERT_EQUAL_UINT32(300000, errorBackoffMs(5));
  TEST_ASSERT_EQUAL_UINT32(300000, errorBackoffMs(255));
}

void test_wake_cuts_backoff_only() {
  TEST_ASSERT_TRUE(wakeCutsWait(1));
  TEST_ASSERT_TRUE(wakeCutsWait(9));
  TEST_ASSERT_FALSE(wakeCutsWait(0));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_error_backoff);
  RUN_TEST(test_wake_cuts_backoff_only);
  return UNITY_END();
}
