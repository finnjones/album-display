#include <ArduinoJson.h>
#include <unity.h>

#include "config.h"
#include "core/api_json.h"
#include "core/wifi_history.h"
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
                           "\",\"build\":" + std::to_string(FIRMWARE_BUILD) + ",\"api\":1,\"setUp\":true,\"board\":\"esp32\"}";
  TEST_ASSERT_EQUAL_STRING(want.c_str(), infoToJson("AlbumDisplay-3F2A", true).c_str());
}

static JsonDocument parseState(const DisplayState& s) {
  JsonDocument d;
  TEST_ASSERT_TRUE(deserializeJson(d, stateToJson(s)) == DeserializationError::Ok);
  return d;
}

void test_state_wifi_block() {
  DisplayState s = base();
  s.wifi.hasRssi = true;
  s.wifi.rssi = -71;
  s.wifi.band = SignalBand::Fair;
  s.wifi.bssid = "aa:bb:cc:dd:ee:ff";
  s.wifi.channel = 6;
  s.wifi.drops = 2;
  s.wifi.rejoins = 1;
  s.wifi.lastDrop = "beacon_timeout";
  s.wifi.hasSinceOk = true;
  s.wifi.sinceOkS = 3;
  s.wifi.probeOk = true;
  JsonDocument d = parseState(s);
  std::string out;
  serializeJson(d["wifi"], out);
  TEST_ASSERT_EQUAL_STRING(
      "{\"rssi\":-71,\"quality\":\"fair\",\"bssid\":\"aa:bb:cc:dd:ee:ff\",\"channel\":6,\"drops\":2,"
      "\"rejoins\":1,\"lastDrop\":\"beacon_timeout\",\"sinceOkS\":3,\"probeOk\":true}",
      out.c_str());
}

void test_state_wifi_unknowns() {
  JsonDocument d = parseState(base());
  const std::string raw = stateToJson(base());
  TEST_ASSERT_NOT_EQUAL(std::string::npos, raw.find("\"rssi\":null"));  // present, not absent
  TEST_ASSERT_NOT_EQUAL(std::string::npos, raw.find("\"sinceOkS\":null"));
  TEST_ASSERT_TRUE(d["wifi"]["rssi"].isNull());
  TEST_ASSERT_EQUAL_STRING("", d["wifi"]["quality"].as<const char*>());
  TEST_ASSERT_TRUE(d["wifi"]["sinceOkS"].isNull());
  TEST_ASSERT_EQUAL_STRING("", d["wifi"]["lastDrop"].as<const char*>());
  TEST_ASSERT_FALSE(d["wifi"]["probeOk"].as<bool>());
}

void test_state_restart_heap_poll() {
  DisplayState s = base();
  s.uptimeS = 11520;
  s.lastReset = "brownout";
  s.heap = HeapReadout{41000, 30000, 21000};
  s.poll = PollReadout{5123, 17, 5140, 0};
  JsonDocument d = parseState(s);
  TEST_ASSERT_EQUAL_UINT32(11520, d["uptimeS"].as<uint32_t>());
  TEST_ASSERT_EQUAL_STRING("brownout", d["lastReset"].as<const char*>());
  TEST_ASSERT_EQUAL_UINT32(41000, d["heap"]["free"].as<uint32_t>());
  TEST_ASSERT_EQUAL_UINT32(30000, d["heap"]["largest"].as<uint32_t>());
  TEST_ASSERT_EQUAL_UINT32(21000, d["heap"]["minFree"].as<uint32_t>());
  TEST_ASSERT_EQUAL_UINT32(5123, d["poll"]["ok"].as<uint32_t>());
  TEST_ASSERT_EQUAL_UINT32(17, d["poll"]["failed"].as<uint32_t>());
  TEST_ASSERT_EQUAL_UINT32(5140, d["poll"]["opened"].as<uint32_t>());
  TEST_ASSERT_EQUAL_UINT32(0, d["poll"]["reused"].as<uint32_t>());
}

void test_state_new_keys_follow_last_error_in_order() {
  const std::string raw = stateToJson(base());
  const size_t a = raw.find("\"lastError\""), b = raw.find("\"wifi\""), c = raw.find("\"uptimeS\""),
               e = raw.find("\"lastReset\""), f = raw.find("\"heap\""), g = raw.find("\"poll\""),
               h = raw.find("\"spotifyLimit\""), i = raw.find("\"phoneLink\"");
  TEST_ASSERT_TRUE(a < b && b < c && c < e && e < f && f < g && g < h && h < i && i != std::string::npos);
}

