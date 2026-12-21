#include "phone_link.h"

#include <ArduinoJson.h>
#include <stdio.h>

#include "poll_policy.h"

namespace {
std::string albumKey(std::string_view album, std::string_view artist) {
  return normalizeText(album) + "\n" + normalizeText(artist);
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
  uint32_t h = 2166136261u;
  for (unsigned char c : albumKey(album, artist)) {
    h ^= c;
    h *= 16777619u;
  }
  char buf[16];
  snprintf(buf, sizeof buf, "phone:%08x", static_cast<unsigned>(h));
  return buf;
}

PhoneAction PhoneLink::onMessage(int64_t nowMs, const PhoneMessage& m, int64_t spotifyFreeAtMs) {
  messages_++;
  hasLastMsg_ = true;
  lastMsgMs_ = nowMs;
  if (m.state == PhoneState::Stopped || m.state == PhoneState::Gone) {
    linked_ = false;
    wanted_ = false;
    key_.clear();
    return PhoneAction::Nothing;
  }
  const bool wasLive = live(nowMs);
  const std::string key = albumKey(m.album, m.artist);
  const bool same = wasLive && key == key_;
  linked_ = true;
  liveAtMs_ = nowMs;
  state_ = m.state;
  key_ = key;
  if (same) return PhoneAction::Nothing;
  if (spotifyFreeAtMs - nowMs <= SOON_MS) {
    wanted_ = false;
    return PhoneAction::CheckNow;
  }
  wanted_ = true;
  return PhoneAction::SendPicture;
}

bool PhoneLink::live(int64_t nowMs) const { return linked_ && nowMs - liveAtMs_ < LIVE_MS; }

uint32_t PhoneLink::backupMs(int64_t nowMs) const {
  if (!live(nowMs)) return 0;
  return state_ == PhoneState::Playing ? BACKUP_PLAYING_MS : BACKUP_PAUSED_MS;
}

bool PhoneLink::pictureWanted(std::string_view album, std::string_view artist) const {
  return wanted_ && linked_ && albumKey(album, artist) == key_;
}

void PhoneLink::pictureTaken() {
  if (!wanted_) return;
  wanted_ = false;
  pictures_++;
}

void PhoneLink::pictureNotWanted() { wanted_ = false; }

PhoneLinkReadout PhoneLink::readout(int64_t nowMs) const {
  PhoneLinkReadout r;
  r.live = live(nowMs);
  r.hasLast = hasLastMsg_;
  if (hasLastMsg_ && nowMs > lastMsgMs_) r.lastS = static_cast<uint32_t>((nowMs - lastMsgMs_) / 1000);
  r.messages = messages_;
  r.pictures = pictures_;
  return r;
}

int64_t PhoneRecheck::afterCheck(int64_t checkStartMs, bool answered, bool coverChanged, uint32_t heldMs,
                                 int64_t lastRequestMs, uint32_t floorMs) {
  const bool asked = asked_;
  asked_ = false;
  if (!asked || !answered || coverChanged || heldMs > 0) return -1;
  return notBeforeFloor(checkStartMs + RECHECK_MS, lastRequestMs, floorMs);
}
