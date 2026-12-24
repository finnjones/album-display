#include "phone_link.h"

#include <ArduinoJson.h>
#include <stdio.h>

#include <algorithm>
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

bool sameName(std::string_view a, std::string_view b) {
  const std::string name = normalizeText(a);
  return !name.empty() && name == normalizeText(b);  // two missing names are not the same name
}

bool hasItem(const SpotifyAnswer& a) { return a.state != PlayState::Nothing && a.hasCover; }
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

const char* standingName(Standing s) {
  switch (s) {
    case Standing::Trusted: return "trusted";
    case Standing::Watched: return "watched";
    case Standing::Overruled: return "overruled";
    default: return "off";
  }
}

SpotifyAnswer answerOf(const NowPlaying& np) {
  SpotifyAnswer a;
  a.state = np.state;
  a.hasCover = np.hasCover;
  a.album = np.title;
  a.song = np.song;
  a.progressMs = np.progressMs;
  a.durationMs = np.durationMs;
  return a;
}

bool PhoneLink::onMessage(int64_t nowMs, const PhoneMessage& m, bool spotifyFree) {
  messages_++;
  const bool wasLive = live(nowMs);
  const bool repeat = hasLastMsg_ && sameMessage(m, last_);
  hasLastMsg_ = true;
  lastMsgMs_ = nowMs;
  last_ = m;
  if (!repeat) pauseByMs_ = -1;
  if (m.state == PhoneState::Stopped || m.state == PhoneState::Gone) {
    linked_ = false;
    cover_ = Cover::Settled;
    check_ = Check::None;
    key_.clear();
    return false;
  }
  // A repeat renews nothing; once the link has ended it is not asked for either.
  if (repeat && !wasLive) return false;
  if (!wasLive) resetTrust();  // however the last link ended
  const bool wasOverruled = verdict_ == Verdict::AlbumDiffers;
  const bool wasContradicted = contradicted_;
  if (!repeat) contradicted_ = false;
  // Spotify cannot be asked, so it cannot come first: back to the phone's picture, but not for old news.
  if (wasOverruled && !spotifyFree && !contradicted_) verdict_ = Verdict::Unknown;
  if (!repeat) {
    std::string key = albumKey(m.album, m.artist);
    // After a contradiction the panel shows Spotify's album, so the phone's counts as new even with the same name.
    const bool newAlbum = !wasLive || key != key_ || wasOverruled || wasContradicted;
    if (newAlbum) left_ = nameOfKey(key_);  // the same album again: then none was left just now
    linked_ = true;
    liveAtMs_ = nowMs;
    key_ = std::move(key);
    missedEnd_ = false;
    endFromPhone_ = m.state == PhoneState::Playing && m.leftMs >= 0;
    songEndMs_ = endFromPhone_ ? nowMs + m.leftMs : -1;
    if (check_ == Check::Due && pauseCheck_) check_ = Check::None;  // the pause is over, or starts again
    if (newAlbum) {
      // Spotify's original may be up already (play after a long pause): no picture then, only the check.
      const bool up = key_ == onPanel_;
      albumAtMs_ = nowMs;
      cover_ = up ? Cover::Settled : Cover::Open;
      check_ = Check::Due;
      pauseCheck_ = false;
      checkAtMs_ = nowMs + (verdict_ == Verdict::AlbumDiffers ? OVERRULED_CHECK_MS : up ? CONFIRM_MS : NO_PICTURE_MS);
    } else if (m.state == PhoneState::Paused && check_ != Check::UnderWay) {
      pauseByMs_ = nowMs + PAUSE_CHECK_MS;
      pauseCheck_ = check_ == Check::None;  // else the album's own check does for the pause
      checkAtMs_ = pauseCheck_ ? pauseByMs_ : std::min(checkAtMs_, pauseByMs_);
      check_ = Check::Due;
    }
  }
  if (cover_ == Cover::Settled || verdict_ == Verdict::AlbumDiffers) return false;
  cover_ = Cover::Picture;
  return true;
}

