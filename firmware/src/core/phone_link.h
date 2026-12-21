#pragma once
#include <stdint.h>

#include <string>
#include <string_view>

// What the phone app tells the display about Spotify, and what the display does about it. Pure logic, no
// Arduino. Times: nowMs is monotonic ms from the device's own clock.
//
// - The link is live for LIVE_MS after the last playing/paused message; stopped and gone end it at once.
// - A message whose album and artist (case ignored, spaces collapsed) match the phone's previous message is
//   nothing. A new album asks for a Spotify check if one may go out within SOON_MS, else for the phone's picture.
// - While live the display checks Spotify only as a backup: every BACKUP_PLAYING_MS playing, BACKUP_PAUSED_MS paused.
enum class PhoneState : uint8_t { Playing, Paused, Stopped, Gone };

struct PhoneMessage {
  PhoneState state = PhoneState::Gone;
  std::string album, artist, title;
};

bool parsePhoneMessage(std::string_view json, PhoneMessage& out);  // false: bad JSON or unknown state
std::string normalizeText(std::string_view s);                        // lower-case ASCII, spaces collapsed, trimmed
std::string phoneCoverId(std::string_view album, std::string_view artist);  // "phone:" + 8 hex digits

enum class PhoneAction : uint8_t { Nothing, CheckNow, SendPicture };

struct PhoneLinkReadout {
  bool live = false;
  bool hasLast = false;
  uint32_t lastS = 0;  // whole seconds since the last message of any state
  uint32_t messages = 0;
  uint32_t pictures = 0;
};

class PhoneLink {
 public:
  static constexpr int64_t LIVE_MS = 600000;
  static constexpr uint32_t BACKUP_PLAYING_MS = 120000, BACKUP_PAUSED_MS = 300000;
  static constexpr int64_t SOON_MS = 5000;

  // spotifyFreeAtMs: earliest moment a Spotify check may go out (INT64_MAX: not at all).
  PhoneAction onMessage(int64_t nowMs, const PhoneMessage& m, int64_t spotifyFreeAtMs);
  bool live(int64_t nowMs) const;
  uint32_t backupMs(int64_t nowMs) const;  // 0 when not live
  // A picture is acceptable only for the album last answered with SendPicture and still the phone's latest.
  bool pictureWanted(std::string_view album, std::string_view artist) const;
  void pictureTaken();  // counts it; no more wanted until the next SendPicture
  void pictureNotWanted();  // the answer was forced to "no" (panel off): no picture is wanted until the next SendPicture
  PhoneLinkReadout readout(int64_t nowMs) const;

 private:
  bool hasLastMsg_ = false;
  int64_t lastMsgMs_ = 0;
  bool linked_ = false;  // a playing/paused message since the last stopped/gone
  int64_t liveAtMs_ = 0;
  PhoneState state_ = PhoneState::Gone;
  std::string key_;  // the phone's latest album+artist key while linked
  bool wanted_ = false;
  uint32_t messages_ = 0, pictures_ = 0;
};

// A check the phone asked for may still find the old song: the phone saw the album change before Spotify's Web API
// did. If that check's answer leaves the shown cover unchanged, one re-check goes out RECHECK_MS after that check's
// request went out, never during a hold and never sooner than the limit keeper's floor. At most one re-check per
// check the phone asked for; the re-check itself is an ordinary check.
class PhoneRecheck {
 public:
  static constexpr uint32_t RECHECK_MS = 3000;

  void asked() { asked_ = true; }  // the next check is the phone's
  bool pending() const { return asked_; }
  // After every check cycle. checkStartMs: when its currently-playing request went out. answered: it got a
  // currently-playing answer. coverChanged: the shown cover id changed during the cycle. heldMs: the limit keeper's
  // hold left now. lastRequestMs, floorMs: as for notBeforeFloor. Returns when the re-check may go out, or -1 for none.
  int64_t afterCheck(int64_t checkStartMs, bool answered, bool coverChanged, uint32_t heldMs, int64_t lastRequestMs,
                     uint32_t floorMs);

 private:
  bool asked_ = false;
};
