#pragma once
#include <stdint.h>

#include <string>
#include <string_view>

// Whether an answer from Spotify's listening history (recently-played) may replace the cover on the panel. Pure
// logic, no Arduino. Times are milliseconds since 1970 (UTC); 0 means unknown.
//
// The display asks the history after a restart and when currently-playing starts to say that nothing is playing.
// The history lists only music, only tracks played for a while, and can lag, so its last entry can be older than the
// album the display was just showing. It may therefore replace the cover only with something played after that cover
// was last seen playing: what was played while the display could not see (switched off, offline, panel off by the
// schedule) still comes through. A cover with no known time is kept.

// "2026-12-03T02:26:39.595Z" (Spotify's form: UTC, any number of fraction digits) -> ms. 0 for anything else.
int64_t parseUtcMs(std::string_view text);

constexpr int64_t SEEN_STORE_EVERY_MS = 600000;  // keep the stored time at most 10 minutes behind
// A history entry must be this much later. Spotify logs a track near its end, which can fall a moment after the next
// album started, and the display's clock and Spotify's can differ by a little.
constexpr int64_t RECENT_MARGIN_MS = 10000;

class CoverRecency {
 public:
  // The panel shows a new cover. seenAtMs: when it was played (history), or 0 (currently-playing: seenPlaying()
  // follows). An empty id: no cover.
  void shown(const std::string& id, int64_t seenAtMs);
  // A cover was put back from flash; `stored` is what storedForm() gave for the cover saved with it, if anything.
  void restore(const std::string& id, const std::string& stored);
  // currently-playing names the shown cover. clockMs: the display's clock, 0 when not set; spotifyMs: the time
  // Spotify gives with the answer, 0 when none.
  void seenPlaying(int64_t clockMs, int64_t spotifyMs);
  bool recentMayReplace(int64_t playedAtMs) const;

  int64_t seenAt() const { return seen_; }
  // Writing to flash: due for a new cover, and when the time has moved on 10 minutes since the last write.
  bool storeDue() const;
  std::string storedForm() const;  // "<id> <ms>"
  void stored();

 private:
  std::string id_;
  int64_t seen_ = 0;
  std::string storedId_;
  int64_t storedSeen_ = 0;
};
