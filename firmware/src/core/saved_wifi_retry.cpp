#include "saved_wifi_retry.h"

void SavedWifiRetry::restart(uint32_t nowMs) {
  lastTryAt_ = nowMs;
  paused_ = phone_;
  pausedAt_ = nowMs;
}

RetryAction SavedWifiRetry::step(uint32_t nowMs, bool phoneJoined) {
  const bool arrived = phoneJoined && !phone_;
  phone_ = phoneJoined;
  if (arrived) {
    paused_ = true;
    pausedAt_ = nowMs;
    return RetryAction::Leave;
  }
  if (!phoneJoined || nowMs - pausedAt_ >= PHONE_PAUSE_MS) paused_ = false;
  if (paused_ || nowMs - lastTryAt_ < SAVED_WIFI_RETRY_MS) return RetryAction::None;
  lastTryAt_ = nowMs;
  return RetryAction::Join;
}
