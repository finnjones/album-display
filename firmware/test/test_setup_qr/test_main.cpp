#include <unity.h>

#include "core/setup_qr.h"

void setUp() {}
void tearDown() {}

void test_payload_format() {
  TEST_ASSERT_EQUAL_STRING("AD1;4254;code1234;pass567890",
                           setup_qr::payload("AlbumDisplay-4254", "code1234", "pass567890").c_str());
}

void test_payload_rejects_separator() {
  TEST_ASSERT_EQUAL_STRING("", setup_qr::payload("AlbumDisplay-4254", "co;de", "pw").c_str());
}

void test_payload_rejects_empty() {
  TEST_ASSERT_EQUAL_STRING("", setup_qr::payload("AlbumDisplay-4254", "code", "").c_str());
  TEST_ASSERT_EQUAL_STRING("", setup_qr::payload("AlbumDisplay-4254", "", "pw").c_str());
  TEST_ASSERT_EQUAL_STRING("", setup_qr::payload("", "code", "pw").c_str());
}

void test_payload_rejects_bad_name() {
  TEST_ASSERT_EQUAL_STRING("", setup_qr::payload("Other-4254", "code", "pw").c_str());
  TEST_ASSERT_EQUAL_STRING("", setup_qr::payload("AlbumDisplay-42545", "code", "pw").c_str());
  TEST_ASSERT_EQUAL_STRING("", setup_qr::payload("AlbumDisplay-425", "code", "pw").c_str());
}

static void expectLayout(int n, int scale, int origin, int quietStart, int quietSide) {
  setup_qr::Layout l = setup_qr::layout(n);
  TEST_ASSERT_EQUAL_INT(scale, l.scale);
  TEST_ASSERT_EQUAL_INT(origin, l.origin);
  TEST_ASSERT_EQUAL_INT(quietStart, l.quietStart);
  TEST_ASSERT_EQUAL_INT(quietSide, l.quietSide);
}

void test_layout_values() {
  expectLayout(25, 2, 7, 0, 64);
  expectLayout(21, 2, 11, 3, 58);
  expectLayout(29, 1, 17, 13, 37);
  expectLayout(57, 1, 3, 0, 64);
}

void test_lit_regions() {
  uint8_t bits[setup_qr::BITS_BYTES] = {0};
  setup_qr::setDark(bits, 21, 0, 0);
  setup_qr::Layout l = setup_qr::layout(21);
  TEST_ASSERT_FALSE(setup_qr::lit(l, bits, 21, 0, 0));
  TEST_ASSERT_TRUE(setup_qr::lit(l, bits, 21, 5, 5));
  TEST_ASSERT_FALSE(setup_qr::lit(l, bits, 21, 11, 11));
  TEST_ASSERT_FALSE(setup_qr::lit(l, bits, 21, 12, 12));
  TEST_ASSERT_TRUE(setup_qr::lit(l, bits, 21, 13, 11));
  TEST_ASSERT_TRUE(setup_qr::lit(l, bits, 21, 60, 60));
  TEST_ASSERT_FALSE(setup_qr::lit(l, bits, 21, 61, 61));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_payload_format);
  RUN_TEST(test_payload_rejects_separator);
  RUN_TEST(test_payload_rejects_empty);
  RUN_TEST(test_payload_rejects_bad_name);
  RUN_TEST(test_layout_values);
  RUN_TEST(test_lit_regions);
  return UNITY_END();
}
