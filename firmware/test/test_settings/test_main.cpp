#include <unity.h>
#include <cstring>
#include <string>
#include "core/settings.h"

void setUp() {}
void tearDown() {}

static const char* GOOD =
    "{\"brightness\":60,\"tz\":\"UTC0\",\"schedule\":{\"enabled\":true,"
    "\"everyday\":{\"off\":\"22:30\",\"on\":\"07:00\"},\"weekend\":null}}";

static std::string withEveryday(const char* off, const char* on) {
  return std::string("{\"brightness\":60,\"tz\":\"UTC0\",\"schedule\":{\"enabled\":true,\"everyday\":{\"off\":\"") +
         off + "\",\"on\":\"" + on + "\"},\"weekend\":null}}";
}

static void assertUntouched(const Settings& s) {
  TEST_ASSERT_EQUAL_UINT8(77, s.brightness);
  TEST_ASSERT_EQUAL_STRING("Sentinel1", s.tz.c_str());
  TEST_ASSERT_FALSE(s.schedule.enabled);
}

static Settings sentinel() {
  Settings s = defaultSettings();
  s.brightness = 77;
  s.tz = "Sentinel1";
  s.schedule.enabled = false;
  return s;
}

void test_round_trip_defaults() {
  Settings d = defaultSettings();
  Settings out = sentinel();
  std::string err;
  TEST_ASSERT_TRUE(settingsFromJson(settingsToJson(d), out, err));
  TEST_ASSERT_EQUAL_UINT8(d.brightness, out.brightness);
  TEST_ASSERT_EQUAL_STRING(d.tz.c_str(), out.tz.c_str());
  TEST_ASSERT_EQUAL(d.schedule.enabled, out.schedule.enabled);
  TEST_ASSERT_EQUAL(d.schedule.everyday.set, out.schedule.everyday.set);
  TEST_ASSERT_EQUAL_UINT8(d.schedule.everyday.off.h, out.schedule.everyday.off.h);
  TEST_ASSERT_EQUAL_UINT8(d.schedule.everyday.off.m, out.schedule.everyday.off.m);
  TEST_ASSERT_EQUAL_UINT8(d.schedule.everyday.on.h, out.schedule.everyday.on.h);
  TEST_ASSERT_EQUAL_UINT8(d.schedule.everyday.on.m, out.schedule.everyday.on.m);
  TEST_ASSERT_EQUAL(d.schedule.weekend.set, out.schedule.weekend.set);
  TEST_ASSERT_EQUAL_STRING(
      "{\"brightness\":60,\"tz\":\"UTC0\",\"schedule\":{\"enabled\":true,"
      "\"everyday\":{\"off\":\"22:30\",\"on\":\"07:00\"},\"weekend\":null}}",
      settingsToJson(d).c_str());
}

void test_round_trip_with_weekend() {
  Settings d = defaultSettings();
  d.schedule.weekend = {true, {23, 30}, {9, 5}};
  Settings out = sentinel();
  std::string err;
  TEST_ASSERT_TRUE(settingsFromJson(settingsToJson(d), out, err));
  TEST_ASSERT_TRUE(out.schedule.weekend.set);
  TEST_ASSERT_EQUAL_UINT8(23, out.schedule.weekend.off.h);
  TEST_ASSERT_EQUAL_UINT8(5, out.schedule.weekend.on.m);
}

void test_rejects_brightness_over_100() {
  Settings out = sentinel();
  std::string err;
  std::string j = GOOD;
  j.replace(j.find("60"), 2, "150");
  TEST_ASSERT_FALSE(settingsFromJson(j, out, err));
  TEST_ASSERT_NOT_NULL(strstr(err.c_str(), "brightness"));
  assertUntouched(out);
}

void test_rejects_invalid_pair() {
  Settings out = sentinel();
  std::string err;
  TEST_ASSERT_FALSE(settingsFromJson(withEveryday("07:00", "13:00"), out, err));
  TEST_ASSERT_NOT_NULL(strstr(err.c_str(), "schedule"));
  assertUntouched(out);
}

void test_rejects_bad_time_string() {
  Settings out = sentinel();
  std::string err;
  TEST_ASSERT_FALSE(settingsFromJson(withEveryday("25:00", "07:00"), out, err));
  TEST_ASSERT_FALSE(settingsFromJson(withEveryday("7:5", "07:00"), out, err));
  TEST_ASSERT_FALSE(settingsFromJson(withEveryday("", "07:00"), out, err));
  TEST_ASSERT_FALSE(settingsFromJson(withEveryday("22:30", "07:60"), out, err));
  assertUntouched(out);
}

void test_rejects_bad_tz() {
  Settings out = sentinel();
  std::string err;
  auto withTz = [](const std::string& tz) {
    return "{\"brightness\":60,\"tz\":\"" + tz +
           "\",\"schedule\":{\"enabled\":true,\"everyday\":{\"off\":\"22:30\",\"on\":\"07:00\"},\"weekend\":null}}";
  };
  TEST_ASSERT_FALSE(settingsFromJson(withTz(""), out, err));
  TEST_ASSERT_NOT_NULL(strstr(err.c_str(), "tz"));
  TEST_ASSERT_FALSE(settingsFromJson(withTz(std::string(65, 'A')), out, err));
  TEST_ASSERT_FALSE(settingsFromJson(withTz("UTC 0"), out, err));
  TEST_ASSERT_TRUE(settingsFromJson(withTz(std::string(64, 'A')), out, err));
}

void test_weekend_null_means_unset() {
  Settings out = sentinel();
  out.schedule.weekend = {true, {23, 0}, {9, 0}};
  std::string err;
  TEST_ASSERT_TRUE(settingsFromJson(GOOD, out, err));
  TEST_ASSERT_FALSE(out.schedule.weekend.set);
  TEST_ASSERT_TRUE(out.schedule.everyday.set);
}

void test_rejects_missing_fields_and_garbage() {
  Settings out = sentinel();
  std::string err;
  TEST_ASSERT_FALSE(settingsFromJson("not json", out, err));
  TEST_ASSERT_FALSE(settingsFromJson("{\"brightness\":60,\"tz\":\"UTC0\"}", out, err));
  TEST_ASSERT_FALSE(settingsFromJson(
      "{\"brightness\":60,\"tz\":\"UTC0\",\"schedule\":{\"enabled\":true,"
      "\"everyday\":{\"off\":\"22:30\",\"on\":\"07:00\"}}}", out, err));  // weekend missing
  TEST_ASSERT_FALSE(settingsFromJson(
      "{\"brightness\":60,\"tz\":\"UTC0\",\"schedule\":{\"enabled\":true,"
      "\"everyday\":{\"off\":\"22:30\",\"on\":\"07:00\"},\"weekend\":{\"off\":\"23:00\"}}}", out, err));
  assertUntouched(out);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_round_trip_defaults);
  RUN_TEST(test_round_trip_with_weekend);
  RUN_TEST(test_rejects_brightness_over_100);
  RUN_TEST(test_rejects_invalid_pair);
  RUN_TEST(test_rejects_bad_time_string);
  RUN_TEST(test_rejects_bad_tz);
  RUN_TEST(test_weekend_null_means_unset);
  RUN_TEST(test_rejects_missing_fields_and_garbage);
  return UNITY_END();
}