bool PhoneLink::live(int64_t nowMs) const { return linked_ && nowMs - liveAtMs_ < LIVE_MS; }

bool PhoneLink::saysPlaying(int64_t nowMs) const {
  if (!live(nowMs) || last_.state != PhoneState::Playing || verdict_ == Verdict::AlbumDiffers) return false;
  return cover_ != Cover::Picture || nowMs - albumAtMs_ >= NO_PICTURE_MS;
}

Standing PhoneLink::standing(int64_t nowMs) const {
  if (!live(nowMs)) return Standing::Off;
  if (verdict_ == Verdict::AlbumDiffers) return Standing::Overruled;
  return verdict_ == Verdict::Agrees && !last_.remote && !missedEnd_ ? Standing::Trusted : Standing::Watched;
}

const char* PhoneLink::why() const {
  if (!linked_) return "no phone";
  if (verdict_ == Verdict::AlbumDiffers) return "another album";
  if (missedEnd_) return "song end missed";
  if (last_.remote) return "another device";
  if (verdict_ == Verdict::StateDiffers) return "play state differs";
  return verdict_ == Verdict::Agrees ? "agrees" : "not confirmed";
}

uint32_t PhoneLink::backupMs(int64_t nowMs) const {
  if (standing(nowMs) != Standing::Trusted) return 0;
  return last_.state == PhoneState::Paused ? BACKUP_PAUSED_MS : BACKUP_PLAYING_MS;
}

bool PhoneLink::pictureWanted(std::string_view album, std::string_view artist) const {
  return cover_ == Cover::Picture && linked_ && albumKey(album, artist) == key_;
}

void PhoneLink::pictureTaken(int64_t nowMs) {
  if (cover_ != Cover::Picture) return;
  cover_ = Cover::Settled;
  onPanel_.clear();
  pictures_++;
  if (missedEnd_) return;  // the full schedule confirms it; a check of its own would hide those answers
  check_ = Check::Due;
  pauseCheck_ = false;
  checkAtMs_ = pauseByMs_ >= 0 ? pauseByMs_ : nowMs + CONFIRM_MS;  // a pause's time is always the earlier one
}

void PhoneLink::pictureFailed(int64_t nowMs, std::string_view id) {
  if (!linked_ || contradicted_ || cover_ != Cover::Settled || idOfKey(key_) != id) return;
  cover_ = Cover::Open;
  if (check_ == Check::Due) checkAtMs_ = nowMs;
}

void PhoneLink::pictureNotWanted() {
  if (cover_ != Cover::Settled) cover_ = Cover::Open;
}

bool PhoneLink::matches(const SpotifyAnswer& a) const {
  if (!linked_) return false;
  if (sameName(a.album, last_.album)) return true;
  // Albums in a row can share a song title ("Intro"): on the album just left it is Spotify being behind.
  return !sameName(a.album, left_) && sameName(a.song, last_.title);
}

int64_t PhoneLink::checkDueAtMs(int64_t nowMs) const {
  return live(nowMs) && check_ == Check::Due ? checkAtMs_ : -1;
}

bool PhoneLink::checkStarted(int64_t nowMs) {
  if (nowMs >= pauseByMs_) pauseByMs_ = -1;
  if (check_ == Check::Due && nowMs >= checkAtMs_) check_ = Check::UnderWay;
  return check_ == Check::UnderWay;
}

bool PhoneLink::checkDone() {
  if (check_ != Check::UnderWay) return false;
  check_ = Check::None;
  return true;
}

bool PhoneLink::lateAnswer(int64_t nowMs, const SpotifyAnswer& a) const {
  // An ad or nothing playing is not another album: there is nothing to hide.
  if (!live(nowMs) || verdict_ == Verdict::AlbumDiffers || !hasItem(a) || matches(a)) return false;
  if (check_ != Check::None) return true;
  return !left_.empty() && nowMs - albumAtMs_ < LEFT_HIDE_MS && normalizeText(a.album) == left_;
}

