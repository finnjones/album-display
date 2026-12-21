#include "spotify_service.h"

namespace {

const char* const TOKEN_URL = "https://accounts.spotify.com/api/token";
// additional_types=episode is required, otherwise podcasts come back as item:null.
const char* const NOW_PLAYING_URL =
    "https://api.spotify.com/v1/me/player/currently-playing?additional_types=episode";
const char* const RECENTLY_PLAYED_URL =
    "https://api.spotify.com/v1/me/player/recently-played?limit=1";

const char* const KEY_CLIENT = "sp_client";
const char* const KEY_REFRESH = "sp_refresh";
const char* const KEY_STATE = "sp_state";
const char* const STATE_RELINK = "relink";

constexpr uint32_t REFRESH_MARGIN_MS = 60000;
constexpr uint32_t MAX_LIFETIME_S = 86400;  // keeps the ms conversion from overflowing

// application/x-www-form-urlencoded value encoding.
std::string formEncode(const std::string& s) {
  static const char HEX_DIGITS[] = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : s) {
    const bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                            (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' ||
                            c == '*';
    if (unreserved) {
      out += static_cast<char>(c);
    } else if (c == ' ') {
      out += '+';
    } else {
      out += '%';
      out += HEX_DIGITS[c >> 4];
      out += HEX_DIGITS[c & 0x0F];
    }
  }
  return out;
}

bool isNetworkFailure(int status) { return status == 0 || status >= 500; }

}  // namespace

SpotifyService::SpotifyService(HttpTransport& http, KeyValueStore& store)
    : http_(http), store_(store) {
  std::string state;
  if (store_.getString(KEY_STATE, state) && state == STATE_RELINK) {
    status_ = LinkStatus::NeedsRelink;
  } else if (store_.getString(KEY_REFRESH, refreshToken_) &&
             store_.getString(KEY_CLIENT, clientId_)) {
    status_ = LinkStatus::Linked;
  }
}

LinkStatus SpotifyService::status() const { return status_; }

bool SpotifyService::link(const std::string& clientId, const std::string& refreshToken) {
  dropAccessToken();
  const bool saved = store_.putString(KEY_CLIENT, clientId) && store_.putString(KEY_REFRESH, refreshToken);
  if (!saved) {
    // Never run on a token that would be gone after a reboot, nor leave a half-written pair.
    unlink();
    return false;
  }
  store_.remove(KEY_STATE);
  clientId_ = clientId;
  refreshToken_ = refreshToken;
  status_ = LinkStatus::Linked;
  return true;
}

void SpotifyService::unlink() {
  store_.remove(KEY_CLIENT);
  store_.remove(KEY_REFRESH);
  store_.remove(KEY_STATE);
  clientId_.clear();
  refreshToken_.clear();
  dropAccessToken();
  status_ = LinkStatus::NotLinked;
}

PollResult SpotifyService::pollNowPlaying(uint32_t nowMs) {
  return poll(Endpoint::NowPlaying, nowMs);
}

PollResult SpotifyService::pollRecentlyPlayed(uint32_t nowMs) {
  return poll(Endpoint::RecentlyPlayed, nowMs);
}

PollResult SpotifyService::poll(Endpoint endpoint, uint32_t nowMs) {
  PollResult r;
  r.link = status_;
  if (status_ != LinkStatus::Linked) return r;

  bool refreshed = false;
  if (!accessTokenUsable(nowMs)) {
    if (!refresh(nowMs, r)) return r;
    refreshed = true;
  }

  const char* url = endpoint == Endpoint::NowPlaying ? NOW_PLAYING_URL : RECENTLY_PLAYED_URL;
  HttpResponse resp = http_.get(url, accessToken_);
  ++apiRequests_;
  if (resp.status == 401) {
    dropAccessToken();
    if (refreshed) {  // a token fresh from this poll was refused: no second refresh
      r.networkError = true;
      return r;
    }
    if (!refresh(nowMs, r)) return r;
    resp = http_.get(url, accessToken_);
    ++apiRequests_;
    if (resp.status == 401) {
      dropAccessToken();
      r.networkError = true;
      return r;
    }
  }

  if (resp.status == 429) {
    r.rateLimited = true;
    r.quotaExceeded = parseErrorReason(resp.body) == "QUOTA_EXCEEDED";
    r.retryAfterS = resp.retryAfterS;
    return r;
  }
  if (isNetworkFailure(resp.status)) {
    r.networkError = true;
    return r;
  }
  if (endpoint == Endpoint::NowPlaying) {
    r.np = parseCurrentlyPlaying(resp.status, resp.body);
  } else if (resp.status == 200) {
    r.np = parseRecentlyPlayed(resp.body);
  }
  return r;
}

bool SpotifyService::accessTokenUsable(uint32_t nowMs) const {
  if (accessToken_.empty() || accessLifetimeMs_ <= REFRESH_MARGIN_MS) return false;
  return nowMs - accessObtainedMs_ < accessLifetimeMs_ - REFRESH_MARGIN_MS;  // wrap-safe
}

bool SpotifyService::refresh(uint32_t nowMs, PollResult& r) {
  const std::string form = "grant_type=refresh_token&refresh_token=" + formEncode(refreshToken_) +
                           "&client_id=" + formEncode(clientId_);
  const HttpResponse resp = http_.postForm(TOKEN_URL, form);
  const TokenResult token = parseTokenResponse(resp.status, resp.body);

  switch (token.kind) {
    case TokenResult::InvalidGrant:
      dropAccessToken();
      store_.putString(KEY_STATE, STATE_RELINK);
      status_ = LinkStatus::NeedsRelink;
      r.link = status_;
      return false;
    case TokenResult::Retry:
      r.networkError = true;
      return false;
    case TokenResult::Ok:
      break;
  }

  // A rotated refresh token must be on flash before the new access token is used,
  // or a reboot could leave us holding only a revoked token.
  if (!token.newRefreshToken.empty()) {
    if (!store_.putString(KEY_REFRESH, token.newRefreshToken)) {
      dropAccessToken();
      r.networkError = true;
      return false;
    }
    refreshToken_ = token.newRefreshToken;
  }

  accessToken_ = token.accessToken;
  accessObtainedMs_ = nowMs;
  const uint32_t lifetimeS = token.expiresInS < MAX_LIFETIME_S ? token.expiresInS : MAX_LIFETIME_S;
  accessLifetimeMs_ = lifetimeS * 1000;
  return true;
}

void SpotifyService::dropAccessToken() {
  accessToken_.clear();
  accessObtainedMs_ = 0;
  accessLifetimeMs_ = 0;
}
