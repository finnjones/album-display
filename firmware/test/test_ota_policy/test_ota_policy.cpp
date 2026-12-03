#include <unity.h>
#include "core/ota_policy.h"

void setUp() {}
void tearDown() {}

static int A(OtaAction a) { return static_cast<int>(a); }

void test_not_pending_never_acts() {
  TEST_ASSERT_EQUAL(A(OtaAction::None), A(otaDecide(false, false, 0)));
  TEST_ASSERT_EQUAL(A(OtaAction::None), A(otaDecide(false, true, 5000)));
  TEST_ASSERT_EQUAL(A(OtaAction::None), A(otaDecide(false, false, 500000)));
}

void test_pending_ready_marks_valid() {
  TEST_ASSERT_EQUAL(A(OtaAction::MarkValid), A(otaDecide(true, true, 0)));
  TEST_ASSERT_EQUAL(A(OtaAction::MarkValid), A(otaDecide(true, true, 119999)));
}

void test_pending_ready_late_still_marks_valid_not_rollback() {
  TEST_ASSERT_EQUAL(A(OtaAction::MarkValid), A(otaDecide(true, true, 120000)));
  TEST_ASSERT_EQUAL(A(OtaAction::MarkValid), A(otaDecide(true, true, 900000)));
}

void test_pending_not_ready_waits_then_rolls_back_at_120s() {
  TEST_ASSERT_EQUAL(A(OtaAction::None), A(otaDecide(true, false, 0)));
  TEST_ASSERT_EQUAL(A(OtaAction::None), A(otaDecide(true, false, 119999)));
  TEST_ASSERT_EQUAL(A(OtaAction::Rollback), A(otaDecide(true, false, 120000)));
  TEST_ASSERT_EQUAL(A(OtaAction::Rollback), A(otaDecide(true, false, 4000000000u)));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_not_pending_never_acts);
  RUN_TEST(test_pending_ready_marks_valid);
  RUN_TEST(test_pending_ready_late_still_marks_valid_not_rollback);
  RUN_TEST(test_pending_not_ready_waits_then_rolls_back_at_120s);
  return UNITY_END();
}
