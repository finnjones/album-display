#include "link_watch.h"

void LinkWatch::moveQuietStart(uint32_t nowMs) {
  quietStart_ = nowMs;
  failures_ = 0;
}

void LinkWatch::onJoined(uint32_t nowMs) {
  wake_ = true;
  moveQuietStart(nowMs);
}

void LinkWatch::onProof(uint32_t nowMs) {
  if (nowMs - quietStart_ >= WAKE_QUIET_MS) wake_ = true;
  everProof_ = true;
  lastProof_ = nowMs;
  moveQuietStart(nowMs);
}

void LinkWatch::onFailure(uint32_t) {
  if (failures_ < UINT8_MAX) failures_++;
}

void LinkWatch::onProbeDone(uint32_t nowMs, bool answered) {
  probeInFlight_ = false;
  if (answered) {
    probeEverOk_ = true;
    onProof(nowMs);
  } else if (probeEverOk_) {
    onFailure(nowMs);
  }
}

void LinkWatch::onProbeSkipped() { probeInFlight_ = false; }

// The trigger for a re-join is met: takes it when the wait since the previous one is over.
bool LinkWatch::rejoinIfDue(uint32_t nowMs) {
  lastTriggerMet_ = nowMs;
  triggerSeen_ = true;
  if (rejoins_ != 0 && nowMs - lastRejoin_ < REJOIN_GAP_MS[level_]) return false;
  rejoins_++;
  lastRejoin_ = nowMs;
  if (level_ < 2) level_++;
  moveQuietStart(nowMs);
  return true;
}

LinkAction LinkWatch::step(uint32_t nowMs, bool joined, bool blocked, bool waitingForAddress) {
  if (!joined) {
    const bool waiting = waitingForAddress && !blocked && rejoins_ != 0;
    return waiting && rejoinIfDue(nowMs) ? LinkAction::Rejoin : LinkAction::None;
  }
  if (blocked) {
    moveQuietStart(nowMs);
    return LinkAction::None;
  }
  bool trigger = nowMs - quietStart_ >= REJOIN_QUIET_MS && failures_ >= REJOIN_MIN_FAILURES;
  if (level_ > 0 && !(triggerSeen_ && nowMs - lastTriggerMet_ < REJOIN_CALM_MS)) level_ = 0;
  if (trigger && rejoinIfDue(nowMs)) return LinkAction::Rejoin;
  if (!probeInFlight_ && nowMs - quietStart_ >= PROBE_QUIET_MS &&
      (!probedYet_ || nowMs - lastProbeStart_ >= PROBE_GAP_MS)) {
    probeInFlight_ = true;
    probedYet_ = true;
    lastProbeStart_ = nowMs;
    return LinkAction::Probe;
  }
  return LinkAction::None;
}

bool LinkWatch::takeWakePoll() {
  bool w = wake_;
  wake_ = false;
  return w;
}
