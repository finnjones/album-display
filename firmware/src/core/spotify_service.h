#pragma once
#include <stdint.h>
#include <string>
#include "ports.h"
#include "spotify_parse.h"

// Spotify Web API client: PKCE token refresh (no client secret), rotation-safe
// persistence of the refresh token, and the two polls. Pure logic, no Arduino.
//
// NVS keys: sp_client, sp_refresh, and sp_state ("relink" once Spotify rejects the
// refresh token).

enum class LinkStatus { NotLinked, Linked, NeedsRelink };

struct PollResult {
  NowPlaying np;
  LinkStatus link = LinkStatus::NotLinked;
  bool rateLimited = false;
  bool quotaExceeded = false;  // rateLimited, and the body said "reason":"QUOTA_EXCEEDED"
  uint32_t retryAfterS = 0;    // set when rateLimited
  bool networkError = false;
};

class SpotifyService {
 public:
  SpotifyService(HttpTransport& http, KeyValueStore& store);

  LinkStatus status() const;
  // Saves both to the store first. If either save fails, the link is not made: both keys are
  // removed, status() becomes NotLinked and link() returns false.
  bool link(const std::string& clientId, const std::string& refreshToken);
  void unlink();

  // nowMs is millis(); rollover-safe. Each call makes at most one token refresh.
  // While not Linked, makes no HTTP calls and returns the link status.
  PollResult pollNowPlaying(uint32_t nowMs);
  PollResult pollRecentlyPlayed(uint32_t nowMs);

  // Requests sent to the Web API (api.spotify.com) so far, answered or not; token refreshes are not counted.
  uint32_t apiRequests() const { return apiRequests_; }

 private:
  enum class Endpoint { NowPlaying, RecentlyPlayed };
  PollResult poll(Endpoint endpoint, uint32_t nowMs);
  bool accessTokenUsable(uint32_t nowMs) const;
  // On failure fills r (networkError or NeedsRelink) and returns false.
  bool refresh(uint32_t nowMs, PollResult& r);
  void dropAccessToken();

  HttpTransport& http_;
  KeyValueStore& store_;
  LinkStatus status_ = LinkStatus::NotLinked;
  std::string clientId_;
  std::string refreshToken_;
  std::string accessToken_;
  uint32_t accessObtainedMs_ = 0;
  uint32_t accessLifetimeMs_ = 0;
  uint32_t apiRequests_ = 0;
};
