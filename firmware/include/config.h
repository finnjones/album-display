#pragma once

// Shared constants. No Arduino includes: core code and native tests include this header.

constexpr const char* FIRMWARE_VERSION = "0.8.0";
constexpr int FIRMWARE_BUILD = 16;  // integer that rises with every firmware release
constexpr int API_VERSION = 1;

// Which board this image is for, as GET /info reports it. The app picks the firmware file by it, so the names must
// stay as they are (android ReleaseManifest.kt). Firmware before this field was always the classic ESP32.
#ifdef BOARD_ESP32S3
constexpr const char* BOARD_NAME = "esp32-s3";
#else
constexpr const char* BOARD_NAME = "esp32";
#endif

constexpr int PANEL_W = 64;
constexpr int PANEL_H = 64;

// Maximum panel brightness, as a percent of full drive (255).
constexpr int BRIGHTNESS_CEILING_PCT = 50;

// HUB75E pin map (GPIO numbers), one per board. Wiring tables: docs/wiring.md (classic ESP32) and
// docs/wiring-esp32-s3.md (ESP32-S3, built with -DBOARD_ESP32S3); change each with its table.
#ifdef BOARD_ESP32S3
// All on one header of the board. Not usable: 26-37 (flash and octal PSRAM). Avoided: 0, 3, 45, 46
// (strapping), 19, 20 (USB), 43, 44 (USB serial), 38, 48 (RGB LED, depending on the board version).
constexpr int PIN_R1 = 4;
constexpr int PIN_G1 = 5;
constexpr int PIN_B1 = 6;
constexpr int PIN_R2 = 7;
constexpr int PIN_G2 = 15;
constexpr int PIN_B2 = 16;
constexpr int PIN_A = 17;
constexpr int PIN_B = 18;
constexpr int PIN_C = 8;
constexpr int PIN_D = 9;
constexpr int PIN_E = 10;
constexpr int PIN_LAT = 11;
constexpr int PIN_OE = 12;
constexpr int PIN_CLK = 13;
#else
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
#endif

// On this panel green and blue are exchanged (red is correct; confirmed with colour bars). When 1,
// panel::begin() swaps G1<->B1 and G2<->B2 in the pin struct given to the driver (no per-pixel
// work). Set to 0 if bars show wrongly.
#define COLOR_SWAP_GB 1

// HUB75 RAM levers. Both are overridable from build flags, e.g.
//   PLATFORMIO_BUILD_FLAGS="-DPANEL_COLOR_DEPTH_BITS=6 -DPANEL_DOUBLE_BUFFER=0"
// The panel's DMA memory competes with TLS (~45 KB of 8-bit heap while a session is open; with
// 8 bits double-buffered an open session left ~8 KB free, largest block 2.4-4.6 KB, and Spotify
// replies were lost). panel::begin() logs the bytes it actually used.
//
// DMA memory for 64x64 at the library defaults (10 MHz, min refresh 60 Hz), from the library
// source: per frame buffer 32 row-pairs x 64 px x depth x 2 B, plus 12-byte DMA descriptors whose
// count depends on the refresh "transition bit"; double buffering doubles both.
//   depth  transition  refresh   double-buffered   single-buffered
//   8      2           ~75 Hz    88 KB             44 KB
//   7      1           ~76 Hz    80 KB             40 KB
//   6      0           ~77 Hz    72 KB             36 KB
//   5      0           ~157 Hz   52 KB             26 KB
// Single buffering draws straight into the live buffer, so a cover change can tear for one
// refresh; double buffering draws into the back buffer and flips (spec: one clean frame).
// Owner decision (2026-12-03): keep 8 bits and double buffering. The switches are measurement
// aids only; the RAM for TLS comes from leaner framework settings and careful memory use.
// Measured on the device, 8 bits double-buffered; "8-bit heap" = heap_caps_*(MALLOC_CAP_8BIT).
// (a) Panel: uses 99,500 B of DMA memory (logged by panel::begin()).
// (b) 8-bit heap right after panel init: ~128 KB free (current build with custom_sdkconfig).
//     An earlier T2 run on the stock build read ~154.9 KB total free / 110,580 B largest block,
//     but that figure included IRAM and is not comparable to (b).
// (c) 8-bit heap during an open TLS session (free / largest block / per-request minimum):
//     ~35 KB / ~30 KB / ~27 KB with the custom_sdkconfig in platformio.ini;
//     13-19 KB / 7-15 KB / 5-9 KB with the stock framework libs.
// See the "https:" log line and .superpowers/sdd/.../memfix-report.md.

