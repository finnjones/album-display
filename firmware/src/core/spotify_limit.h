#pragma once
#include <stdint.h>

#include <string>

// Keeps the display well inside Spotify's limits, which Spotify does not publish (reports/Spotify API polling
// rate limits.md). Pure logic, no Arduino. Times: nowMs is monotonic ms from the device's own clock; nowEpochS
// is the wall clock in s since 1970, 0 while it is not set.
//
// - Counts requests to api.spotify.com in 10-minute buckets. At HOUR_CAP in the last hour (the last 6 buckets)
//   or DAY_CAP in the last day (144 buckets) the display drops to one check a minute with no extra checks.
// - A 429 starts a hold during which nothing may be sent: QUOTA_EXCEEDED holds exactly Retry-After (1 h when
//   it is missing); a plain rate limit holds Retry-After + 1 s (30 s when missing). A 429 within 2 h after an
//   earlier hold ended holds at least 1 h and then keeps one check a minute for 24 h ("slow").
// - After every hold: one check a minute at most for 10 min, then every 30 s for 20 min ("ramp").
// - The hold, the slow spell and the last 429 are kept in a short string (storedForm(), saved in NVS by the
//   caller) so a restart or power cut cannot send a request early. Before the wall clock is set, a saved hold
//   or slow spell runs for its full saved length from start. Saved ends are placed 1 s late (whole-second
//   clock). No hold is longer than MAX_HOLD_S.
enum class LimitKind : uint8_t { None, Rate, Quota };
enum class LimitMode : uint8_t { Normal, Held, Slow, Ramp, Capped };

const char* limitKindName(LimitKind k);  // "", "rate", "quota"
const char* limitModeName(LimitMode m);  // normal, held, slow, ramp, capped

struct LimitReadout {
  LimitMode mode = LimitMode::Normal;
  uint32_t holdS = 0;  // seconds left in the hold, rounded up
  LimitKind lastKind = LimitKind::None;
  uint32_t lastRetryAfterS = 0;  // as Spotify sent it (0: none)
  bool hasLastAgo = false;
  uint32_t lastAgoS = 0;  // since the last 429
  uint32_t hits = 0;      // 429s since start
  uint32_t lastHour = 0, lastDay = 0;
};

class SpotifyLimit {
 public:
  static constexpr uint32_t HOUR_CAP = 450;
  static constexpr uint32_t DAY_CAP = 4000;
  static constexpr uint32_t SLOW_MS = 60000;
  static constexpr uint32_t RAMP_FIRST_MS = 60000;
  static constexpr uint32_t RAMP_LATER_MS = 30000;
  static constexpr int64_t RAMP_FIRST_FOR_MS = 10 * 60000LL;
  static constexpr int64_t RAMP_FOR_MS = 30 * 60000LL;
  static constexpr int64_t ESCALATE_WITHIN_MS = 2 * 3600000LL;
  static constexpr uint32_t ESCALATED_HOLD_S = 3600;
  static constexpr int64_t SLOW_FOR_MS = 24 * 3600000LL;
  static constexpr uint32_t QUOTA_DEFAULT_S = 3600;
  static constexpr uint32_t RATE_DEFAULT_S = 30;
  // A sanity ceiling on any one hold, twice the longest reported (about 23 h): a garbled Retry-After must not stop
  // the display for months. Spotify would answer a check after it with a fresh Retry-After.
  static constexpr uint32_t MAX_HOLD_S = 48 * 3600;

  // At start, with the saved string ("" or garbage: nothing saved).
  void restore(const std::string& stored, int64_t nowMs);
  // On every pass. Applies the saved times exactly once the wall clock is set, and drops the parts of the saved
  // record that can no longer matter. Returns true when storedForm() changed and should be saved.
  bool update(int64_t nowMs, int64_t nowEpochS);
  // requests sent to api.spotify.com, answered or not.
  void count(int64_t nowMs, uint32_t requests);
  // A 429 from api.spotify.com. quota: its body said QUOTA_EXCEEDED. Returns the hold it starts, in s.
  // storedForm() has changed: save it.
  uint32_t on429(int64_t nowMs, int64_t nowEpochS, bool quota, uint32_t retryAfterS);
  // Development builds only (POST /dev/hold): holds like a plain 429 with this Retry-After (saved, shown, followed by
  // the ramp), but it is not a real hold: it never escalates, and a later 429 is judged against the last real hold
  // only. Returns the hold it starts, in s; storedForm() has changed.
  uint32_t devHold(int64_t nowMs, int64_t nowEpochS, uint32_t retryAfterS);

  // ms until anything may be sent to Spotify; 0 when free (saturates below UINT32_MAX).
  uint32_t holdRemainingMs(int64_t nowMs) const;
  // The shortest interval between checks allowed now (0: no floor), and whether extra checks (song end,
  // re-checks, follow-ups) are allowed.
  uint32_t floorMs(int64_t nowMs) const;
  bool extrasAllowed(int64_t nowMs) const { return mode(nowMs) == LimitMode::Normal; }
  LimitMode mode(int64_t nowMs) const;
  LimitReadout readout(int64_t nowMs) const;
  uint32_t lastHour(int64_t nowMs) const { return sum(nowMs, 6); }
  uint32_t lastDay(int64_t nowMs) const { return sum(nowMs, BUCKETS); }

  std::string storedForm() const;

 private:
  static constexpr int BUCKETS = 144;
  static constexpr int64_t BUCKET_MS = 600000;

  struct Span {  // a saved end time: untilS on the wall clock (0: not known), lenS left when it was saved
    int64_t untilS = 0;
    uint32_t lenS = 0;
  };

  uint32_t sum(int64_t nowMs, int buckets) const;
  uint32_t startHold(int64_t nowMs, int64_t nowEpochS, bool quota, uint32_t retryAfterS, bool dev);
  bool held(int64_t nowMs) const { return hasHold_ && nowMs < holdEndMs_; }
  bool slow(int64_t nowMs) const { return hasSlow_ && nowMs < slowUntilMs_; }
  bool ramping(int64_t nowMs) const;
  bool capped(int64_t nowMs) const;
  static Span spanFor(int64_t endMs, int64_t nowMs, int64_t nowEpochS);

  // Monotonic timeline.
  bool hasHold_ = false;
  int64_t holdEndMs_ = 0;
  bool hasSlow_ = false;
  int64_t slowUntilMs_ = 0;
  bool hasLastAt_ = false;
  int64_t lastAtMs_ = 0;
  bool waitingForClock_ = false;  // restored times not yet put on the wall clock
  // The hold on the timeline came from devHold(); then hasRealEnd_ / realEndMs_ keep the end of the real hold before
  // it, the one a 429 is judged against. Not saved: after a restart a saved development hold counts as real.
  bool devHeld_ = false;
  bool hasRealEnd_ = false;
  int64_t realEndMs_ = 0;
  uint32_t hits_ = 0;

  // Saved record.
  Span hold_, slow_;
  LimitKind lastKind_ = LimitKind::None;
  uint32_t lastRetryAfterS_ = 0;
  int64_t lastAtS_ = 0;

  uint16_t buckets_[BUCKETS] = {};
  bool haveBucket_ = false;
  int64_t newestBucket_ = 0;
};
