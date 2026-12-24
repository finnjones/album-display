#include <unity.h>
#include <cstring>
#include <string>
#include "core/settings.h"
#include "core/clock_face.h"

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
      "\"everyday\":{\"off\":\"22:30\",\"on\":\"07:00\"},\"weekend\":null},"
      "\"clock\":{\"enabled\":false,\"brightness\":8,\"face\":\"flip\",\"hour24\":false,\"idle\":{\"enabled\":false,\"minutes\":5}}}",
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

static const char* RELEASE_11 =
    "{\"brightness\":60,\"tz\":\"UTC0\",\"schedule\":{\"enabled\":true,"
    "\"everyday\":{\"off\":\"22:30\",\"on\":\"07:00\"},\"weekend\":null}";

static const char* CLOCK_ERROR = "clock needs enabled, brightness 1-100, a known face and hour24; idle needs enabled and minutes 1-240";

static Settings clockSentinel() {
  Settings s = sentinel();
  s.clock = {true, 30, ClockFace::Tape, true, true, 30};
  return s;
}

static void assertClockSentinel(const Settings& s) {
  TEST_ASSERT_TRUE(s.clock.enabled);
  TEST_ASSERT_EQUAL_UINT8(30, s.clock.brightness);
  TEST_ASSERT_EQUAL(static_cast<int>(ClockFace::Tape), static_cast<int>(s.clock.face));
  TEST_ASSERT_TRUE(s.clock.hour24);
  TEST_ASSERT_TRUE(s.clock.idleEnabled);
  TEST_ASSERT_EQUAL_UINT8(30, s.clock.idleMinutes);
}

void test_clock_defaults_round_trip() {
  const std::string json = settingsToJson(defaultSettings());
  TEST_ASSERT_NOT_EQUAL(std::string::npos,
                        json.find("\"clock\":{\"enabled\":false,\"brightness\":8,\"face\":\"flip\",\"hour24\":false,"
                                  "\"idle\":{\"enabled\":false,\"minutes\":5}}"));
  Settings out = clockSentinel();
  std::string err;
  TEST_ASSERT_TRUE(settingsFromJson(json, out, err));
  TEST_ASSERT_FALSE(out.clock.enabled);
  TEST_ASSERT_EQUAL_UINT8(8, out.clock.brightness);
  TEST_ASSERT_EQUAL(static_cast<int>(ClockFace::Flip), static_cast<int>(out.clock.face));
  TEST_ASSERT_FALSE(out.clock.hour24);
  TEST_ASSERT_FALSE(out.clock.idleEnabled);
  TEST_ASSERT_EQUAL_UINT8(5, out.clock.idleMinutes);
}

void test_clock_round_trip_values() {
  Settings d = defaultSettings();
  d.clock = {true, 30, ClockFace::Sunset, true};
  Settings out = sentinel();
  std::string err;
  TEST_ASSERT_TRUE(settingsFromJson(settingsToJson(d), out, err));
  TEST_ASSERT_TRUE(out.clock.enabled);
  TEST_ASSERT_EQUAL_UINT8(30, out.clock.brightness);
  TEST_ASSERT_EQUAL(static_cast<int>(ClockFace::Sunset), static_cast<int>(out.clock.face));
  TEST_ASSERT_TRUE(out.clock.hour24);
}

static const char* CLOCK_FOUR = "{\"enabled\":false,\"brightness\":9,\"face\":\"flip\",\"hour24\":false";

void test_idle_round_trip_and_limits() {
  for (int minutes : {1, 15, 240}) {
    Settings d = defaultSettings();
    d.clock.idleEnabled = true;
    d.clock.idleMinutes = static_cast<uint8_t>(minutes);
    Settings out = sentinel();
    std::string err;
    TEST_ASSERT_TRUE(settingsFromJson(settingsToJson(d), out, err));
    TEST_ASSERT_TRUE(out.clock.idleEnabled);
    TEST_ASSERT_EQUAL_UINT8(minutes, out.clock.idleMinutes);
  }
}

