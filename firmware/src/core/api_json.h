#pragma once
#include <stdint.h>
#include <string>
#include <string_view>

#include "phone_link.h"
#include "power.h"
#include "spotify_limit.h"
#include "spotify_service.h"
#include "wifi_history.h"
#include "wifi_monitor.h"

// JSON bodies and key check for the local HTTP API (docs/api.md). Pure logic, no Arduino.

// Constant-time over expected.size(); false when the lengths differ.
bool keyMatches(std::string_view given, std::string_view expected);

struct HeapReadout {
  uint32_t free = 0, largest = 0, minFree = 0;
};
struct PollReadout {
  uint32_t ok = 0, failed = 0, opened = 0, reused = 0;
};

struct DisplayState {
  PowerDecision power;
  int16_t nextChangeMinute;  // minute-of-day of the next switch, -1 if none
  uint8_t brightness;
  bool hasCover;
  std::string coverId, title;
  LinkStatus link;
  bool clockSynced;
  std::string lastError;
  WifiReadout wifi;
  uint32_t uptimeS = 0;
  std::string lastReset;
  HeapReadout heap;
  PollReadout poll;
  LimitReadout limit;
  PhoneLinkReadout phone;
  bool clockShowing = false;  // the clock when off owns the panel (off_clock_hw::owns())
};

std::string stateToJson(const DisplayState& state);
constexpr int INFO_NO_RSSI = 0;  // 0 dBm is not a real reading: "no signal figure"
std::string infoToJson(const std::string& name, bool setUp, int rssi = INFO_NO_RSSI);

// {"minutes":120,"rssiMin":[...],"ok":[...]}, built by appending to one reserved string (no JsonDocument:
// it runs on the main loop task while a TLS session may be open).
std::string wifiHistoryToJson(const WifiHistory& h);
