#include <ArduinoJson.h>
#include <unity.h>

#include "config.h"
#include "core/api_json.h"
#include <string>

void setUp() {}
void tearDown() {}

static DisplayState base() {
  DisplayState s{};
  s.power = PowerDecision{false, PowerReason::Schedule, 0};
  s.nextChangeMinute = 420;
  s.brightness = 60;
  s.hasCover = true;
  s.coverId = "abc";
  s.title = "Title";
  s.link = LinkStatus::Linked;
  s.clockSynced = true;
  return s;
}

void test_key_matches() {
  TEST_ASSERT_TRUE(keyMatches("abcdef", "abcdef"));
  TEST_ASSERT_FALSE(keyMatches("abcdeg", "abcdef"));
  TEST_ASSERT_FALSE(keyMatches("abcde", "abcdef"));
  TEST_ASSERT_FALSE(keyMatches("abcdefg", "abcdef"));
  TEST_ASSERT_FALSE(keyMatches("", "abcdef"));
}

void test_state_json_night() {
  JsonDocument d;
  TEST_ASSERT_TRUE(deserializeJson(d, stateToJson(base())) == DeserializationError::Ok);
  TEST_ASSERT_FALSE(d["power"]["on"].as<bool>());
  TEST_ASSERT_EQUAL_STRING("schedule", d["power"]["reason"].as<const char*>());
  TEST_ASSERT_EQUAL_STRING("07:00", d["power"]["nextChange"].as<const char*>());
  TEST_ASSERT_EQUAL(60, d["brightness"].as<int>());
  TEST_ASSERT_EQUAL_STRING("linked", d["spotify"].as<const char*>());
  TEST_ASSERT_TRUE(d["clockSynced"].as<bool>());
  TEST_ASSERT_EQUAL_STRING("", d["lastError"].as<const char*>());
}

void test_state_json_no_cover_and_no_next_change() {
  DisplayState s = base();
  s.hasCover = false;
  s.nextChangeMinute = -1;
  s.link = LinkStatus::NeedsRelink;
  JsonDocument d;
  TEST_ASSERT_TRUE(deserializeJson(d, stateToJson(s)) == DeserializationError::Ok);
  TEST_ASSERT_TRUE(d["cover"].isNull());
  TEST_ASSERT_TRUE(d["power"]["nextChange"].isNull());
  TEST_ASSERT_TRUE(d["power"].containsKey("nextChange"));
  TEST_ASSERT_EQUAL_STRING("needs_relink", d["spotify"].as<const char*>());
}

void test_state_json_manual_on() {
  DisplayState s = base();
  s.power = PowerDecision{true, PowerReason::ManualOn, 1800};
  JsonDocument d;
  TEST_ASSERT_TRUE(deserializeJson(d, stateToJson(s)) == DeserializationError::Ok);
  TEST_ASSERT_TRUE(d["power"]["on"].as<bool>());
  TEST_ASSERT_EQUAL_STRING("manual_on", d["power"]["reason"].as<const char*>());
  TEST_ASSERT_EQUAL(1800, d["power"]["manualOnRemainingS"].as<int>());
}

void test_state_json_reasons() {
  const struct { PowerReason r; const char* name; } cases[] = {
      {PowerReason::ManualOff, "manual_off"},
      {PowerReason::ClockNotSynced, "clock_not_synced"},
      {PowerReason::ScheduleDisabled, "schedule_disabled"}};
  for (const auto& c : cases) {
    DisplayState s = base();
    s.power = PowerDecision{false, c.r, 0};
    s.link = LinkStatus::NotLinked;
    JsonDocument d;
    TEST_ASSERT_TRUE(deserializeJson(d, stateToJson(s)) == DeserializationError::Ok);
    TEST_ASSERT_EQUAL_STRING(c.name, d["power"]["reason"].as<const char*>());
    TEST_ASSERT_EQUAL_STRING("not_linked", d["spotify"].as<const char*>());
  }
}

void test_state_json_escapes_title() {
  DisplayState s = base();
  s.title = "He said \"hi\" \\ back";
  s.lastError = "bad \"x\"";
  const std::string raw = stateToJson(s);
  TEST_ASSERT_NOT_EQUAL(std::string::npos, raw.find("\\\\ back"));  // JSON text holds an escaped backslash
  JsonDocument d;
  TEST_ASSERT_TRUE(deserializeJson(d, raw) == DeserializationError::Ok);
  TEST_ASSERT_EQUAL_STRING("He said \"hi\" \\ back", d["cover"]["title"].as<const char*>());
  TEST_ASSERT_EQUAL_STRING("bad \"x\"", d["lastError"].as<const char*>());
}

void test_info_json() {
  // Version and build come from config.h, so a release bump does not need this test edited.
  const std::string want = std::string("{\"name\":\"AlbumDisplay-3F2A\",\"firmware\":\"") + FIRMWARE_VERSION +
                           "\",\"build\":" + std::to_string(FIRMWARE_BUILD) + ",\"api\":1,\"setUp\":true}";
  TEST_ASSERT_EQUAL_STRING(want.c_str(), infoToJson("AlbumDisplay-3F2A", true).c_str());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_key_matches);
  RUN_TEST(test_state_json_night);
  RUN_TEST(test_state_json_no_cover_and_no_next_change);
  RUN_TEST(test_state_json_manual_on);
  RUN_TEST(test_state_json_reasons);
  RUN_TEST(test_state_json_escapes_title);
  RUN_TEST(test_info_json);
  return UNITY_END();
}
