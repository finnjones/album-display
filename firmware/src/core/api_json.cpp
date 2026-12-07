#include "api_json.h"

#include <ArduinoJson.h>
#include <stdio.h>

#include "config.h"

bool keyMatches(std::string_view given, std::string_view expected) {
  if (given.size() != expected.size()) return false;
  uint8_t diff = 0;
  for (size_t i = 0; i < expected.size(); i++) diff |= static_cast<uint8_t>(given[i] ^ expected[i]);
  return diff == 0;
}

namespace {

const char* reasonName(PowerReason r) {
  switch (r) {
    case PowerReason::Schedule: return "schedule";
    case PowerReason::ManualOn: return "manual_on";
    case PowerReason::ManualOff: return "manual_off";
    case PowerReason::ClockNotSynced: return "clock_not_synced";
    case PowerReason::ScheduleDisabled: return "schedule_disabled";
  }
  return "schedule";
}

const char* linkName(LinkStatus s) {
  switch (s) {
    case LinkStatus::Linked: return "linked";
    case LinkStatus::NeedsRelink: return "needs_relink";
    default: return "not_linked";
  }
}

}  // namespace

std::string stateToJson(const DisplayState& st) {
  JsonDocument doc;
  JsonObject power = doc["power"].to<JsonObject>();
  power["on"] = st.power.on;
  power["reason"] = reasonName(st.power.reason);
  power["manualOnRemainingS"] = st.power.manualOnRemainingS;
  if (st.nextChangeMinute >= 0 && st.nextChangeMinute < 1440) {
    char buf[6];
    snprintf(buf, sizeof buf, "%02d:%02d", st.nextChangeMinute / 60, st.nextChangeMinute % 60);
    power["nextChange"] = buf;
  } else {
    power["nextChange"] = nullptr;
  }
  doc["brightness"] = st.brightness;
  if (st.hasCover) {
    JsonObject cover = doc["cover"].to<JsonObject>();
    cover["id"] = st.coverId;
    cover["title"] = st.title;
  } else {
    doc["cover"] = nullptr;
  }
  doc["spotify"] = linkName(st.link);
  doc["clockSynced"] = st.clockSynced;
  doc["lastError"] = st.lastError;
  std::string out;
  serializeJson(doc, out);
  return out;
}

std::string infoToJson(const std::string& name, bool setUp) {
  JsonDocument doc;
  doc["name"] = name;
  doc["firmware"] = FIRMWARE_VERSION;
  doc["build"] = FIRMWARE_BUILD;
  doc["api"] = API_VERSION;
  doc["setUp"] = setUp;
  std::string out;
  serializeJson(doc, out);
  return out;
}
