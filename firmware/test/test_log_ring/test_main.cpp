#include <unity.h>
#include <string>
#include "core/log_ring.h"

void setUp() {}
void tearDown() {}

static std::string drain(const LogRing& r) {
  uint32_t pos = 0;
  std::string out;
  char buf[7];  // small chunks on purpose
  size_t n;
  while ((n = r.read(pos, buf, sizeof buf)) > 0) out.append(buf, n);
  return out;
}

void test_line_prefix() {
  char s[256];
  LogRing r(s, sizeof s);
  r.write(123456, "hello\r\n", 7);
  r.write(7, "a", 1);
  r.write(8, "b\n", 2);  // same line: no second prefix
  r.write(9, "c\n", 2);
  TEST_ASSERT_EQUAL_STRING("[123456] hello\n[7] ab\n[9] c\n", drain(r).c_str());
}

void test_no_prefix_without_bytes() {
  char s[64];
  LogRing r(s, sizeof s);
  r.write(5, "", 0);
  TEST_ASSERT_EQUAL_UINT32(0, r.size());
}

void test_wrap_keeps_newest_oldest_first() {
  char s[16];
  LogRing r(s, sizeof s);
  for (int i = 0; i < 10; i++) r.write(1, "xy\n", 3);  // "[1] xy\n" = 7 B each, 70 B into 16
  std::string got = drain(r);
  TEST_ASSERT_EQUAL_UINT32(16, got.size());
  TEST_ASSERT_EQUAL_UINT32(16, r.size());
  std::string all;
  for (int i = 0; i < 10; i++) all += "[1] xy\n";
  TEST_ASSERT_EQUAL_STRING(all.substr(all.size() - 16).c_str(), got.c_str());
}

void test_overtaken_reader_skips_to_oldest() {
  char s[8];
  LogRing r(s, sizeof s);
  r.write(0, "abc", 3);  // "[0] abc" = 7 B
  uint32_t pos = 0;
  char b[2];
  TEST_ASSERT_EQUAL_UINT32(2, r.read(pos, b, 2));
  r.write(0, "defghijkl", 9);  // overwrites what the reader had not read
  char c[16];
  size_t n = r.read(pos, c, sizeof c);
  TEST_ASSERT_EQUAL_UINT32(8, n);
  TEST_ASSERT_EQUAL_STRING_LEN("efghijkl", c, 8);
}

void test_clear_empties_and_restarts_prefix() {
  char s[64];
  LogRing r(s, sizeof s);
  r.write(1, "one\ntw", 6);
  uint32_t pos = 0;
  char b[64];
  r.read(pos, b, sizeof b);
  r.clear();
  TEST_ASSERT_EQUAL_UINT32(0, r.size());
  TEST_ASSERT_EQUAL_STRING("", drain(r).c_str());
  TEST_ASSERT_EQUAL_UINT32(0, r.read(pos, b, sizeof b));  // an open reader sees nothing, no crash
  r.write(2, "x\n", 2);
  TEST_ASSERT_EQUAL_STRING("[2] x\n", drain(r).c_str());
  pos = 0;  // a stale reader position resumes at the oldest byte
  TEST_ASSERT_EQUAL_UINT32(6, r.read(pos, b, sizeof b));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_line_prefix);
  RUN_TEST(test_no_prefix_without_bytes);
  RUN_TEST(test_wrap_keeps_newest_oldest_first);
  RUN_TEST(test_overtaken_reader_skips_to_oldest);
  RUN_TEST(test_clear_empties_and_restarts_prefix);
  return UNITY_END();
}
