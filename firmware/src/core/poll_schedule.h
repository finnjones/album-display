#pragma once
#include <stdint.h>

#include <string>

#include "spotify_parse.h"

// When to make the next currently-playing check while nothing is wrong (no network error, no Spotify hold).
// Pure logic, no Arduino. Times are monotonic ms from the device's own clock, never Spotify's "timestamp".
// docs/superpowers/specs/2026-12-21-spotify-safe-polling-design.md has the reasoning and the request budget.
//
// Playing: every 15 s start to start, plus a check 1 s after the song should end (from progress_ms and
// duration_ms) when that comes sooner. If that check still finds the same song: again after 3 s, then 6 s, then
// only the 15 s rhythm for that song (a remaining time above 20 s, after a replay or a seek back, arms it again).
// A new song found by an ordinary check (most likely a skip) gets one more check 5 s later.
// Paused: every 30 s for the first 10 min, then every 60 s.
// Nothing playing: every 30 s for the first 5 min, every 60 s until 30 min, then every 120 s.
class PollSchedule {
 public:
  static constexpr uint32_t PLAYING_MS = 15000;
  static constexpr uint32_t SONG_END_SLACK_MS = 1000;
  static constexpr uint32_t RECHECK1_MS = 3000;
  static constexpr uint32_t RECHECK2_MS = 6000;
  static constexpr uint32_t FOLLOW_UP_MS = 5000;
  static constexpr uint32_t REARM_MS = 20000;
  static constexpr uint32_t MIN_AFTER_REPLY_MS = 1000;

  enum class Kind : uint8_t { Ordinary, SongEnd, Recheck, FollowUp };

  // The display has just become able to check (start, panel on, Wi-Fi back): the paused / nothing ladders start
  // again from their first step, and any planned check is forgotten.
  void restart(int64_t nowMs);

  // A currently-playing answer: startMs when the request went out, endMs when the answer was in.
  void onReply(int64_t startMs, int64_t endMs, const NowPlaying& np);

  // When the next check is due, from the last answer. floorMs: the shortest base interval the limits allow now
  // (0 for none; it never shortens the schedule). extras: whether song-end, re-check and follow-up checks may be
  // made. Remembers what it planned, so the answer to that check is read the right way. Before any answer since
  // restart(), returns the restart time (check at once).
  int64_t plan(uint32_t floorMs, bool extras);

  // The next check is a song-end check planned by someone else (the phone said when the song ends). If it goes out at
  // atMs, its answer is read as such: Spotify still on the old song starts the 3 s / 6 s steps.
  void expectSongEnd(int64_t atMs);

  Kind plannedKind() const { return plannedKind_; }
  PlayState state() const { return state_; }

 private:
  uint32_t baseMs() const;

  PlayState state_ = PlayState::Nothing;
  int64_t stateSinceMs_ = 0;
  std::string itemId_;
  bool haveReply_ = false;
  int64_t lastStartMs_ = 0, lastEndMs_ = 0;
  int64_t songEndAtMs_ = -1;  // when the playing song should end, -1 when unknown
  uint8_t rechecks_ = 0;      // song-end checks that found the same song still playing (3: no more for this song)
  bool followUp_ = false;
  bool planned_ = false;
  int64_t plannedAtMs_ = 0;
  Kind plannedKind_ = Kind::Ordinary;
};
