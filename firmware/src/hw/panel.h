#pragma once
#include <stdint.h>

namespace panel {

enum class Pattern { Placeholder, Setup };

// Starts the driver with brightness 0 (fail dark). Returns false if allocation/init fails.
bool begin();

// pct 0-100; mapped through panelBrightness8 (50% ceiling). Nothing else changes brightness.
void setBrightnessPct(uint8_t pct);

// Clears both frame buffers.
void blank();

// px: 64x64 row-major RGB565. Draws to the back buffer, then flips.
void draw565(const uint16_t* px);

// Draws a dim test/status pattern at the current brightness, then flips.
void showPattern(Pattern p);

}  // namespace panel
