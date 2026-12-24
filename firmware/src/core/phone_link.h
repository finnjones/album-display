#pragma once
#include <stdint.h>

#include <string>
#include <string_view>

#include "spotify_parse.h"

// What the phone app tells the display about Spotify, and what the display does about it. Pure logic, no
// Arduino. Times: nowMs is monotonic ms from the device's own clock.
//
// The link is live for LIVE_MS after the last new playing/paused message; stopped and gone end it at once. The phone
// may only make changes faster: while the link is live it has one of three standings, and only a trusted phone makes
// the display check Spotify less.
// - Trusted: Spotify's last answer agreed with the phone (album or song title, and play state), the phone plays on
//   itself, and no song end was missed. Spotify is checked every BACKUP_PLAYING_MS, or every BACKUP_PAUSED_MS while the
//   phone's last message is paused: a hub that starts slowly, or a phone that goes quiet right after, must not leave the
//   wrong cover up for minutes.
// - Watched: everything between (a new link, another device, a missed song end, a play state that differs). The display
//   keeps its full schedule, as if there were no phone; the phone's pictures are used as when trusted.
// - Overruled: Spotify named another album, and that answer was allowed to stand. Full schedule, Spotify's covers only:
//   a new message gets a check OVERRULED_CHECK_MS later instead of a picture, until Spotify agrees again or cannot be
//   asked. The message Spotify contradicted never gets its picture, unless Spotify comes round to it.
//
// Trusted or watched, the phone comes first: a new album (album and artist, case ignored, spaces collapsed) is always
// asked of the phone, and later messages for the same album ask again until its cover is settled: the phone's picture
// was taken, or Spotify's cover for it is up.
//
// The album's check: one per album, CONFIRM_MS after the phone's picture (it puts Spotify's original up, and corrects a
// phone that sent the previous album's art), or NO_PICTURE_MS after the album came when there is no picture yet. A new
// album replaces the check of the one before, so a burst of skips gets one. A pause without a new album gets a check
// PAUSE_CHECK_MS later in the same place, or brings the album's waiting check forward to then: the music may have moved
// to another device. A picture that comes after the pause does not put that check off.
//
// Late answers: until that check has answered, an answer for another album than the phone's is not shown and changes
// nothing: Spotify's Web API is often behind the phone. The answers after it (the re-check, see PhoneRecheck, and the
// ordinary checks) stand, except that the album the phone just left is not shown for LEFT_HIDE_MS. No answer is late
// while the phone is overruled.
//
// The song-end watch: the end comes from the phone (leftMs) or else from an agreeing answer. SONG_END_WAIT_MS after it
// without a new message, the end counts as missed. The album's check is dropped then, as the full schedule runs.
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

enum class Standing : uint8_t { Off, Trusted, Watched, Overruled };  // Off: the link is not live
const char* standingName(Standing s);  // "off", "trusted", "watched", "overruled"

struct SpotifyAnswer {  // what the phone link needs of a currently-playing answer
  PlayState state = PlayState::Nothing;
  bool hasCover = false;
  std::string_view album, song;
  int64_t progressMs = -1, durationMs = -1;
};
SpotifyAnswer answerOf(const NowPlaying& np);  // views into np

struct PhoneLinkReadout {
  bool live = false;
  bool hasLast = false;
  uint32_t lastS = 0;  // whole seconds since the last message of any state
  uint32_t messages = 0;
  uint32_t pictures = 0;
  Standing standing = Standing::Off;
  bool remote = false;  // while live: the phone plays on another device
  uint32_t missedEnds = 0, overruled = 0;  // since start
};

class PhoneLink {
 public:
  static constexpr int64_t LIVE_MS = 600000;
  static constexpr uint32_t BACKUP_PLAYING_MS = 120000, BACKUP_PAUSED_MS = 30000;
  static constexpr int64_t NO_PICTURE_MS = 4000;  // before the app's first follow-up (5 s)
  static constexpr int64_t CONFIRM_MS = 20000;
  static constexpr int64_t LEFT_HIDE_MS = 45000;  // the album just left is not shown for this long
  static constexpr int64_t SONG_END_WAIT_MS = 5000, PAUSE_CHECK_MS = 5000, OVERRULED_CHECK_MS = 2000;

