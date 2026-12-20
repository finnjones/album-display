#include <unity.h>
#include "core/wifi_signal.h"

void setUp() {}
void tearDown() {}

void test_band_edges() {
  TEST_ASSERT_EQUAL((int)SignalBand::Good, (int)bandFor(-30));
  TEST_ASSERT_EQUAL((int)SignalBand::Good, (int)bandFor(-65));
  TEST_ASSERT_EQUAL((int)SignalBand::Fair, (int)bandFor(-66));
  TEST_ASSERT_EQUAL((int)SignalBand::Fair, (int)bandFor(-75));
  TEST_ASSERT_EQUAL((int)SignalBand::Weak, (int)bandFor(-76));
  TEST_ASSERT_EQUAL((int)SignalBand::Weak, (int)bandFor(-85));
  TEST_ASSERT_EQUAL((int)SignalBand::VeryWeak, (int)bandFor(-86));
}

void test_band_names() {
  TEST_ASSERT_EQUAL_STRING("", bandName(SignalBand::None));
  TEST_ASSERT_EQUAL_STRING("good", bandName(SignalBand::Good));
  TEST_ASSERT_EQUAL_STRING("fair", bandName(SignalBand::Fair));
  TEST_ASSERT_EQUAL_STRING("weak", bandName(SignalBand::Weak));
  TEST_ASSERT_EQUAL_STRING("very_weak", bandName(SignalBand::VeryWeak));
}

void test_limit_is_20s_only_when_weak() {
  TEST_ASSERT_EQUAL_UINT32(10000, transportLimitMs(SignalBand::None));
  TEST_ASSERT_EQUAL_UINT32(10000, transportLimitMs(SignalBand::Good));
  TEST_ASSERT_EQUAL_UINT32(10000, transportLimitMs(SignalBand::Fair));
  TEST_ASSERT_EQUAL_UINT32(20000, transportLimitMs(SignalBand::Weak));
  TEST_ASSERT_EQUAL_UINT32(20000, transportLimitMs(SignalBand::VeryWeak));
}

void test_median_of_last_five() {
  SignalFilter f;
  f.add(-70); f.add(-90); f.add(-71); f.add(-72); f.add(-73);
  TEST_ASSERT_EQUAL_INT(5, (int)f.count());
  TEST_ASSERT_EQUAL_INT(-72, f.median());
  f.add(-60);  // the -70 has left: {-90,-71,-72,-73,-60} -> -72
  TEST_ASSERT_EQUAL_INT(5, (int)f.count());
  TEST_ASSERT_EQUAL_INT(-72, f.median());
}

void test_median_with_fewer_samples() {
  SignalFilter f;
  TEST_ASSERT_EQUAL_INT(0, f.median());
  f.add(-80);
  TEST_ASSERT_EQUAL_INT(-80, f.median());
  f.add(-70);
  TEST_ASSERT_EQUAL_INT(-80, f.median());  // weaker of the two middle values
  f.clear();
  f.add(-70); f.add(-80); f.add(-75);
  TEST_ASSERT_EQUAL_INT(-75, f.median());
  f.clear();
  TEST_ASSERT_EQUAL_INT(0, (int)f.count());
  TEST_ASSERT_EQUAL_INT(0, f.median());
}

void test_drop_reason_names() {
  TEST_ASSERT_EQUAL_STRING("beacon_timeout", dropReasonName(200).c_str());
  TEST_ASSERT_EQUAL_STRING("auth_expire", dropReasonName(2).c_str());
  TEST_ASSERT_EQUAL_STRING("assoc_leave", dropReasonName(8).c_str());
  TEST_ASSERT_EQUAL_STRING("4way_handshake_timeout", dropReasonName(15).c_str());
  TEST_ASSERT_EQUAL_STRING("reason_99", dropReasonName(99).c_str());
  TEST_ASSERT_EQUAL_STRING("reason_0", dropReasonName(0).c_str());
  TEST_ASSERT_EQUAL_STRING("roaming", dropReasonName(207).c_str());
  TEST_ASSERT_EQUAL_STRING("unspecified", dropReasonName(1).c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_band_edges);
  RUN_TEST(test_band_names);
  RUN_TEST(test_limit_is_20s_only_when_weak);
  RUN_TEST(test_median_of_last_five);
  RUN_TEST(test_median_with_fewer_samples);
  RUN_TEST(test_drop_reason_names);
  return UNITY_END();
}
