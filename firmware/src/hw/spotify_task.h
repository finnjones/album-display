#pragma once
#include "config.h"
#include "shared_state.h"

// The Spotify worker: a FreeRTOS task pinned to core 0 (the main loop runs on core 1). It is the
// only code that touches SpotifyService, HTTPS, the JPEG decoder and the cover files' writer, and
// the only code that draws covers on the panel. Every large transient buffer (JPEG, decode,
// resample, blob) is allocated here while no TLS session is open, and freed before the next
// request.
//
// It restores the saved cover at start, then:
//  - applies link/unlink requests queued in SharedState by web_api (wiping the pending secrets),
//    and redraws the saved cover when the main loop asks (coverReloadPending);
//  - while online, linked and the panel is on, polls currently-playing on the poll_policy timing
//    (an immediate poll when the panel wakes, Wi-Fi returns or a link is made), calls
//    recently-played per RecentPolicy, and swaps in a new cover when the album changes;
//  - keeps SharedState.link, hasCover/coverId/title and lastError current.
namespace spotify_task {

// Call once from setup(), after panel::begin() and with state.mutex created.
void start(SharedState& state);

// Main loop task, every iteration: whether the setup show owns the panel (setup_show_hw::loop). With
// HOLD_SPOTIFY_CONNECTION the task closes its held connection while the show runs; otherwise this does
// nothing.
#if HOLD_SPOTIFY_CONNECTION
void setShowRunning(bool running);
#else
inline void setShowRunning(bool) {}
#endif

}  // namespace spotify_task
