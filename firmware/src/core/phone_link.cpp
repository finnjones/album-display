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

PhoneAction PhoneLink::onMessage(int64_t nowMs, const PhoneMessage& m, int64_t spotifyFreeAtMs) {
  messages_++;
  hasLastMsg_ = true;
  lastMsgMs_ = nowMs;
  if (m.state == PhoneState::Stopped || m.state == PhoneState::Gone) {
    linked_ = false;
    skipCheck_ = false;
    cover_ = Cover::Settled;
    key_.clear();
    return PhoneAction::Nothing;
  }
  const bool wasLive = live(nowMs);
  std::string key = albumKey(m.album, m.artist);
  const bool same = wasLive && key == key_;
  std::string song = key + "\n" + normalizeText(m.title);
  if (song != song_) {
    const bool first = song_.empty();
    const int64_t gap = nowMs - songAtMs_;
    song_ = std::move(song);
    if (first || gap >= PARTS_MS) {
      skip_ = !first && gap < SKIP_MS;
      songAtMs_ = nowMs;
    }
  }
  linked_ = true;
  liveAtMs_ = nowMs;
  state_ = m.state;
  key_ = std::move(key);
  if (same && cover_ == Cover::Settled) return PhoneAction::Nothing;
  if (same && cover_ == Cover::Checking && nowMs - checkAtMs_ < CHECK_MS) return PhoneAction::Nothing;
  if (!same) {
    otherAnswers_ = 0;
    spotifyFailed_ = false;
    albumAtMs_ = nowMs;
  }
  ask_++;
  const bool skipping = skip_ && nowMs - songAtMs_ < SKIP_MS;
  if (skipping) skipCheck_ = true;
  fromPhone_ = skipping || spotifyFailed_ || spotifyFreeAtMs - nowMs > SOON_MS;
  if (!fromPhone_) {
    cover_ = Cover::Checking;
    checkAtMs_ = nowMs;
    return PhoneAction::CheckNow;
  }
  cover_ = Cover::Picture;
  return PhoneAction::SendPicture;
}

bool PhoneLink::live(int64_t nowMs) const { return linked_ && nowMs - liveAtMs_ < LIVE_MS; }

uint32_t PhoneLink::backupMs(int64_t nowMs) const {
  if (!live(nowMs)) return 0;
  return state_ == PhoneState::Playing ? BACKUP_PLAYING_MS : BACKUP_PAUSED_MS;
}

bool PhoneLink::pictureWanted(std::string_view album, std::string_view artist) const {
  return cover_ == Cover::Picture && linked_ && albumKey(album, artist) == key_;
}

void PhoneLink::pictureTaken() {
  if (cover_ != Cover::Picture) return;
  cover_ = Cover::Settled;
  pictures_++;
}

void PhoneLink::pictureFailed(std::string_view id) {
  if (linked_ && cover_ == Cover::Settled && idOfKey(key_) == id) cover_ = Cover::Open;
}

void PhoneLink::pictureNotWanted() {
  if (cover_ != Cover::Settled) cover_ = Cover::Open;
}

void PhoneLink::checkAnswered(uint32_t ask) {
  if (ask != ask_ || cover_ != Cover::Checking) return;
  cover_ = ++otherAnswers_ >= 2 ? Cover::Settled : Cover::Open;
}

bool PhoneLink::albumIs(std::string_view album) const {
  return linked_ && key_.compare(0, key_.find('\n'), normalizeText(album)) == 0;
}

void PhoneLink::albumShown(std::string_view album) {
  if (!albumIs(album)) return;
  cover_ = Cover::Settled;
  skipCheck_ = false;
}

void PhoneLink::spotifyCoverFailed(std::string_view album) {
  if (!albumIs(album) || cover_ == Cover::Settled) return;
  cover_ = Cover::Picture;
  spotifyFailed_ = true;
}

bool PhoneLink::fromPhone(int64_t nowMs) const { return linked_ && fromPhone_ && nowMs - albumAtMs_ < SKIP_MS; }

bool PhoneLink::lateAnswer(int64_t nowMs, std::string_view album) const {
  return fromPhone(nowMs) && !albumIs(album);
}

int64_t PhoneLink::skipCheckAtMs() const { return linked_ && skipCheck_ ? songAtMs_ + SKIP_CHECK_MS : -1; }

bool PhoneLink::checkStarted(int64_t nowMs) {
  if (!skipCheck_ || nowMs < songAtMs_ + SKIP_CHECK_MS) return false;
  skipCheck_ = false;
  return true;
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
