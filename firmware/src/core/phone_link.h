#pragma once
#include <stdint.h>

#include <string>
#include <string_view>

// What the phone app tells the display about Spotify, and what the display does about it. Pure logic, no
// Arduino. Times: nowMs is monotonic ms from the device's own clock.
//
// - The link is live for LIVE_MS after the last playing/paused message; stopped and gone end it at once.
// - A new album (album and artist, case ignored, spaces collapsed) asks for a Spotify check if one may go out within
//   SOON_MS, else for the phone's picture. Later messages for the same album ask again until its cover is settled:
//   Spotify's answer was for it, or the phone's picture was taken. A check under way gets CHECK_MS to answer.
// - Skipping (a song change within SKIP_MS of the song change before) takes a new album's cover from the phone even
//   when Spotify could be asked: the phone has it at once, Spotify is often still behind, and a skip asks for no request.
//   One check SKIP_CHECK_MS after the last skip puts Spotify's original up. Changes within PARTS_MS of a song change
//   are parts of it (title first, album next), not a second change.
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
  static constexpr int64_t SKIP_MS = 15000;
  static constexpr int64_t PARTS_MS = 1500;
  static constexpr int64_t SKIP_CHECK_MS = 20000;  // past SKIP_MS, so lateAnswer never hides its answer
  static constexpr int64_t CHECK_MS = 14000;  // SOON_MS, the check, its re-check; below the app's first follow-up (15 s)

  // spotifyFreeAtMs: earliest moment a Spotify check may go out (INT64_MAX: not at all).
  PhoneAction onMessage(int64_t nowMs, const PhoneMessage& m, int64_t spotifyFreeAtMs);
  bool live(int64_t nowMs) const;
  uint32_t backupMs(int64_t nowMs) const;  // 0 when not live
  // A picture is acceptable only for the album last answered with SendPicture and still the phone's latest.
  bool pictureWanted(std::string_view album, std::string_view artist) const;
  void pictureTaken();  // counts it; the album is settled
  void pictureFailed(std::string_view id);  // the picture taken with this phoneCoverId could not be shown: ask again
  void pictureNotWanted();  // the answer was forced to "no" (panel off): nothing is wanted until the next message
  // Which ask is the latest; read before a check and handed to checkAnswered, so an answer never settles an album the
  // phone reported after that check began.
  uint32_t ask() const { return ask_; }
  // Spotify answered the check and its re-check for another album: ask once more at the next message; the second time
  // the names simply differ and the album is settled. An album waiting for the phone's picture goes on waiting.
  void checkAnswered(uint32_t ask);
  bool albumIs(std::string_view album) const;  // the phone's latest album, by name, while linked
  void albumShown(std::string_view album);     // Spotify's answer for this album is on the panel: settled if the phone's
  void spotifyCoverFailed(std::string_view album);  // it is not (download, decode): the phone's picture from now on
  bool fromPhone(int64_t nowMs) const;  // the latest album came less than SKIP_MS ago and was last asked of the phone
  // Spotify's answer for [album] comes from before the phone's latest change, less than SKIP_MS ago, and that album's
  // cover comes from the phone: leave the panel alone.
  bool lateAnswer(int64_t nowMs, std::string_view album) const;
  int64_t skipCheckAtMs() const;            // when the check after skipping is due; -1: none
  bool checkStarted(int64_t nowMs);         // a check goes out; true: it is the check after skipping (once)
  PhoneLinkReadout readout(int64_t nowMs) const;

 private:
  bool hasLastMsg_ = false;
  int64_t lastMsgMs_ = 0;
  bool linked_ = false;  // a playing/paused message since the last stopped/gone
  int64_t liveAtMs_ = 0;
  PhoneState state_ = PhoneState::Gone;
  std::string key_;  // the phone's latest album+artist key while linked
  // The phone's album: its cover is up (or nothing more can be done), a check is under way, the phone's picture is
  // awaited, or nothing is under way and the cover is still missing.
  enum class Cover : uint8_t { Settled, Checking, Picture, Open };
  Cover cover_ = Cover::Settled;
  int64_t checkAtMs_ = 0;  // when Checking began
  uint32_t ask_ = 0;
  bool fromPhone_ = false;
  std::string song_;      // the latest song's key and title; kept over stopped and gone
  int64_t songAtMs_ = 0;  // when the latest song change began; meaningless while song_ is empty
  bool skip_ = false;     // that change was a skip
  bool skipCheck_ = false;  // the check after skipping is still to come
  int64_t albumAtMs_ = 0;  // when key_ came
  uint8_t otherAnswers_ = 0;    // checkAnswered calls for this album
  bool spotifyFailed_ = false;  // Spotify's cover for this album could not be shown
  uint32_t messages_ = 0, pictures_ = 0;
};

// A check the phone asked for may still find the old song: the phone saw the album change before Spotify's Web API
// did, or answered with an album skipped past. If that check's answer is not for the phone's album, one re-check goes out RECHECK_MS after that check's
// request went out, never during a hold and never sooner than the limit keeper's floor. At most one re-check per
// check the phone asked for; the re-check itself is an ordinary check.
class PhoneRecheck {
 public:
  static constexpr uint32_t RECHECK_MS = 3000;

  void asked() { asked_ = true; }  // the next check is the phone's
  bool pending() const { return asked_; }
  // After every check cycle. checkStartMs: when its currently-playing request went out. answered: it got a
  // currently-playing answer. current: that answer was for the phone's latest album. heldMs: the limit keeper's
  // hold left now. lastRequestMs, floorMs: as for notBeforeFloor. Returns when the re-check may go out, or -1 for none.
  int64_t afterCheck(int64_t checkStartMs, bool answered, bool current, uint32_t heldMs, int64_t lastRequestMs,
                     uint32_t floorMs);

 private:
  bool asked_ = false;
};
