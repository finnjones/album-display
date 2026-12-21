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

bool PhoneLink::onMessage(int64_t nowMs, const PhoneMessage& m) {
  messages_++;
  hasLastMsg_ = true;
  lastMsgMs_ = nowMs;
  if (m.state == PhoneState::Stopped || m.state == PhoneState::Gone) {
    linked_ = false;
    cover_ = Cover::Settled;
    check_ = Check::None;
    key_.clear();
    return false;
  }
  std::string key = albumKey(m.album, m.artist);
  const bool same = live(nowMs) && key == key_;
  linked_ = true;
  liveAtMs_ = nowMs;
  state_ = m.state;
  key_ = std::move(key);
  if (!same) {
    // Spotify's original may be up already (play after a long pause): no picture then, only the check, since two
    // albums can share a name.
    const bool up = !onPanel_.empty() && key_.compare(0, key_.find('\n'), onPanel_) == 0;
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
  return linked_ && key_.compare(0, key_.find('\n'), normalizeText(album)) == 0;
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
  return live(nowMs) && check_ != Check::None && !albumIs(album);
}

void PhoneLink::spotifyAnswered(std::string_view album, bool shown) {
  const bool current = albumIs(album);
  // An answer from before the phone's change is not remembered: the new album's picture may be waiting to be shown.
  onPanel_ = shown && (!linked_ || current) ? normalizeText(album) : std::string();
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
