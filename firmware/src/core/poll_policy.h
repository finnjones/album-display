#pragma once
#include <stdint.h>
#include "spotify_parse.h"

// How long to wait before the next Spotify poll. Pure logic, no Arduino.

struct PollInputs {
  bool panelOn;
  PlayState lastState;
  uint8_t consecutiveErrors;
  uint32_t retryAfterS;  // from the last 429, 0 if none
};

constexpr uint32_t NO_POLL = UINT32_MAX;

// Panel off -> NO_POLL; Retry-After wins; then error backoff 30 s doubling to 5 min;
// then 5 s while playing, 30 s otherwise.
uint32_t nextPollDelayMs(const PollInputs& in);
