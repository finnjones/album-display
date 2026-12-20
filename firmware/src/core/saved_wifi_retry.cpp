#include "saved_wifi_retry.h"

void SavedWifiRetry::restart(uint32_t nowMs) {
  lastTryAt_ = nowMs;
  paused_ = phone_;
  pausedAt_ = nowMs;
  leave_ = false;
}

RetryAction SavedWifiRetry::step(uint32_t nowMs, const HotspotNow& in) {
  if (in.detailsOk) return RetryAction::None;
  if (in.detailsPending) {
    // Signed: they can have come after the caller read the time for this pass.
    const bool late = (int32_t)(nowMs - in.detailsAt) >= (int32_t)DETAILS_LIMIT_MS;
    return late ? RetryAction::DropDetails : RetryAction::None;
  }
  if (in.savedBlank) return RetryAction::PutBack;
  if (in.online) return RetryAction::None;

  if (in.phoneJoined && !phone_) {
    paused_ = leave_ = true;
    pausedAt_ = nowMs;
  }
  phone_ = in.phoneJoined;
  if (!phone_) paused_ = leave_ = false;
  if (leave_ && nowMs - lastTryAt_ >= ATTEMPT_MS) {
    leave_ = false;
    return RetryAction::Leave;
  }
  if (paused_ && nowMs - pausedAt_ >= PHONE_PAUSE_MS) paused_ = false;
  if (paused_ || nowMs - lastTryAt_ < SAVED_WIFI_RETRY_MS) return RetryAction::None;
  lastTryAt_ = nowMs;
  return RetryAction::Join;
}
