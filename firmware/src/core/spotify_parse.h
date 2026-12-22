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
  std::string song;      // the track's or episode's own name ("" for an ad or nothing); currently-playing only
  std::string imageUrl;
  uint16_t imageWidth = 0;
  // ms since 1970, 0 when not given. currently-playing: Spotify's "timestamp" (the last change of play state);
  // recently-played: "played_at".
  int64_t spotifyAtMs = 0;
  // currently-playing only: the track or episode id ("" for an ad or nothing), and where in it playback is and how
  // long it is, in ms (-1 when not given). Used to time the next check for the end of the song.
  std::string itemId;
  int64_t progressMs = -1;
  int64_t durationMs = -1;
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

// error.reason from a Web API error body, e.g. "QUOTA_EXCEEDED" on a 429 for a spent quota; "" when absent.
std::string parseErrorReason(std::string_view body);
