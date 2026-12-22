#pragma once
#include <stdint.h>

#include <string>
#include <string_view>

// What the phone app tells the display about Spotify, and what the display does about it. Pure logic, no
// Arduino. Times: nowMs is monotonic ms from the device's own clock.
//
// - The link is live for LIVE_MS after the last playing/paused message; stopped and gone end it at once.
// - The phone comes first: a new album (album and artist, case ignored, spaces collapsed) is always asked of the phone,
//   and later messages for the same album ask again until its cover is settled: the phone's picture was taken, or
//   Spotify's cover for it is up.
// - Spotify is the check and the backup. One check per album: CONFIRM_MS after the phone's picture (it puts Spotify's
//   original up, and corrects a phone that sent the previous album's art), or NO_PICTURE_MS after the album came when
//   there is no picture yet. A new album replaces the check of the one before, so a burst of skips gets one.
// - Until that check has answered, an answer for another album than the phone's is not shown: Spotify's Web API is often
//   behind the phone. The re-check's answer (PhoneRecheck) is shown, as is every backup check's after it, except that
//   the album the phone just left is not shown for LEFT_HIDE_MS: Spotify is still behind then.
// - Besides that, while live, Spotify is checked every BACKUP_PLAYING_MS playing, BACKUP_PAUSED_MS paused.
enum class PhoneState : uint8_t { Playing, Paused, Stopped, Gone };

struct PhoneMessage {
  PhoneState state = PhoneState::Gone;
  std::string album, artist, title;
  bool remote = false;   // the phone is casting to another device
  int64_t leftMs = -1;   // time left in the song when the message was sent; -1: not given
};

bool parsePhoneMessage(std::string_view json, PhoneMessage& out);  // false: bad JSON or unknown state
std::string normalizeText(std::string_view s);                        // lower-case ASCII, spaces collapsed, trimmed
std::string phoneCoverId(std::string_view album, std::string_view artist);  // "phone:" + 8 hex digits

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
  static constexpr int64_t NO_PICTURE_MS = 4000;  // before the app's first follow-up (5 s)
  static constexpr int64_t CONFIRM_MS = 20000;
  static constexpr int64_t LEFT_HIDE_MS = 45000;  // the album just left is not shown for this long

  // true: send the album's picture. A message equal to the last one (state, album, artist, title, remote) renews
  // nothing and, once the link has ended, asks for nothing. spotifyFree: Spotify can be asked now.
  bool onMessage(int64_t nowMs, const PhoneMessage& m, bool spotifyFree);
  bool live(int64_t nowMs) const;
  uint32_t backupMs(int64_t nowMs) const;  // 0 when not live
  // A picture is acceptable only for the phone's latest album, and only while it is asked for.
  bool pictureWanted(std::string_view album, std::string_view artist) const;
  void pictureTaken(int64_t nowMs);  // counts it; the album is settled
  // The picture taken with this phoneCoverId could not be shown: ask again, and ask Spotify now.
  void pictureFailed(int64_t nowMs, std::string_view id);
  void pictureNotWanted();  // the answer was forced to "no" (panel off): nothing is wanted until the next message
  bool coverMissing() const { return linked_ && cover_ != Cover::Settled; }
  bool albumIs(std::string_view album) const;  // the phone's latest album, by name, while linked

  // The album's Spotify check. checkStarted: a check goes out; true: it is that one (again, if the last got no answer).
  // checkDone: it was answered; false: the phone has moved on to another album, or it was an ordinary check.
  int64_t checkDueAtMs(int64_t nowMs) const;  // -1: none waiting
  bool checkStarted(int64_t nowMs);
  bool checkDone();
  bool lateAnswer(int64_t nowMs, std::string_view album) const;  // do not show Spotify's answer for [album]
  // After every answer, linked or not. shown: its cover is on the panel.
  void spotifyAnswered(std::string_view album, bool shown);
  PhoneLinkReadout readout(int64_t nowMs) const;

 private:
  bool hasLastMsg_ = false;
  int64_t lastMsgMs_ = 0;
  bool linked_ = false;  // a playing/paused message since the last stopped/gone
  int64_t liveAtMs_ = 0;
  PhoneState state_ = PhoneState::Gone;
  PhoneMessage last_;  // the last message, for telling a repeat
  std::string key_;  // the phone's latest album+artist key while linked
  // The phone's album: its cover is up, the phone's picture is awaited, or it is missing and not asked for.
  enum class Cover : uint8_t { Settled, Picture, Open };
  Cover cover_ = Cover::Settled;
  enum class Check : uint8_t { None, Due, UnderWay };  // the album's Spotify check
  Check check_ = Check::None;
  int64_t checkAtMs_ = 0;  // when it is due
  int64_t albumAtMs_ = 0;  // when key_ came
  std::string left_;       // name of the phone's album before key_; empty: none
  std::string onPanel_;    // key of the album whose Spotify cover is on the panel; empty: none, or not known
  uint32_t messages_ = 0, pictures_ = 0;
};

// The check for the phone's album may still find another one: Spotify's Web API is behind, or the names differ. Then one
// re-check goes out RECHECK_MS after that check's request went out, never during a hold and never sooner than the limit
// keeper's floor. At most one per check for the phone's album; the re-check itself is an ordinary check.
class PhoneRecheck {
 public:
  static constexpr uint32_t RECHECK_MS = 3000;

  void asked() { asked_ = true; }  // the next check is the one for the phone's album
  bool pending() const { return asked_; }
  // After every check cycle. checkStartMs: when its currently-playing request went out. answered: it got a
  // currently-playing answer. current: that answer was for the phone's latest album. heldMs: the limit keeper's
  // hold left now. lastRequestMs, floorMs: as for notBeforeFloor. Returns when the re-check may go out, or -1 for none.
  int64_t afterCheck(int64_t checkStartMs, bool answered, bool current, uint32_t heldMs, int64_t lastRequestMs,
                     uint32_t floorMs);

 private:
  bool asked_ = false;
};
