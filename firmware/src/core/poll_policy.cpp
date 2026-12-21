#include "poll_policy.h"

namespace {
constexpr uint32_t BACKOFF_BASE_MS = 30000;
constexpr uint32_t BACKOFF_MAX_MS = 300000;
}  // namespace

uint32_t errorBackoffMs(uint8_t consecutiveErrors) {
  // min(30000 << (n-1), 300000), doubling only until the cap so it cannot overflow.
  uint32_t ms = BACKOFF_BASE_MS;
  for (uint8_t i = 1; i < consecutiveErrors && ms < BACKOFF_MAX_MS; ++i) ms *= 2;
  return ms < BACKOFF_MAX_MS ? ms : BACKOFF_MAX_MS;
}

bool wakeCutsWait(uint8_t consecutiveErrors) { return consecutiveErrors > 0; }
