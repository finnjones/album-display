#include "check_planner.h"

#include <algorithm>

#include "poll_policy.h"

void CheckPlanner::restart(int64_t nowMs, PhoneLink& phone, const LimitNow& lim) {
  phone.resetTrust();
  standing_ = phone.standing(nowMs);  // a link that ended meanwhile needs no check of its own
  schedule_.restart(nowMs);
  nextAtMs_ = notBeforeFloor(nowMs, lastRequestMs_, lim.floorMs);
  inBackoff_ = false;
  why_ = "none";
}

void CheckPlanner::notReady() { recheck_ = PhoneRecheck(); }

void CheckPlanner::cutBackoff(int64_t nowMs, const LimitNow& lim) {
  nextAtMs_ = notBeforeFloor(nowMs, lastRequestMs_, lim.floorMs);
  inBackoff_ = false;
  why_ = "none";
}

void CheckPlanner::sooner(int64_t atMs, const char* why) {
  if (atMs >= nextAtMs_) return;
  nextAtMs_ = atMs;
  why_ = why;
}

int64_t CheckPlanner::dueAtMs(int64_t nowMs, PhoneLink& phone, const LimitNow& lim) {
  const bool missedEnd = phone.takeMissedEnd(nowMs);
  const Standing before = standing_;
  standing_ = phone.standing(nowMs);
  if (!inBackoff_) {
    // Moves nextAtMs_ once, at the change, so asking again gives the same time.
    const int64_t atOnce = notBeforeFloor(nowMs, lastRequestMs_, lim.floorMs);
    if (missedEnd) {
      sooner(atOnce, "phone missed a song end");
    } else if (before != Standing::Off && standing_ == Standing::Off) {
      sooner(atOnce, "rhythm");
    } else if (before == Standing::Trusted && standing_ == Standing::Watched) {
      // Not at once: a phone whose output flips back and forth must not add checks.
      sooner(notBeforeFloor(lastRequestMs_ + PollSchedule::PLAYING_MS, lastRequestMs_, lim.floorMs), "rhythm");
    }
  }
  // takeMissedEnd() says so only once: whichever check is next does for it, the backoff's too.
  if (missedEnd) schedule_.expectSongEnd(nextAtMs_);

  const int64_t phoneAtMs = phone.checkDueAtMs(nowMs);
  // With the phone's picture up and requests short (slow, capped), the usual checks do for the phone's own.
  if (phoneAtMs < 0 || inBackoff_ || !(phone.coverMissing() || lim.extras)) return nextAtMs_;
  return std::min(nextAtMs_, notBeforeFloor(phoneAtMs, lastRequestMs_, lim.floorMs));
}

void CheckPlanner::started(int64_t nowMs, PhoneLink& phone) {
  if (phone.checkStarted(nowMs)) recheck_.asked();  // Spotify may still be behind the phone
}

void CheckPlanner::finished(int64_t nowMs, const CheckDone& c, const NowPlaying& np, PhoneLink& phone,
                            const LimitNow& lim) {
  lastRequestMs_ = c.lastRequestMs;
  bool settled = false;  // Spotify has the phone's album, or the phone has a newer one, which gets its own check
  if (c.answered) {
    schedule_.onReply(c.startMs, c.endMs, np);
    const SpotifyAnswer a = answerOf(np);
    phone.spotifyAnswered(c.endMs, a, c.shown);
    settled = !phone.checkDone() || phone.matches(a);
  } else if (c.errors > 0 || lim.heldMs > 0) {
    phone.spotifyFailed();
  }
  // Trust lost by this answer is planned for here. A link that ended during the check is left to dueAtMs().
  if (phone.live(nowMs)) standing_ = phone.standing(nowMs);

  inBackoff_ = false;
  const uint32_t backupMs = phone.backupMs(nowMs);
  if (c.answered && backupMs > 0) {
    nextAtMs_ = c.lastRequestMs + backupMs;
    why_ = "phone backup";
  } else if (c.answered) {
    // Also when a recently-played after the answer failed (errors > 0): the next cycle tries that one first. Start to
    // start, from when the currently-playing request went out: a cover download does not push the next check out.
    nextAtMs_ = schedule_.plan(lim.floorMs, lim.extras);
    switch (schedule_.plannedKind()) {
      case PollSchedule::Kind::SongEnd: why_ = "song end"; break;
      case PollSchedule::Kind::Recheck: why_ = "re-check"; break;
      case PollSchedule::Kind::FollowUp: why_ = "follow-up"; break;
      default: why_ = "rhythm"; break;
    }
  } else if (c.errors > 0) {
    nextAtMs_ = nowMs + errorBackoffMs(c.errors);
    inBackoff_ = true;
    why_ = "backoff";
  } else {
    nextAtMs_ = nowMs + PollSchedule::PLAYING_MS;  // no answer and no error: an update began, or a hold
    why_ = "none";
  }
  const int64_t recheckAtMs =
      recheck_.afterCheck(c.startMs, c.answered, settled, lim.heldMs, lastRequestMs_, lim.floorMs);
  if (recheckAtMs >= 0) sooner(recheckAtMs, "phone re-check");
  nextAtMs_ = std::max(notBeforeFloor(nextAtMs_, lastRequestMs_, lim.floorMs), nowMs + (int64_t)MIN_GAP_MS);
}

void CheckPlanner::failed(int64_t nowMs, uint8_t errors, const LimitNow& lim) {
  lastRequestMs_ = nowMs;  // when the cycle's requests went out is not known, but it was no later
  nextAtMs_ = notBeforeFloor(nowMs + errorBackoffMs(errors), lastRequestMs_, lim.floorMs);
  inBackoff_ = true;
  why_ = "backoff";
}