void PhoneLink::spotifyAnswered(int64_t nowMs, const SpotifyAnswer& a, bool shown) {
  const bool current = matches(a);
  // Spotify's artist is not known here, so only the phone's album is remembered, and kept while the display's own checks
  // go on showing it. An answer from before the phone's change is not: the new album's picture may be waiting.
  if (shown && current) onPanel_ = key_;
  else if (!shown || linked_ || nameOfKey(onPanel_) != normalizeText(a.album)) onPanel_.clear();
  if (!live(nowMs)) return;
  if (lateAnswer(nowMs, a)) {
    // No check of the album's own is left to settle it: the ordinary checks do, so the phone is watched.
    if (check_ == Check::None) verdict_ = Verdict::Unknown;
    return;
  }
  if (hasItem(a) && !current) {
    if (verdict_ != Verdict::AlbumDiffers) overruled_++;
    verdict_ = Verdict::AlbumDiffers;
    if (check_ != Check::None) return;  // a newer message has its own check to come
    contradicted_ = true;
    cover_ = Cover::Settled;
    return;
  }
  const PlayState phoneState = last_.state == PhoneState::Playing ? PlayState::Playing : PlayState::Paused;
  const bool agrees = hasItem(a) && a.state == phoneState;
  verdict_ = agrees ? Verdict::Agrees : Verdict::StateDiffers;
  // Once missed, an end is not looked for again before the phone speaks: Spotify may still be on the old song.
  if (agrees && a.state == PlayState::Playing && !endFromPhone_ && !missedEnd_ && sameName(a.song, last_.title) &&
      a.progressMs >= 0 && a.progressMs <= a.durationMs) {
    songEndMs_ = nowMs + a.durationMs - a.progressMs;
  }
  const bool coverUp = shown && current;
  if (coverUp) cover_ = Cover::Settled;
  else if (current && contradicted_) cover_ = Cover::Open;  // the album that contradicted the phone is still up
  if (current) contradicted_ = false;  // Spotify has come round to the phone's message
  // The check that is due has nothing left to find out.
  if (check_ == Check::Due && (pauseCheck_ ? agrees : coverUp)) check_ = Check::None;
}

void PhoneLink::spotifyFailed() {
  // The cover is open already since the new message; the app's next follow-up gets "send".
  if (verdict_ == Verdict::AlbumDiffers && !contradicted_) verdict_ = Verdict::Unknown;
}

bool PhoneLink::takeMissedEnd(int64_t nowMs) {
  if (!live(nowMs) || songEndMs_ < 0 || nowMs < songEndMs_ + SONG_END_WAIT_MS) return false;
  const bool wasTrusted = standing(nowMs) == Standing::Trusted;
  songEndMs_ = -1;
  missedEnd_ = true;
  missedEnds_++;
  // The song-end check or the full schedule does for the album's check. Left waiting, it would make their answers late.
  if (check_ == Check::Due) check_ = Check::None;
  return wasTrusted;
}

void PhoneLink::resetTrust() {
  verdict_ = Verdict::Unknown;
  missedEnd_ = false;
  songEndMs_ = -1;
  endFromPhone_ = false;
}

PhoneLinkReadout PhoneLink::readout(int64_t nowMs) const {
  PhoneLinkReadout r;
  r.live = live(nowMs);
  r.hasLast = hasLastMsg_;
  if (hasLastMsg_ && nowMs > lastMsgMs_) r.lastS = static_cast<uint32_t>((nowMs - lastMsgMs_) / 1000);
  r.messages = messages_;
  r.pictures = pictures_;
  r.standing = standing(nowMs);
  r.remote = r.live && last_.remote;
  r.missedEnds = missedEnds_;
  r.overruled = overruled_;
  return r;
}

int64_t PhoneRecheck::afterCheck(int64_t checkStartMs, bool answered, bool current, uint32_t heldMs,
                                 int64_t lastRequestMs, uint32_t floorMs) {
  const bool asked = asked_;
  asked_ = false;
  if (!asked || !answered || current || heldMs > 0) return -1;
  return notBeforeFloor(checkStartMs + RECHECK_MS, lastRequestMs, floorMs);
}
