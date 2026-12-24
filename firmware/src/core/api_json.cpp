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
  JsonObject wifi = doc["wifi"].to<JsonObject>();
  if (st.wifi.hasRssi) wifi["rssi"] = st.wifi.rssi; else wifi["rssi"] = nullptr;
  wifi["quality"] = bandName(st.wifi.band);
  wifi["bssid"] = st.wifi.bssid;
  wifi["channel"] = st.wifi.channel;
  wifi["drops"] = st.wifi.drops;
  wifi["rejoins"] = st.wifi.rejoins;
  wifi["lastDrop"] = st.wifi.lastDrop;
  if (st.wifi.hasSinceOk) wifi["sinceOkS"] = st.wifi.sinceOkS; else wifi["sinceOkS"] = nullptr;
  wifi["probeOk"] = st.wifi.probeOk;
  doc["uptimeS"] = st.uptimeS;
  doc["lastReset"] = st.lastReset;
  JsonObject heap = doc["heap"].to<JsonObject>();
  heap["free"] = st.heap.free;
  heap["largest"] = st.heap.largest;
  heap["minFree"] = st.heap.minFree;
  JsonObject poll = doc["poll"].to<JsonObject>();
  poll["ok"] = st.poll.ok;
  poll["failed"] = st.poll.failed;
  poll["opened"] = st.poll.opened;
  poll["reused"] = st.poll.reused;
  JsonObject limit = doc["spotifyLimit"].to<JsonObject>();
  limit["mode"] = limitModeName(st.limit.mode);
  limit["holdS"] = st.limit.holdS;
  limit["lastReason"] = limitKindName(st.limit.lastKind);
  limit["lastRetryAfterS"] = st.limit.lastRetryAfterS;
  if (st.limit.hasLastAgo) limit["lastAgoS"] = st.limit.lastAgoS; else limit["lastAgoS"] = nullptr;
  limit["hits"] = st.limit.hits;
  limit["lastHour"] = st.limit.lastHour;
  limit["lastDay"] = st.limit.lastDay;
  JsonObject phone = doc["phoneLink"].to<JsonObject>();
  phone["live"] = st.phone.live;
  if (st.phone.hasLast) phone["lastS"] = st.phone.lastS; else phone["lastS"] = nullptr;
  phone["messages"] = st.phone.messages;
  phone["pictures"] = st.phone.pictures;
  phone["standing"] = standingName(st.phone.standing);
  phone["remote"] = st.phone.remote;
  phone["missedEnds"] = st.phone.missedEnds;
  phone["overruled"] = st.phone.overruled;
  doc["clockShowing"] = st.clockShowing;
  std::string out;
  serializeJson(doc, out);
  return out;
}

std::string infoToJson(const std::string& name, bool setUp, int rssi) {
  JsonDocument doc;
  doc["name"] = name;
  doc["firmware"] = FIRMWARE_VERSION;
  doc["build"] = FIRMWARE_BUILD;
  doc["api"] = API_VERSION;
  doc["setUp"] = setUp;
  doc["board"] = BOARD_NAME;
  if (rssi != INFO_NO_RSSI) doc["rssi"] = rssi;
  std::string out;
  serializeJson(doc, out);
  return out;
}

std::string wifiHistoryToJson(const WifiHistory& h) {
  std::string out;
  out.reserve(1500);
  out += "{\"minutes\":120,\"rssiMin\":[";
  for (size_t i = 0; i < h.size(); i++) {
    if (i) out += ',';
    if (h.rssiMin(i) == WifiHistory::NO_RSSI) out += "null"; else out += std::to_string(h.rssiMin(i));
  }
  out += "],\"ok\":[";
  for (size_t i = 0; i < h.size(); i++) {
    if (i) out += ',';
    const int8_t ok = h.ok(i);
    out += ok < 0 ? "null" : (ok ? "true" : "false");
  }
  out += "]}";
  return out;
}
