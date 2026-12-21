#pragma once
#include <stdint.h>

// Waits around Spotify polls that are not part of the check schedule (core/poll_schedule.h) or of Spotify's
// limits (core/spotify_limit.h). Pure logic, no Arduino.

// The wait after consecutiveErrors network failures in a row (1 or more): 30 s doubling to 5 min.
uint32_t errorBackoffMs(uint8_t consecutiveErrors);

// Smallest wait between two polls, so the Spotify task always yields.
constexpr uint32_t MIN_GAP_MS = 250;

// A wake (the link came back, or traffic resumed after a quiet spell) cuts the wait only when that wait is an
// error backoff. (A Spotify hold is not a wait here: while it lasts the task does not poll at all.)
bool wakeCutsWait(uint8_t consecutiveErrors);
