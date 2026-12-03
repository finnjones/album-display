#pragma once
#include <stdint.h>
#include <string>
#include <string_view>
#include "schedule.h"

struct Settings {
  uint8_t brightness;  // 0-100
  std::string tz;      // POSIX TZ string
  Schedule schedule;
};

// 60, "UTC0", defaultSchedule().
Settings defaultSettings();

// Parses and validates the settings JSON (all fields required). On failure `out`
// is left untouched and `error` holds a short reason.
bool settingsFromJson(std::string_view json, Settings& out, std::string& error);

std::string settingsToJson(const Settings& settings);