void test_state_spotify_limit() {
  DisplayState s = base();
  s.limit.mode = LimitMode::Held;
  s.limit.holdS = 17866;
  s.limit.lastKind = LimitKind::Quota;
  s.limit.lastRetryAfterS = 17867;
  s.limit.hasLastAgo = true;
  s.limit.lastAgoS = 1;
  s.limit.hits = 1;
  s.limit.lastHour = 120;
  s.limit.lastDay = 2400;
  JsonDocument d = parseState(s);
  JsonObject l = d["spotifyLimit"];
  TEST_ASSERT_EQUAL_STRING("held", l["mode"].as<const char*>());
  TEST_ASSERT_EQUAL_UINT32(17866, l["holdS"].as<uint32_t>());
  TEST_ASSERT_EQUAL_STRING("quota", l["lastReason"].as<const char*>());
  TEST_ASSERT_EQUAL_UINT32(17867, l["lastRetryAfterS"].as<uint32_t>());
  TEST_ASSERT_EQUAL_UINT32(1, l["lastAgoS"].as<uint32_t>());
  TEST_ASSERT_EQUAL_UINT32(1, l["hits"].as<uint32_t>());
  TEST_ASSERT_EQUAL_UINT32(120, l["lastHour"].as<uint32_t>());
  TEST_ASSERT_EQUAL_UINT32(2400, l["lastDay"].as<uint32_t>());
  // Nothing has happened: a normal mode, no reason and no time since.
  JsonDocument n = parseState(base());
  TEST_ASSERT_EQUAL_STRING("normal", n["spotifyLimit"]["mode"].as<const char*>());
  TEST_ASSERT_EQUAL_STRING("", n["spotifyLimit"]["lastReason"].as<const char*>());
  TEST_ASSERT_TRUE(n["spotifyLimit"]["lastAgoS"].isNull());
  TEST_ASSERT_TRUE(n["spotifyLimit"].as<JsonObject>().containsKey("lastAgoS"));
}

void test_state_phone_link() {
  DisplayState s = base();
  s.phone.live = true;
  s.phone.hasLast = true;
  s.phone.lastS = 12;
  s.phone.messages = 34;
  s.phone.pictures = 1;
  s.phone.standing = Standing::Watched;
  s.phone.remote = true;
  s.phone.missedEnds = 2;
  s.phone.overruled = 1;
  const std::string raw = stateToJson(s);
  TEST_ASSERT_NOT_EQUAL(std::string::npos,
                        raw.find("\"phoneLink\":{\"live\":true,\"lastS\":12,\"messages\":34,\"pictures\":1,"
                                  "\"standing\":\"watched\",\"remote\":true,\"missedEnds\":2,\"overruled\":1}"));
  // Nothing heard yet: not live, no time since, zero counts.
  const std::string quiet = stateToJson(base());
  TEST_ASSERT_NOT_EQUAL(std::string::npos,
                        quiet.find("\"phoneLink\":{\"live\":false,\"lastS\":null,\"messages\":0,\"pictures\":0,"
                                   "\"standing\":\"off\",\"remote\":false,\"missedEnds\":0,\"overruled\":0}"));
}

void test_info_rssi_is_last_and_optional() {
  const std::string plain = infoToJson("AlbumDisplay-4254", true);
  TEST_ASSERT_EQUAL_STRING(plain.c_str(), infoToJson("AlbumDisplay-4254", true, INFO_NO_RSSI).c_str());
  const std::string with = infoToJson("AlbumDisplay-4254", true, -71);
  const std::string want = plain.substr(0, plain.size() - 1) + ",\"rssi\":-71}";
  TEST_ASSERT_EQUAL_STRING(want.c_str(), with.c_str());
}

// Feeds one closed minute: `rssi` (or none), then ok / failed / untried.
static void addMinute(WifiHistory& h, uint32_t& t, int rssi, int ok) {
  if (rssi != WifiHistory::NO_RSSI) h.noteSample((int8_t)rssi);
  if (ok == 1) h.noteOk();
  if (ok == 0) h.noteFailed();
  t += 60000;
  h.tick(t);
}

void test_history_json() {
  WifiHistory h;
  uint32_t t = 0;
  h.tick(t);
  addMinute(h, t, -70, 1);
  addMinute(h, t, -71, 1);
  addMinute(h, t, WifiHistory::NO_RSSI, 0);
  addMinute(h, t, -88, -1);
  TEST_ASSERT_EQUAL_STRING("{\"minutes\":120,\"rssiMin\":[-70,-71,null,-88],\"ok\":[true,true,false,null]}",
                           wifiHistoryToJson(h).c_str());
}

void test_history_json_empty_and_full() {
  WifiHistory h;
  TEST_ASSERT_EQUAL_STRING("{\"minutes\":120,\"rssiMin\":[],\"ok\":[]}", wifiHistoryToJson(h).c_str());
  uint32_t t = 0;
  h.tick(t);
  for (int i = 0; i < 130; i++) addMinute(h, t, -100, 0);  // widest values: 4 characters and "false"
  TEST_ASSERT_EQUAL_UINT32(120, (uint32_t)h.size());
  const std::string full = wifiHistoryToJson(h);
  TEST_ASSERT_TRUE(full.size() < 1500);
  JsonDocument d;
  TEST_ASSERT_TRUE(deserializeJson(d, full) == DeserializationError::Ok);
  TEST_ASSERT_EQUAL(120, (int)d["rssiMin"].size());
  TEST_ASSERT_EQUAL(120, (int)d["ok"].size());
}

void test_state_has_clock_showing() {
  DisplayState s = base();
  s.clockShowing = true;
  TEST_ASSERT_TRUE(stateToJson(s).find("\"clockShowing\":true") != std::string::npos);
  TEST_ASSERT_TRUE(stateToJson(base()).find("\"clockShowing\":false") != std::string::npos);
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
  RUN_TEST(test_state_wifi_block);
  RUN_TEST(test_state_wifi_unknowns);
  RUN_TEST(test_state_restart_heap_poll);
  RUN_TEST(test_state_new_keys_follow_last_error_in_order);
  RUN_TEST(test_state_spotify_limit);
  RUN_TEST(test_state_phone_link);
  RUN_TEST(test_info_rssi_is_last_and_optional);
  RUN_TEST(test_history_json);
  RUN_TEST(test_history_json_empty_and_full);
  RUN_TEST(test_state_has_clock_showing);
  return UNITY_END();
}
