#pragma once
#include <stdint.h>
#include <string>
#include <string_view>

#include "power.h"
#include "spotify_service.h"

// JSON bodies and key check for the local HTTP API (docs/api.md). Pure logic, no Arduino.

// Constant-time over expected.size(); false when the lengths differ.
bool keyMatches(std::string_view given, std::string_view expected);

struct DisplayState {
  PowerDecision power;
  int16_t nextChangeMinute;  // minute-of-day of the next switch, -1 if none
  uint8_t brightness;
  bool hasCover;
  std::string coverId, title;
  LinkStatus link;
  bool clockSynced;
  std::string lastError;
};

std::string stateToJson(const DisplayState& state);
std::string infoToJson(const std::string& name, bool setUp);
