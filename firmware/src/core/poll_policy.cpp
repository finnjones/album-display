#include "poll_policy.h"

namespace {
constexpr uint32_t PLAYING_MS = 1000;
constexpr uint32_t IDLE_MS = 2000;
constexpr uint32_t BACKOFF_BASE_MS = 30000;
constexpr uint32_t BACKOFF_MAX_MS = 300000;
}  // namespace

uint32_t nextPollDelayMs(const PollInputs& in) {
  if (!in.panelOn) return NO_POLL;
  if (in.retryAfterS > 0) {
    const uint64_t ms = static_cast<uint64_t>(in.retryAfterS) * 1000;
    return ms < NO_POLL ? static_cast<uint32_t>(ms) : NO_POLL - 1;
  }
  if (in.consecutiveErrors > 0) {
    // min(30000 << (n-1), 300000), doubling only until the cap so it cannot overflow.
    uint32_t ms = BACKOFF_BASE_MS;
    for (uint8_t i = 1; i < in.consecutiveErrors && ms < BACKOFF_MAX_MS; ++i) ms *= 2;
    return ms < BACKOFF_MAX_MS ? ms : BACKOFF_MAX_MS;
  }
  return in.lastState == PlayState::Playing ? PLAYING_MS : IDLE_MS;
}

uint32_t delayAfterPollMs(uint32_t intervalMs, uint32_t elapsedMs) {
  if (intervalMs == NO_POLL) return NO_POLL;
  const uint32_t ms = elapsedMs < intervalMs ? intervalMs - elapsedMs : 0;
  return ms > MIN_GAP_MS ? ms : MIN_GAP_MS;
}

uint32_t nextPollDelayAfterMs(const PollInputs& in, uint32_t elapsedMs) {
  const uint32_t ms = nextPollDelayMs(in);
  if (ms == NO_POLL || in.retryAfterS > 0 || in.consecutiveErrors > 0) return ms;
  return delayAfterPollMs(ms, elapsedMs);
}

bool wakeCutsWait(uint8_t consecutiveErrors, bool rateHold) { return consecutiveErrors > 0 && !rateHold; }
