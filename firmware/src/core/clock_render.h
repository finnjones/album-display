#pragma once
#include <stdint.h>

#include "core/clock_face.h"

// The clock when off: one of five retro faces drawn from the local time alone, row by row (no frame
// copy, no heap). Port of the faces in docs/superpowers/specs/2026-12-21-off-mode-clock-mockups.html.
// A caller fills a Scene once per frame and calls renderRow for each of the 64 rows.
namespace clock_render {

constexpr int W = 64, H = 64;

struct Scene {
  ClockFace face = ClockFace::Flip;
  uint8_t hour = 0;       // 0-23, local
  uint8_t minute = 0, second = 0;
  uint16_t ms = 0;        // 0-999
  uint8_t weekday = 0;    // 0 = Sunday
  uint8_t day = 1;        // day of month
  bool hour24 = false;
  uint8_t fade = 255;     // 255 = full, 0 = black; out = (v * (fade + 1)) >> 8, as show_render does
};

// Writes row y (0..63) as 64 RGB triples into rgb[192]. Pure: the same Scene always gives the same row.
// Any other y leaves rgb untouched.
void renderRow(const Scene& s, int y, uint8_t* rgb);

// The four digit positions, -1 = blank (12-hour, hour below 10). 12-hour: 0 and 12 show 12.
void timeDigits(uint8_t hour, uint8_t minute, bool hour24, int8_t out[4]);
// The same for the minute before (hour, minute), wrapping the hour and the day.
void prevTimeDigits(uint8_t hour, uint8_t minute, bool hour24, int8_t out[4]);

}  // namespace clock_render
