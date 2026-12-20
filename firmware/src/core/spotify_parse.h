#pragma once
#include <stdint.h>
#include <string>
#include <string_view>

enum class PlayState { Playing, Paused, Nothing };

struct NowPlaying {
  PlayState state = PlayState::Nothing;
  bool hasCover = false;
  std::string coverId;   // album id for tracks, show id for episodes
  std::string title;     // album or show name
  std::string imageUrl;
  uint16_t imageWidth = 0;
  // ms since 1970, 0 when not given. currently-playing: Spotify's "timestamp" (the last change of play state);
  // recently-played: "played_at".
  int64_t spotifyAtMs = 0;
};

// 204, non-200 or unparseable body -> Nothing. Items without a usable image
// (ad, local file, empty images) keep the play state but have hasCover == false.
NowPlaying parseCurrentlyPlaying(int httpStatus, std::string_view body);

// Most recent track from /me/player/recently-played?limit=1; state is Paused.
NowPlaying parseRecentlyPlayed(std::string_view body);

struct TokenResult {
  enum Kind { Ok, InvalidGrant, Retry } kind = Retry;
  std::string accessToken;
  uint32_t expiresInS = 0;
  std::string newRefreshToken;  // empty unless Spotify rotated it
};

TokenResult parseTokenResponse(int httpStatus, std::string_view body);
