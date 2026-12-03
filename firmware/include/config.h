#pragma once

// Shared constants. No Arduino includes: core code and native tests include this header.

constexpr const char* FIRMWARE_VERSION = "0.1.0";
constexpr int API_VERSION = 1;

constexpr int PANEL_W = 64;
constexpr int PANEL_H = 64;

// Maximum panel brightness, as a percent of full drive (255).
constexpr int BRIGHTNESS_CEILING_PCT = 50;

// HUB75E pin map (GPIO numbers). Wiring table: docs/wiring.md (change both together).
constexpr int PIN_R1 = 25;
constexpr int PIN_G1 = 26;
constexpr int PIN_B1 = 27;
constexpr int PIN_R2 = 14;
constexpr int PIN_G2 = 32;
constexpr int PIN_B2 = 13;
constexpr int PIN_A = 23;
constexpr int PIN_B = 19;
constexpr int PIN_C = 5;
constexpr int PIN_D = 17;
constexpr int PIN_E = 18;
constexpr int PIN_LAT = 4;
constexpr int PIN_OE = 15;
constexpr int PIN_CLK = 16;

// This panel has red and blue swapped. When 1, panel::begin() swaps R1<->B1 and R2<->B2
// in the pin struct given to the driver (no per-pixel work). Set to 0 if bars show wrongly.
#define COLOR_SWAP_RB 1

// HUB75 colour depth: library default (8 bits per channel). Heap after panel init is
// recorded below once measured on the device.