// The app before this option sends the clock's four fields only: it must not wipe the choice.
void test_idle_absent_or_null_keeps_current() {
  for (const char* tail : {"}", ",\"idle\":null}"}) {
    Settings out = clockSentinel();
    std::string err;
    TEST_ASSERT_TRUE_MESSAGE(settingsFromJson(std::string(RELEASE_11) + ",\"clock\":" + CLOCK_FOUR + tail + "}", out, err), tail);
    TEST_ASSERT_EQUAL_UINT8(9, out.clock.brightness);
    TEST_ASSERT_TRUE(out.clock.idleEnabled);
    TEST_ASSERT_EQUAL_UINT8(30, out.clock.idleMinutes);
  }
}

void test_idle_rejects_bad_values() {
  for (const char* idle : {"5", "{}", "{\"enabled\":true}", "{\"minutes\":5}", "{\"enabled\":true,\"minutes\":0}",
                           "{\"enabled\":true,\"minutes\":241}", "{\"enabled\":1,\"minutes\":5}",
                           "{\"enabled\":true,\"minutes\":2.5}"}) {
    const std::string json = std::string(RELEASE_11) + ",\"clock\":" + CLOCK_FOUR + ",\"idle\":" + idle + "}}";
    Settings out = clockSentinel();
    std::string err;
    TEST_ASSERT_FALSE_MESSAGE(settingsFromJson(json, out, err), idle);
    TEST_ASSERT_EQUAL_STRING(CLOCK_ERROR, err.c_str());
    assertClockSentinel(out);
    out = clockSentinel();
    TEST_ASSERT_TRUE_MESSAGE(settingsFromStoredJson(json, out, err), idle);  // at boot: the clock's defaults
    TEST_ASSERT_FALSE(out.clock.idleEnabled);
    TEST_ASSERT_EQUAL_UINT8(5, out.clock.idleMinutes);
  }
}

void test_clock_absent_keeps_current() {
  Settings out = clockSentinel();
  std::string err;
  TEST_ASSERT_TRUE(settingsFromJson(std::string(RELEASE_11) + "}", out, err));
  TEST_ASSERT_EQUAL_UINT8(60, out.brightness);
  assertClockSentinel(out);

  out = clockSentinel();
  TEST_ASSERT_TRUE(settingsFromJson(std::string(RELEASE_11) + ",\"clock\":null}", out, err));
  TEST_ASSERT_EQUAL_UINT8(60, out.brightness);
  assertClockSentinel(out);
}

void test_clock_rejects_bad_values() {
  const char* bad[] = {
      "{\"enabled\":true,\"brightness\":0,\"face\":\"flip\",\"hour24\":false}",
      "{\"enabled\":true,\"brightness\":101,\"face\":\"flip\",\"hour24\":false}",
      "{\"enabled\":true,\"brightness\":8,\"face\":\"neon\",\"hour24\":false}",
      "{\"enabled\":true,\"brightness\":8,\"face\":\"flip\"}",
      "5",
      "{\"enabled\":\"true\",\"brightness\":8,\"face\":\"flip\",\"hour24\":false}",
      "{\"enabled\":true,\"brightness\":8.5,\"face\":\"flip\",\"hour24\":false}",
      "{\"enabled\":true,\"brightness\":8,\"face\":3,\"hour24\":false}",
      "{}",
  };
  for (const char* c : bad) {
    Settings out = clockSentinel();
    std::string err;
    TEST_ASSERT_FALSE_MESSAGE(settingsFromJson(std::string(RELEASE_11) + ",\"clock\":" + c + "}", out, err), c);
    TEST_ASSERT_EQUAL_STRING(CLOCK_ERROR, err.c_str());
    assertUntouched(out);
    assertClockSentinel(out);
  }
}

// Boot path: an invalid stored clock falls back to the clock defaults and the rest is kept.
static const char* BAD_STORED_CLOCKS[] = {
    "{\"enabled\":true,\"brightness\":0,\"face\":\"flip\",\"hour24\":false}",
    "{\"enabled\":true,\"brightness\":8,\"face\":\"neon\",\"hour24\":false}",
    "\"nonsense\"",
};

