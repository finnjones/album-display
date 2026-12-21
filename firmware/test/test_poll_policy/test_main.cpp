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

void test_floor_from_the_last_request() {
  // Normal pace or nothing sent yet: as planned.
  TEST_ASSERT_EQUAL_INT64(1000, notBeforeFloor(1000, 900, 0));
  TEST_ASSERT_EQUAL_INT64(1000, notBeforeFloor(1000, -1, 60000));
  // One check a minute: an "at once" check 20 s after the last request waits another 40 s.
  TEST_ASSERT_EQUAL_INT64(60000 + 5000, notBeforeFloor(25000, 5000, 60000));
  // A 30 s backoff in a 60 s floor is stretched; a 120 s one is not.
  TEST_ASSERT_EQUAL_INT64(65000, notBeforeFloor(36000, 5000, 60000));
  TEST_ASSERT_EQUAL_INT64(126000, notBeforeFloor(126000, 5000, 60000));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_error_backoff);
  RUN_TEST(test_wake_cuts_backoff_only);
  RUN_TEST(test_floor_from_the_last_request);
  return UNITY_END();
}
