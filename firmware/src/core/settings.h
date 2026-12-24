#pragma once
#include <stdint.h>
#include <string>
#include <string_view>
#include "clock_face.h"
#include "schedule.h"

// The clock: when the display is off, and when nothing is playing.
struct ClockSettings {
  bool enabled = false;
  uint8_t brightness = 8;  // 1-100, same scale as Settings::brightness
  ClockFace face = ClockFace::Flip;
  bool hour24 = false;
  bool idleEnabled = false;  // show it while the display is on and nothing has played for idleMinutes
  uint8_t idleMinutes = 5;   // 1-240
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
// absent or null leaves `out.clock` as it was on entry, and so does `clock.idle` for its two values). On failure `out`
// is left untouched and `error` holds a short reason.
bool settingsFromJson(std::string_view json, Settings& out, std::string& error);

// The same for settings read back from storage at boot: an invalid `clock` falls back to the clock
// defaults (off, 8, Flip, 12-hour, idle off, 5) and the rest is kept, so a clock this firmware cannot read (a later
// firmware's brightness floor or face, after a rollback) does not cost the owner every other setting.
// Anything else invalid fails as in settingsFromJson. The web API keeps using the strict settingsFromJson.
bool settingsFromStoredJson(std::string_view json, Settings& out, std::string& error);

std::string settingsToJson(const Settings& settings);
