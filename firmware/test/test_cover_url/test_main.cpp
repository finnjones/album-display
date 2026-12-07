#include <unity.h>
#include <string>
#include "core/cover_url.h"

void setUp() {}
void tearDown() {}

void test_scdn_https_becomes_http() {
  TEST_ASSERT_EQUAL_STRING("http://i.scdn.co/image/ab67616d00004851deadbeef",
                           plainCoverUrl("https://i.scdn.co/image/ab67616d00004851deadbeef").c_str());
}

void test_other_hosts_are_not_downgraded() {
  TEST_ASSERT_TRUE(plainCoverUrl("https://mosaic.scdn.co/64/abc").empty());
  TEST_ASSERT_TRUE(plainCoverUrl("https://i.scdn.co.evil.example/image/x").empty());
  TEST_ASSERT_TRUE(plainCoverUrl("https://evil.example/i.scdn.co/image/x").empty());
  TEST_ASSERT_TRUE(plainCoverUrl("https://evil.example/https://i.scdn.co/image/x").empty());
  TEST_ASSERT_TRUE(plainCoverUrl("https://xi.scdn.co/image/x").empty());
}

void test_only_https_input_is_converted() {
  TEST_ASSERT_TRUE(plainCoverUrl("http://i.scdn.co/image/x").empty());
  TEST_ASSERT_TRUE(plainCoverUrl("").empty());
  TEST_ASSERT_TRUE(plainCoverUrl("i.scdn.co/image/x").empty());
  TEST_ASSERT_TRUE(plainCoverUrl("https://i.scdn.co").empty());
}

void test_uppercase_host_is_refused() {
  TEST_ASSERT_TRUE(plainCoverUrl("https://I.SCDN.CO/image/x").empty());
  TEST_ASSERT_TRUE(plainCoverUrl("HTTPS://i.scdn.co/image/x").empty());
}

void test_port_or_userinfo_is_refused() {
  TEST_ASSERT_TRUE(plainCoverUrl("https://i.scdn.co:443/image/x").empty());
  TEST_ASSERT_TRUE(plainCoverUrl("https://i.scdn.co:8080/image/x").empty());
  TEST_ASSERT_TRUE(plainCoverUrl("https://i.scdn.co@evil.example/image/x").empty());
  TEST_ASSERT_TRUE(plainCoverUrl("https://user:pw@i.scdn.co/image/x").empty());
  TEST_ASSERT_TRUE(plainCoverUrl("https://i.scdn.co/image/x@evil.example").empty());
  TEST_ASSERT_TRUE(plainCoverUrl("https://i.scdn.co/\@evil.example").empty());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_scdn_https_becomes_http);
  RUN_TEST(test_other_hosts_are_not_downgraded);
  RUN_TEST(test_only_https_input_is_converted);
  RUN_TEST(test_uppercase_host_is_refused);
  RUN_TEST(test_port_or_userinfo_is_refused);
  return UNITY_END();
}