// Bits per colour channel, 5..8 (HUB75_I2S_CFG::setPixelColorDepthBits). Library default 8.
#ifndef PANEL_COLOR_DEPTH_BITS
#define PANEL_COLOR_DEPTH_BITS 8
#endif

// 1: draw into a back buffer and flip. 0: one buffer, drawn while it is shown.
#ifndef PANEL_DOUBLE_BUFFER
#define PANEL_DOUBLE_BUFFER 1
#endif

// Panel signal timing. Defaults equal the ESP32-HUB75-MatrixPanel-DMA 3.1.3 defaults except where noted;
// override with -D to tune shimmer (refresh rate) or sparkle/tearing (signal integrity on long wires).
//
// Refresh rate: each row lights in one burst per refresh, so the whole picture flashes at this rate. At the
// library's ~75 Hz the owner saw flicker when looking away and more of it through a phone camera (2026-12-22).
// The library meets the minimum by raising its transition bit: fewer repeats of the high bitplanes, shorter
// output windows for the low ones. Calculated from the library source, 8 bits at 10 MHz ("levels" = distinct
// shades left of 174, at app brightness 60 / 40 / 20 / 10 %):
//   minimum   transition  refresh   light   levels                  DMA memory (double-buffered)
//   39-75     2           75 Hz     1.00    174 / 174 / 174 / 124   88 KB
//   76-143    3           143 Hz    0.96    174 / 174 / 139 / 65    76 KB
//   144-256   4           256 Hz    0.86    174 / 145 / 80 / 33     70 KB
// A faster clock keeps more levels, but the library only makes 8, 10 and 20 MHz on the classic ESP32 (16 gives
// 20), and 20 MHz is untested on this panel's unbuffered jumper wires.
#ifndef PANEL_I2S_HZ
#define PANEL_I2S_HZ 10000000      // output clock: 8000000, 10000000 or 20000000 (16000000 runs at 20)
#endif
// On the ESP32-S3 the real clock is 160 MHz / S3_LCD_DIV_NUM (platformio.ini); PANEL_I2S_HZ only feeds the library's
// refresh calculation, and without the divider any value up to 10 MHz runs at 10. The panel's signals disturb that
// board's Wi-Fi, and how badly depends on the clock. Measured on the HW-678 board 2026-12-24 (pings to the router,
// access points on channels 6 and 11):
//   panel wires silent         nothing lost, about 3 ms
//   10 MHz (divider 16)        most lost in many runs, 120-1000 ms
//   10.7 MHz (15)              nothing lost, 3-5 ms
//   9.4 (17) and 8 MHz (20)    2 lost of all sent, 3-12 ms
//   8.4, 8.9, 11.4 and faster  mixed or bad
// At 10.7 MHz the refresh is about 273 Hz (calculated), not 256. Do not change the divider without measuring again.
#if defined(BOARD_ESP32S3) && !defined(S3_LCD_DIV_NUM)
#error "Set S3_LCD_DIV_NUM for the ESP32-S3: at the library's own 10 MHz the panel drowns out the Wi-Fi"
#endif
#ifndef PANEL_CLKPHASE
#define PANEL_CLKPHASE 0           // 0 = inverted clock phase (owner-confirmed 2026-12-03: removed the shimmer and
                                   // sparkle on this panel's wiring); 1 = library default
#endif
#ifndef PANEL_LATCH_BLANKING
#define PANEL_LATCH_BLANKING 0     // 0 = library auto (4 at <=10 MHz, 8 above); else 1..8
#endif
#ifndef PANEL_MIN_REFRESH_HZ
#define PANEL_MIN_REFRESH_HZ 200   // at least this; gives 256 Hz (library default 60 gives 75 Hz), see above
#endif

// 1: keep the Spotify API connection (TLS session) open between polls, closed after 10 s without a
// poll, before any other request, after any failure and while the panel is off or the setup show
// runs. It saves a TLS handshake per poll on a weak link but holds the session's heap (~45 KB of
// 8-bit heap, see above) for as long as it is open. Off from release 10: checks are now at least 15 s apart
// (core/poll_schedule.h), longer than the 10 s idle close, and check 7's lowest-memory mark in
// docs/acceptance-wifi-resilience.md failed with it on in release 9 (9 KB against 20 KB). To switch it on, change
// the 0 below to 1 and release again (tools/release.sh refuses extra build flags).
#ifndef HOLD_SPOTIFY_CONNECTION
#define HOLD_SPOTIFY_CONNECTION 0
#endif
