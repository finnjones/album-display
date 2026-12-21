#pragma once
#include <stdint.h>

#include <string>

#include "hw/shared_state.h"

// Runs the setup show (core/setup_show.h) on the device: feeds it the provisioning and link events,
// draws its frames from the main loop, and hands the first cover over to the panel when the slide ends.
// Every access to the show and to the cover pointers below, from either task, is under panel::Lock
// (taken before SharedState::mutex), and every call into the show uses a millis() value read after
// that lock was taken, so the show's clock never runs backwards between the two tasks.
namespace setup_show_hw {

void begin(SharedState& state);

// Main loop, every iteration. Takes panel::Lock: call it with no SharedState lock held. Feeds events to
// the show, and while it is drawing, draws one frame when 33 ms have passed since the last. Returns true
// while the show owns the panel: the caller must then draw nothing and leave brightness alone. nowMs is
// not used: the show is driven by a millis() read after the panel lock is taken.
bool loop(uint32_t nowMs);

// Any task, with any lock held: takes no lock (it reads an atomic that the functions below refresh).
// Needle drop to the end of Lit: the display counts as on.
bool forcesOn();

// Any task, any lock held: takes no lock. True while the show is neither Idle nor Done, or (development
// builds) a replay is on, its code phase included.
bool busy();

// Spotify task only. Takes panel::Lock (never call it with the SharedState lock held). Offers the first
// cover for the sleeve slide and blocks, at most 6000 ms, until the panel holds exactly this cover and
// it has been published (hasCover, coverId, title), then returns true. Returns false when the show did
// not take it, gave up at the 6000 ms cap, or a firmware update or a power command ended the show
// during the hand-off; the caller then draws and publishes it as before. px, id and title must stay
// valid until this returns.
bool presentCover(const uint16_t* px, const std::string& id, const std::string& title);

// Main loop task (web API, ArduinoOTA). Each takes panel::Lock: call with no SharedState lock held.
void onUpdateStarted();
void onPowerCommand();   // main loop task (web API)

#ifdef DEV_LOG_KEY
// Development builds only. Main loop task (web API): takes panel::Lock, so call it with no SharedState
// lock held. Starts a replay of the setup show on a display that is already set up: the code for 2000 ms,
// then scripted events (join OK at +1000 ms after the swirl starts, or with fail a failed join at +3000;
// the link at +8000), and the saved cover slides in at the end. While a replay runs the real provisioning
// and link inputs are ignored. It ends (show forced to Done, no 2 minute Lit) when the sleeve finishes,
// the show times out or an update starts; a failed run ends when the record has stopped, and the panel
// is left for tick() to repaint. Returns false, and starts nothing, when a show or replay is running, the
// setup hotspot is up, an update is in progress, or there is no setup code to draw.
bool startReplay(bool fail);

#endif
}  // namespace setup_show_hw
