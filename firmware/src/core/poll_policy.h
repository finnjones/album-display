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
// then 1 s while playing, 2 s otherwise (nothing playing or paused).
// The 1 s / 2 s figures are intervals between poll STARTS; see nextPollDelayAfterMs.
uint32_t nextPollDelayMs(const PollInputs& in);

// Smallest wait between two polls, so the Spotify task always yields.
constexpr uint32_t MIN_GAP_MS = 250;

// The wait to apply after a poll that took elapsedMs so that polls are intervalMs apart start to
// start, but never less than MIN_GAP_MS. NO_POLL passes through.
uint32_t delayAfterPollMs(uint32_t intervalMs, uint32_t elapsedMs);

// nextPollDelayMs with the start-to-start correction, applied only to the steady playing/idle
// interval. Retry-After and error backoff are waits after a failure and are never shortened.
uint32_t nextPollDelayAfterMs(const PollInputs& in, uint32_t elapsedMs);

// A wake (the link came back, or traffic resumed after a quiet spell) cuts the wait only when that wait is an
// error backoff; never a Retry-After hold.
bool wakeCutsWait(uint8_t consecutiveErrors, bool rateHold);
