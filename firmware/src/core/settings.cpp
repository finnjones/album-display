#include "settings.h"
#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>

namespace {

constexpr size_t MAX_TZ_LENGTH = 64;

bool isDigit(char c) { return c >= '0' && c <= '9'; }

// "HH:MM", exactly two digits each, 00-23 / 00-59.
bool parseTime(JsonVariantConst v, TimeOfDay& out) {
  if (!v.is<const char*>()) return false;
  const char* s = v.as<const char*>();
  if (s[0] == '\0' || s[1] == '\0' || s[2] != ':' || s[3] == '\0' || s[4] == '\0' || s[5] != '\0') return false;
  if (!isDigit(s[0]) || !isDigit(s[1]) || !isDigit(s[3]) || !isDigit(s[4])) return false;
  const int h = (s[0] - '0') * 10 + (s[1] - '0');
  const int m = (s[3] - '0') * 10 + (s[4] - '0');
  if (h > 23 || m > 59) return false;
  out = {static_cast<uint8_t>(h), static_cast<uint8_t>(m)};
  return true;
}

bool parsePair(JsonVariantConst v, SchedulePair& out) {
  if (!v.is<JsonObjectConst>()) return false;
  TimeOfDay off, on;
  if (!parseTime(v["off"], off) || !parseTime(v["on"], on)) return false;
  out = {true, off, on};
  return true;
}

// containsKey is deprecated and is<JsonVariant>() is false for null, so scan the keys.
bool hasKey(JsonObjectConst obj, const char* key) {
  for (JsonPairConst kv : obj) {
    if (strcmp(kv.key().c_str(), key) == 0) return true;
  }
  return false;
}

// {enabled, brightness 1-100, face, hour24}, all required, and idle {enabled, minutes 1-240}: absent or null keeps what
// is in `out`. On failure `out` is left untouched.
bool parseClock(JsonVariantConst v, ClockSettings& out) {
  if (!v.is<JsonObjectConst>()) return false;
  if (!v["enabled"].is<bool>() || !v["hour24"].is<bool>()) return false;
  if (!v["brightness"].is<int>()) return false;
  const int b = v["brightness"].as<int>();
  if (b < 1 || b > 100) return false;
  if (!v["face"].is<const char*>()) return false;
  ClockFace face;
  if (!clockFaceFromName(v["face"].as<const char*>(), face)) return false;
  JsonVariantConst idle = v["idle"];
  if (!idle.isNull()) {
    if (!idle["enabled"].is<bool>() || !idle["minutes"].is<int>()) return false;
    const int minutes = idle["minutes"].as<int>();
    if (minutes < 1 || minutes > 240) return false;
    out.idleEnabled = idle["enabled"].as<bool>();
    out.idleMinutes = static_cast<uint8_t>(minutes);
  }
  out.enabled = v["enabled"].as<bool>();
  out.brightness = static_cast<uint8_t>(b);
  out.face = face;
  out.hour24 = v["hour24"].as<bool>();
  return true;
}

std::string timeString(TimeOfDay t) {
  char buf[8];
  snprintf(buf, sizeof buf, "%02u:%02u", static_cast<unsigned>(t.h), static_cast<unsigned>(t.m));
  return buf;
}

}  // namespace

Settings defaultSettings() { return Settings{60, "UTC0", defaultSchedule()}; }

namespace {

// lenientClock: an invalid clock becomes the defaults instead of failing the whole parse.
bool parseSettings(std::string_view json, Settings& out, std::string& error, bool lenientClock) {
  JsonDocument doc;
  if (deserializeJson(doc, json.data(), json.size())) {
    error = "invalid JSON";
    return false;
  }
  if (!doc.is<JsonObject>()) {
    error = "settings must be an object";
    return false;
  }

  Settings result;
  result.clock = out.clock;  // an older app sends no clock: keep what is stored

  if (!doc["brightness"].is<int>() || doc["brightness"].as<int>() < 0 || doc["brightness"].as<int>() > 100) {
    error = "brightness must be an integer 0-100";
    return false;
  }
  result.brightness = static_cast<uint8_t>(doc["brightness"].as<int>());

  if (!doc["tz"].is<const char*>()) {
    error = "tz must be a string";
    return false;
  }
  result.tz = doc["tz"].as<const char*>();
  if (result.tz.empty() || result.tz.size() > MAX_TZ_LENGTH || result.tz.find(' ') != std::string::npos) {
    error = "tz must be 1-64 characters with no spaces";
    return false;
  }

  JsonVariantConst sched = doc["schedule"];
  if (!sched.is<JsonObjectConst>() || !sched["enabled"].is<bool>()) {
    error = "schedule must have a boolean enabled";
    return false;
  }
  result.schedule.enabled = sched["enabled"].as<bool>();

  if (!parsePair(sched["everyday"], result.schedule.everyday) || !pairValid(result.schedule.everyday)) {
    error = "schedule everyday needs valid off and on times (HH:MM, off-window within noon to noon)";
    return false;
  }

  if (!hasKey(sched.as<JsonObjectConst>(), "weekend")) {
    error = "schedule weekend is required (object or null)";
    return false;
  }
  if (sched["weekend"].isNull()) {
    result.schedule.weekend = {false, {0, 0}, {0, 0}};
  } else if (!parsePair(sched["weekend"], result.schedule.weekend) || !pairValid(result.schedule.weekend)) {
    error = "schedule weekend needs valid off and on times (HH:MM, off-window within noon to noon)";
    return false;
  }

  if (!doc["clock"].isNull() && !parseClock(doc["clock"], result.clock)) {
    if (lenientClock) {
      result.clock = ClockSettings{};
      out = result;
      return true;
    }
    error = "clock needs enabled, brightness 1-100, a known face and hour24; idle needs enabled and minutes 1-240";
    return false;
  }

  out = result;
  return true;
}

}  // namespace

bool settingsFromJson(std::string_view json, Settings& out, std::string& error) {
  return parseSettings(json, out, error, false);
}

bool settingsFromStoredJson(std::string_view json, Settings& out, std::string& error) {
  return parseSettings(json, out, error, true);
}

std::string settingsToJson(const Settings& settings) {
  JsonDocument doc;
  doc["brightness"] = settings.brightness;
  doc["tz"] = settings.tz;
  JsonObject sched = doc["schedule"].to<JsonObject>();
  sched["enabled"] = settings.schedule.enabled;
  JsonObject everyday = sched["everyday"].to<JsonObject>();
  everyday["off"] = timeString(settings.schedule.everyday.off);
  everyday["on"] = timeString(settings.schedule.everyday.on);
  if (settings.schedule.weekend.set) {
    JsonObject weekend = sched["weekend"].to<JsonObject>();
    weekend["off"] = timeString(settings.schedule.weekend.off);
    weekend["on"] = timeString(settings.schedule.weekend.on);
  } else {
    sched["weekend"] = nullptr;
  }
  JsonObject clock = doc["clock"].to<JsonObject>();
  clock["enabled"] = settings.clock.enabled;
  clock["brightness"] = settings.clock.brightness;
  clock["face"] = clockFaceName(settings.clock.face);
  clock["hour24"] = settings.clock.hour24;
  JsonObject idle = clock["idle"].to<JsonObject>();
  idle["enabled"] = settings.clock.idleEnabled;
  idle["minutes"] = settings.clock.idleMinutes;
  std::string s;
  serializeJson(doc, s);
  return s;
}