static void assertStoredKeptClockDefault(const Settings& s) {
  TEST_ASSERT_EQUAL_UINT8(60, s.brightness);
  TEST_ASSERT_EQUAL_STRING("UTC0", s.tz.c_str());
  TEST_ASSERT_TRUE(s.schedule.enabled);
  TEST_ASSERT_EQUAL_UINT8(22, s.schedule.everyday.off.h);
  TEST_ASSERT_EQUAL_UINT8(30, s.schedule.everyday.off.m);
  TEST_ASSERT_EQUAL_UINT8(7, s.schedule.everyday.on.h);
  TEST_ASSERT_FALSE(s.schedule.weekend.set);
  TEST_ASSERT_FALSE(s.clock.enabled);
  TEST_ASSERT_EQUAL_UINT8(8, s.clock.brightness);
  TEST_ASSERT_EQUAL(static_cast<int>(ClockFace::Flip), static_cast<int>(s.clock.face));
  TEST_ASSERT_FALSE(s.clock.hour24);
  TEST_ASSERT_FALSE(s.clock.idleEnabled);
  TEST_ASSERT_EQUAL_UINT8(5, s.clock.idleMinutes);
}

void test_stored_bad_clock_falls_back_to_defaults() {
  for (const char* c : BAD_STORED_CLOCKS) {
    Settings out = clockSentinel();
    std::string err;
    TEST_ASSERT_TRUE_MESSAGE(settingsFromStoredJson(std::string(RELEASE_11) + ",\"clock\":" + c + "}", out, err), c);
    assertStoredKeptClockDefault(out);
  }
}

void test_stored_bad_clock_still_rejected_on_the_strict_path() {
  for (const char* c : BAD_STORED_CLOCKS) {
    Settings out = clockSentinel();
    std::string err;
    TEST_ASSERT_FALSE_MESSAGE(settingsFromJson(std::string(RELEASE_11) + ",\"clock\":" + c + "}", out, err), c);
    TEST_ASSERT_EQUAL_STRING(CLOCK_ERROR, err.c_str());
    assertUntouched(out);
    assertClockSentinel(out);
  }
}

void test_stored_valid_clock_is_kept() {
  Settings out = sentinel();
  std::string err;
  TEST_ASSERT_TRUE(settingsFromStoredJson(
      std::string(RELEASE_11) + ",\"clock\":{\"enabled\":true,\"brightness\":30,\"face\":\"sunset\",\"hour24\":true}}", out, err));
  TEST_ASSERT_EQUAL_UINT8(60, out.brightness);
  TEST_ASSERT_TRUE(out.clock.enabled);
  TEST_ASSERT_EQUAL_UINT8(30, out.clock.brightness);
  TEST_ASSERT_EQUAL(static_cast<int>(ClockFace::Sunset), static_cast<int>(out.clock.face));
  TEST_ASSERT_TRUE(out.clock.hour24);
}

void test_stored_other_invalid_still_rejected() {
  Settings out = clockSentinel();
  std::string err;
  TEST_ASSERT_FALSE(settingsFromStoredJson("{\"brightness\":101,\"tz\":\"UTC0\"}", out, err));
  assertUntouched(out);
  assertClockSentinel(out);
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
  RUN_TEST(test_clock_defaults_round_trip);
  RUN_TEST(test_clock_round_trip_values);
  RUN_TEST(test_idle_round_trip_and_limits);
  RUN_TEST(test_idle_absent_or_null_keeps_current);
  RUN_TEST(test_idle_rejects_bad_values);
  RUN_TEST(test_clock_absent_keeps_current);
  RUN_TEST(test_clock_rejects_bad_values);
  RUN_TEST(test_stored_bad_clock_falls_back_to_defaults);
  RUN_TEST(test_stored_bad_clock_still_rejected_on_the_strict_path);
  RUN_TEST(test_stored_valid_clock_is_kept);
  RUN_TEST(test_stored_other_invalid_still_rejected);
  return UNITY_END();
}