  // true: send the album's picture. A message equal to the last one (state, album, artist, title, remote) renews
  // nothing and, once the link has ended, asks for nothing. spotifyFree: Spotify can be asked now.
  bool onMessage(int64_t nowMs, const PhoneMessage& m, bool spotifyFree);
  bool live(int64_t nowMs) const;
  // For the clock when nothing is playing: the phone's word that music plays, on whatever device. Not while Spotify
  // overrules it, and not while a new album's picture is awaited (at most NO_PICTURE_MS): the clock makes way for the
  // new cover, not for the old one.
  bool saysPlaying(int64_t nowMs) const;
  Standing standing(int64_t nowMs) const;
  const char* why() const;                 // the reason for the standing, for the log; of no use when it is Off
  uint32_t backupMs(int64_t nowMs) const;  // the backup interval while trusted, else 0: the full schedule
  // A picture is acceptable only for the phone's latest album, and only while it is asked for.
  bool pictureWanted(std::string_view album, std::string_view artist) const;
  void pictureTaken(int64_t nowMs);  // counts it; the album is settled
  // The picture taken with this phoneCoverId could not be shown: ask again, and ask Spotify now.
  void pictureFailed(int64_t nowMs, std::string_view id);
  void pictureNotWanted();  // the answer was forced to "no" (panel off): nothing is wanted until the next message
  // The album's check may bring a missing cover. Not while overruled: Spotify's own checks bring the cover then, and
  // the check after a new message is only an extra.
  bool coverMissing() const { return linked_ && cover_ != Cover::Settled && verdict_ != Verdict::AlbumDiffers; }
  // The answer is for the phone's latest album: the album's name is the same, or the song's title, unless the answer's
  // album is the one the phone just left. Missing names never match. False when not linked.
  bool matches(const SpotifyAnswer& a) const;

  // The album's Spotify check. checkStarted: a check goes out; true: it is that one (again, if the last got no answer).
  // checkDone: it was answered; false: the phone has moved on to another album, or it was an ordinary check.
  int64_t checkDueAtMs(int64_t nowMs) const;  // -1: none waiting
  bool checkStarted(int64_t nowMs);
  bool checkDone();
  bool lateAnswer(int64_t nowMs, const SpotifyAnswer& a) const;  // do not show it: Spotify is probably behind
  // After every answer, linked or not, and before checkDone(). shown: its cover is on the panel.
  void spotifyAnswered(int64_t nowMs, const SpotifyAnswer& a, bool shown);
  void spotifyFailed();  // a check got an error or a 429
  bool takeMissedEnd(int64_t nowMs);  // true once, when a song end was missed while trusted: check now
  void resetTrust();  // verdict unknown, no missed end, no song end: the phone earns trust afresh
  PhoneLinkReadout readout(int64_t nowMs) const;

 private:
  bool hasLastMsg_ = false;
  int64_t lastMsgMs_ = 0;
  bool linked_ = false;  // a playing/paused message since the last stopped/gone
  int64_t liveAtMs_ = 0;
  PhoneMessage last_;  // the last message; while linked it is the phone's current word
  std::string key_;  // the phone's latest album+artist key while linked
  // The phone's album: its cover is up, the phone's picture is awaited, or it is missing and not asked for.
  enum class Cover : uint8_t { Settled, Picture, Open };
  Cover cover_ = Cover::Settled;
  enum class Check : uint8_t { None, Due, UnderWay };  // the album's Spotify check
  Check check_ = Check::None;
  bool pauseCheck_ = false;  // the check that is due is only for a pause
  int64_t checkAtMs_ = 0;  // when it is due
  int64_t pauseByMs_ = -1;  // a pause without a new album wants a check by then; -1: none, or it went out
  int64_t albumAtMs_ = 0;  // when key_ came
  std::string left_;       // name of the phone's album before key_; empty: none
  std::string onPanel_;    // key of the album whose Spotify cover is on the panel; empty: none, or not known
  // What Spotify's last counted answer said about the phone. A new message does not change it.
  enum class Verdict : uint8_t { Unknown, Agrees, StateDiffers, AlbumDiffers };
  Verdict verdict_ = Verdict::Unknown;
  // Spotify named another album for the last message itself. cover_ is Settled as long as this is set: no picture.
  bool contradicted_ = false;
  bool missedEnd_ = false;     // a song end passed without a word from the phone
  int64_t songEndMs_ = -1;     // when the phone's song should end; -1: not known
  bool endFromPhone_ = false;  // the phone gave it: Spotify's answers do not move it
  uint32_t messages_ = 0, pictures_ = 0, missedEnds_ = 0, overruled_ = 0;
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
