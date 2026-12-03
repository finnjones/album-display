#include <unity.h>
#include "core/brightness.h"

void test_brightness_never_exceeds_ceiling() {
  TEST_ASSERT_EQUAL_UINT8(127, panelBrightness8(100));  // floor(255*50/100)
  TEST_ASSERT_EQUAL_UINT8(63, panelBrightness8(50));
  TEST_ASSERT_EQUAL_UINT8(0, panelBrightness8(0));
  TEST_ASSERT_EQUAL_UINT8(127, panelBrightness8(250)); // clamped
}

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  UNITY_BEGIN();
  RUN_TEST(test_brightness_never_exceeds_ceiling);
  return UNITY_END();
}
