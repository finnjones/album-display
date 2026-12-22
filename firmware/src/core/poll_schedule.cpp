#include "poll_schedule.h"

namespace {
constexpr uint32_t PAUSED_FIRST_MS = 30000, PAUSED_LATER_MS = 60000;
constexpr int64_t PAUSED_FIRST_FOR_MS = 10 * 60000;
constexpr uint32_t NOTHING_FIRST_MS = 30000, NOTHING_MIDDLE_MS = 60000, NOTHING_LATER_MS = 120000;
constexpr int64_t NOTHING_FIRST_FOR_MS = 5 * 60000, NOTHING_MIDDLE_UNTIL_MS = 30 * 60000;
// A check that went out this long after its planned time is read as an ordinary check (something else held it
// up, such as an error backoff), so a late song-end check does not start the re-check steps.
constexpr int64_t PLAN_TOLERANCE_MS = 5000;
constexpr uint8_t RECHECKS_USED_UP = 3;
}  // namespace

void PollSchedule::restart(int64_t nowMs) {
  stateSinceMs_ = nowMs;
  haveReply_ = false;
  lastStartMs_ = lastEndMs_ = nowMs;
  // A different song after a wake or a wait is not a skip, and the re-check steps belong to the old song.
  itemId_.clear();
  rechecks_ = 0;
  followUp_ = false;
  planned_ = false;
  plannedKind_ = Kind::Ordinary;
}

void PollSchedule::onReply(int64_t startMs, int64_t endMs, const NowPlaying& np) {
  Kind kind = Kind::Ordinary;
  if (planned_ && startMs >= plannedAtMs_ && startMs - plannedAtMs_ <= PLAN_TOLERANCE_MS) kind = plannedKind_;
  planned_ = false;

  const PlayState prevState = state_;
  if (np.state != state_) {
    state_ = np.state;
    stateSinceMs_ = endMs;
  }
  followUp_ = false;
  songEndAtMs_ = -1;
  if (np.state == PlayState::Playing) {
    const bool timesUsable = np.durationMs > 0 && np.progressMs >= 0 && np.progressMs <= np.durationMs;
    const int64_t remaining = timesUsable ? np.durationMs - np.progressMs : -1;
    const bool sameSong = !np.itemId.empty() && np.itemId == itemId_ && prevState == PlayState::Playing;
    if (!sameSong) {
      rechecks_ = 0;
      // A new song found by an ordinary check (or a follow-up), not by one timed for the last song's end: most
      // likely a skip, and skips come in runs.
      followUp_ = (kind == Kind::Ordinary || kind == Kind::FollowUp) && prevState == PlayState::Playing &&
                  !itemId_.empty() && !np.itemId.empty();
    } else if (remaining > (int64_t)REARM_MS) {
      rechecks_ = 0;  // played again or moved back: there is a new end to wait for
    } else if (kind == Kind::SongEnd || kind == Kind::Recheck) {
      if (rechecks_ < RECHECKS_USED_UP) rechecks_++;  // it should have ended, but Spotify still has it
    }
    if (remaining >= 0) songEndAtMs_ = endMs + remaining;
  } else {
    rechecks_ = 0;
  }
  itemId_ = np.state == PlayState::Nothing ? std::string() : np.itemId;
  haveReply_ = true;
  lastStartMs_ = startMs;
  lastEndMs_ = endMs;
}

uint32_t PollSchedule::baseMs() const {
  const int64_t since = lastEndMs_ - stateSinceMs_;
  switch (state_) {
    case PlayState::Playing:
      return PLAYING_MS;
    case PlayState::Paused:
      return since < PAUSED_FIRST_FOR_MS ? PAUSED_FIRST_MS : PAUSED_LATER_MS;
    default:
      if (since < NOTHING_FIRST_FOR_MS) return NOTHING_FIRST_MS;
      return since < NOTHING_MIDDLE_UNTIL_MS ? NOTHING_MIDDLE_MS : NOTHING_LATER_MS;
  }
}

void PollSchedule::expectSongEnd(int64_t atMs) {
  planned_ = true;
  plannedAtMs_ = atMs;
  plannedKind_ = Kind::SongEnd;
}

int64_t PollSchedule::plan(uint32_t floorMs, bool extras) {
  plannedKind_ = Kind::Ordinary;
  if (!haveReply_) {
    planned_ = false;
    return lastStartMs_;  // the restart time: check at once
  }
  const uint32_t base = baseMs() > floorMs ? baseMs() : floorMs;
  int64_t at = lastStartMs_ + base;
  Kind kind = Kind::Ordinary;
  auto sooner = [&](int64_t t, Kind k) {
    if (t < at) {
      at = t;
      kind = k;
    }
  };
  if (extras && state_ == PlayState::Playing) {
    if (followUp_) sooner(lastEndMs_ + FOLLOW_UP_MS, Kind::FollowUp);
    if (rechecks_ == 1) {
      sooner(lastEndMs_ + RECHECK1_MS, Kind::Recheck);
    } else if (rechecks_ == 2) {
      sooner(lastEndMs_ + RECHECK2_MS, Kind::Recheck);
    } else if (rechecks_ == 0 && songEndAtMs_ >= 0) {
      sooner(songEndAtMs_ + SONG_END_SLACK_MS, Kind::SongEnd);
    }
  }
  const int64_t earliest = lastEndMs_ + MIN_AFTER_REPLY_MS;
  if (at < earliest) at = earliest;
  planned_ = true;
  plannedAtMs_ = at;
  plannedKind_ = kind;
  return at;
}
