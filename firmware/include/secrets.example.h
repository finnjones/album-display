// Template for credentials. Copy this file to secrets.h (git-ignored) and fill in real values.
#pragma once

#define DEV_WIFI_SSID "your-wifi-ssid"
#define DEV_WIFI_PASS "your-wifi-password"
// No setup code or hotspot password here: each display makes its own and shows them in its setup QR.
#define OTA_PASS "change-me-ota-pass"

// Dev smoke test only (Task 7 main.cpp, removed in Task 12): Spotify link from tools/spotify_pkce_check.py
#define DEV_SPOTIFY_CLIENT "your-spotify-client-id"
#define DEV_SPOTIFY_REFRESH "your-spotify-refresh-token"
