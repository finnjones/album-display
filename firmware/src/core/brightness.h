#pragma once
#include <stdint.h>

// Maps a requested brightness percent to the 0-255 value the panel driver gets.
// pct is clamped to 0-100; the result never exceeds BRIGHTNESS_CEILING_PCT of full drive.
uint8_t panelBrightness8(uint8_t pct);
