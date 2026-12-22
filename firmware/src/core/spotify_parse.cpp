#include "spotify_parse.h"
#include "cover_recency.h"
#include <ArduinoJson.h>
#include <string.h>

namespace {

// Real Spotify bodies nest ~7 levels (item > album > artists > [] > external_urls); allow headroom.
constexpr size_t NESTING_LIMIT = 16;

// Fills `out` from the 64px image, else the smallest one. Returns false if none usable.
bool pickImage(JsonArrayConst images, NowPlaying& out) {
  const char* bestUrl = nullptr;
  uint16_t bestWidth = 0;
  for (JsonObjectConst img : images) {
    const char* url = img["url"] | static_cast<const char*>(nullptr);
    if (!url || !*url) continue;
    const uint16_t w = img["width"] | 0;
    if (w == 64) {
      bestUrl = url;
      bestWidth = w;
      break;
    }
    if (!bestUrl || w < bestWidth) {
      bestUrl = url;
      bestWidth = w;
    }
  }
  if (!bestUrl) return false;
  out.imageUrl = bestUrl;
  out.imageWidth = bestWidth;
  return true;
}

// Reads id/name/images from an album or show object into `out`.
bool readCover(JsonObjectConst source, JsonArrayConst fallbackImages, NowPlaying& out) {
  const char* id = source["id"] | static_cast<const char*>(nullptr);
  if (!id || !*id) return false;
  if (!pickImage(source["images"], out) && !pickImage(fallbackImages, out)) return false;
  out.coverId = id;
  out.title = source["name"] | "";
  out.hasCover = true;
  return true;
}

void addImagesFilter(JsonObject parent) {
  JsonObject img = parent["images"].add<JsonObject>();
  img["url"] = true;
  img["width"] = true;
}

void addCoverFilter(JsonObject parent) {
  parent["id"] = true;
  parent["name"] = true;
  addImagesFilter(parent);
}

}  // namespace

NowPlaying parseCurrentlyPlaying(int httpStatus, std::string_view body) {
  NowPlaying np;
  if (httpStatus != 200 || body.empty()) return np;

  JsonDocument filter;
  filter["is_playing"] = true;
  filter["timestamp"] = true;
  filter["progress_ms"] = true;
  JsonObject item = filter["item"].to<JsonObject>();
  item["type"] = true;
  item["id"] = true;
  item["name"] = true;
  item["duration_ms"] = true;
  addImagesFilter(item);  // episodes carry their own images
  addCoverFilter(item["album"].to<JsonObject>());
  addCoverFilter(item["show"].to<JsonObject>());

  JsonDocument doc;
  if (deserializeJson(doc, body.data(), body.size(), DeserializationOption::Filter(filter),
                      DeserializationOption::NestingLimit(NESTING_LIMIT))) {
    return np;
  }
  if (!doc.is<JsonObject>()) return np;

  np.state = (doc["is_playing"] | false) ? PlayState::Playing : PlayState::Paused;
  np.spotifyAtMs = doc["timestamp"] | (int64_t)0;
  np.progressMs = doc["progress_ms"] | (int64_t)-1;

  JsonObjectConst it = doc["item"];
  if (it.isNull()) return np;  // ad or nothing loaded: state only
  np.itemId = it["id"] | "";
  np.song = it["name"] | "";
  np.durationMs = it["duration_ms"] | (int64_t)-1;
  const char* type = it["type"] | "";
  if (strcmp(type, "episode") == 0) {
    readCover(it["show"], it["images"], np);
  } else {
    readCover(it["album"], JsonArrayConst(), np);
  }
  return np;
}

NowPlaying parseRecentlyPlayed(std::string_view body) {
  NowPlaying np;
  if (body.empty()) return np;

  JsonDocument filter;
  addCoverFilter(filter["items"][0]["track"]["album"].to<JsonObject>());
  filter["items"][0]["played_at"] = true;

  JsonDocument doc;
  if (deserializeJson(doc, body.data(), body.size(), DeserializationOption::Filter(filter),
                      DeserializationOption::NestingLimit(NESTING_LIMIT))) {
    return np;
  }
  JsonObjectConst album = doc["items"][0]["track"]["album"];
  if (album.isNull()) return np;

  np.state = PlayState::Paused;
  readCover(album, JsonArrayConst(), np);
  np.spotifyAtMs = parseUtcMs(doc["items"][0]["played_at"] | "");
  return np;
}

TokenResult parseTokenResponse(int httpStatus, std::string_view body) {
  TokenResult r;
  if (httpStatus != 200 && httpStatus != 400) return r;  // Retry

  JsonDocument filter;
  filter["access_token"] = true;
  filter["expires_in"] = true;
  filter["refresh_token"] = true;
  filter["error"] = true;

  JsonDocument doc;
  if (deserializeJson(doc, body.data(), body.size(), DeserializationOption::Filter(filter),
                      DeserializationOption::NestingLimit(4))) {
    return r;
  }

  if (httpStatus == 400) {
    if (strcmp(doc["error"] | "", "invalid_grant") == 0) r.kind = TokenResult::InvalidGrant;
    return r;
  }

  const char* access = doc["access_token"] | "";
  if (!*access) return r;
  r.kind = TokenResult::Ok;
  r.accessToken = access;
  r.expiresInS = doc["expires_in"] | 3600u;
  r.newRefreshToken = doc["refresh_token"] | "";
  return r;
}

std::string parseErrorReason(std::string_view body) {
  if (body.empty()) return std::string();
  JsonDocument filter;
  filter["error"]["reason"] = true;
  JsonDocument doc;
  if (deserializeJson(doc, body.data(), body.size(), DeserializationOption::Filter(filter),
                      DeserializationOption::NestingLimit(4))) {
    return std::string();
  }
  return doc["error"]["reason"] | "";
}
