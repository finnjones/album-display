#include "phone_link.h"

#include <ArduinoJson.h>
#include <stdio.h>

#include <utility>

#include "poll_policy.h"

namespace {
std::string albumKey(std::string_view album, std::string_view artist) {
  return normalizeText(album) + "\n" + normalizeText(artist);
}

std::string idOfKey(std::string_view key) {
  uint32_t h = 2166136261u;
  for (unsigned char c : key) {
    h ^= c;
    h *= 16777619u;
  }
  char buf[16];
  snprintf(buf, sizeof buf, "phone:%08x", static_cast<unsigned>(h));
  return buf;
}

std::string_view nameOfKey(std::string_view key) { return key.substr(0, key.find('\n')); }

constexpr int64_t MAX_LEFT_MS = 86400000;  // a day: longer is nonsense

bool sameMessage(const PhoneMessage& a, const PhoneMessage& b) {
  return a.state == b.state && a.album == b.album && a.artist == b.artist && a.title == b.title &&
         a.remote == b.remote;
}
}  // namespace

bool parsePhoneMessage(std::string_view json, PhoneMessage& out) {
  JsonDocument doc;
  if (deserializeJson(doc, json.data(), json.size()) || !doc.is<JsonObject>()) return false;
  const std::string_view state = doc["state"] | "";
  PhoneState s;
  if (state == "playing") s = PhoneState::Playing;
  else if (state == "paused") s = PhoneState::Paused;
  else if (state == "stopped") s = PhoneState::Stopped;
  else if (state == "gone") s = PhoneState::Gone;
  else return false;
  out.state = s;
  out.album = doc["album"] | "";
  out.artist = doc["artist"] | "";
  out.title = doc["title"] | "";
  out.remote = doc["remote"].is<bool>() && doc["remote"].as<bool>();
  const int64_t left = doc["leftMs"].is<int64_t>() ? doc["leftMs"].as<int64_t>() : -1;
  out.leftMs = left >= 0 && left <= MAX_LEFT_MS ? left : -1;
  return true;
}

std::string normalizeText(std::string_view s) {
  std::string out;
  bool pendingSpace = false;
  for (char c : s) {
    if (c == ' ') {
      pendingSpace = !out.empty();
      continue;
    }
    if (pendingSpace) out += ' ';
    pendingSpace = false;
    out += (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
  }
  return out;
}

std::string phoneCoverId(std::string_view album, std::string_view artist) {
  return idOfKey(albumKey(album, artist));
}

bool PhoneLink::onMessage(int64_t nowMs, const PhoneMessage& m, bool /*spotifyFree: used later*/) {
  messages_++;
  const bool repeat = hasLastMsg_ && sameMessage(m, last_);
  hasLastMsg_ = true;
  lastMsgMs_ = nowMs;
  last_ = m;
  if (m.state == PhoneState::Stopped || m.state == PhoneState::Gone) {
    linked_ = false;
    cover_ = Cover::Settled;
    check_ = Check::None;
    key_.clear();
    return false;
  }
  // A repeat renews nothing; once the link has ended it is not asked for either.
  if (repeat && !live(nowMs)) return false;
  std::string key = albumKey(m.album, m.artist);
  const bool same = live(nowMs) && key == key_;
  if (key != key_) left_ = nameOfKey(key_);
  linked_ = true;
  if (!repeat) liveAtMs_ = nowMs;
  state_ = m.state;
  key_ = std::move(key);
  if (!same) {
    // Spotify's original may be up already (play after a long pause): no picture then, only the check.
    const bool up = key_ == onPanel_;
    albumAtMs_ = nowMs;
    cover_ = up ? Cover::Settled : Cover::Open;
    check_ = Check::Due;
    checkAtMs_ = nowMs + (up ? CONFIRM_MS : NO_PICTURE_MS);
  }
  if (cover_ == Cover::Settled) return false;
  cover_ = Cover::Picture;
  return true;
}

bool PhoneLink::live(int64_t nowMs) const { return linked_ && nowMs - liveAtMs_ < LIVE_MS; }

uint32_t PhoneLink::backupMs(int64_t nowMs) const {
  if (!live(nowMs)) return 0;
  return state_ == PhoneState::Playing ? BACKUP_PLAYING_MS : BACKUP_PAUSED_MS;
}

bool PhoneLink::pictureWanted(std::string_view album, std::string_view artist) const {
  return cover_ == Cover::Picture && linked_ && albumKey(album, artist) == key_;
}

void PhoneLink::pictureTaken(int64_t nowMs) {
  if (cover_ != Cover::Picture) return;
  cover_ = Cover::Settled;
  check_ = Check::Due;
  checkAtMs_ = nowMs + CONFIRM_MS;
  onPanel_.clear();
  pictures_++;
}

void PhoneLink::pictureFailed(int64_t nowMs, std::string_view id) {
  if (!linked_ || cover_ != Cover::Settled || idOfKey(key_) != id) return;
  cover_ = Cover::Open;
  if (check_ == Check::Due) checkAtMs_ = nowMs;
}

void PhoneLink::pictureNotWanted() {
  if (cover_ != Cover::Settled) cover_ = Cover::Open;
}

bool PhoneLink::albumIs(std::string_view album) const {
  return linked_ && nameOfKey(key_) == normalizeText(album);
}

int64_t PhoneLink::checkDueAtMs(int64_t nowMs) const {
  return live(nowMs) && check_ == Check::Due ? checkAtMs_ : -1;
}

bool PhoneLink::checkStarted(int64_t nowMs) {
  if (check_ == Check::Due && nowMs >= checkAtMs_) check_ = Check::UnderWay;
  return check_ == Check::UnderWay;
}

bool PhoneLink::checkDone() {
  if (check_ != Check::UnderWay) return false;
  check_ = Check::None;
  return true;
}

bool PhoneLink::lateAnswer(int64_t nowMs, std::string_view album) const {
  if (!live(nowMs) || albumIs(album)) return false;
  if (check_ != Check::None) return true;
  return !left_.empty() && nowMs - albumAtMs_ < LEFT_HIDE_MS && normalizeText(album) == left_;
}

void PhoneLink::spotifyAnswered(std::string_view album, bool shown) {
  const bool current = albumIs(album);
  // Spotify's artist is not known here, so only the phone's album is remembered, and kept while the display's own checks
  // go on showing it. An answer from before the phone's change is not: the new album's picture may be waiting.
  if (shown && current) onPanel_ = key_;
  else if (!shown || linked_ || nameOfKey(onPanel_) != normalizeText(album)) onPanel_.clear();
  if (!shown || !current) return;
  cover_ = Cover::Settled;
  if (check_ == Check::Due) check_ = Check::None;
}

PhoneLinkReadout PhoneLink::readout(int64_t nowMs) const {
  PhoneLinkReadout r;
  r.live = live(nowMs);
  r.hasLast = hasLastMsg_;
  if (hasLastMsg_ && nowMs > lastMsgMs_) r.lastS = static_cast<uint32_t>((nowMs - lastMsgMs_) / 1000);
  r.messages = messages_;
  r.pictures = pictures_;
  return r;
}

int64_t PhoneRecheck::afterCheck(int64_t checkStartMs, bool answered, bool current, uint32_t heldMs,
                                 int64_t lastRequestMs, uint32_t floorMs) {
  const bool asked = asked_;
  asked_ = false;
  if (!asked || !answered || current || heldMs > 0) return -1;
  return notBeforeFloor(checkStartMs + RECHECK_MS, lastRequestMs, floorMs);
}
