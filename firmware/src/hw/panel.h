#pragma once
#include <stdint.h>

namespace panel {

enum class Pattern { Placeholder, Setup };

// Starts the driver with brightness 0 (fail dark). Returns false if allocation/init fails.
bool begin();

// pct 0-100; mapped through panelBrightness8 (50% ceiling). Nothing else changes brightness.
void setBrightnessPct(uint8_t pct);

// Clears the frame buffer(s): both when double-buffered (PANEL_DOUBLE_BUFFER in config.h).
void blank();

// px: 64x64 row-major RGB565. Double-buffered: draws to the back buffer, then flips (one clean
// frame). Single-buffered: draws straight into the shown buffer.
void draw565(const uint16_t* px);

// Draws a dim test/status pattern at the current brightness (then flips when double-buffered).
void showPattern(Pattern p);

}  // namespace panel
