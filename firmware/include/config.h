#pragma once

// Shared constants. No Arduino includes: core code and native tests include this header.

constexpr const char* FIRMWARE_VERSION = "0.1.0";
constexpr int API_VERSION = 1;

constexpr int PANEL_W = 64;
constexpr int PANEL_H = 64;

// Maximum panel brightness, as a percent of full drive (255).
constexpr int BRIGHTNESS_CEILING_PCT = 50;
