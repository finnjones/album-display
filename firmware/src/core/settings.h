#pragma once
#include <stdint.h>
#include <string>
#include <string_view>
#include "clock_face.h"
#include "schedule.h"

// What the panel shows when the display is off.
struct ClockSettings {
  bool enabled = false;
  uint8_t brightness = 8;  // 1-100, same scale as Settings::brightness
  ClockFace face = ClockFace::Flip;
  bool hour24 = false;
};

struct Settings {
  uint8_t brightness;  // 0-100
  std::string tz;      // POSIX TZ string
  Schedule schedule;
  ClockSettings clock;
};

// 60, "UTC0", defaultSchedule().
Settings defaultSettings();

// Parses and validates the settings JSON (all fields required, except `clock`:
// absent or null leaves `out.clock` as it was on entry). On failure `out`
// is left untouched and `error` holds a short reason.
bool settingsFromJson(std::string_view json, Settings& out, std::string& error);

std::string settingsToJson(const Settings& settings);
