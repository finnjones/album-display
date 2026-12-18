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

// Spotify task only. Takes panel::Lock (never call it with the SharedState lock held). Offers the first
// cover for the sleeve slide and blocks, at most 6000 ms, until the panel holds exactly this cover and
// it has been published (hasCover, coverId, title), then returns true. Returns false when the show did
// not take it or gave up; the caller then draws and publishes it as before. px, id and title must stay
// valid until this returns.
bool presentCover(const uint16_t* px, const std::string& id, const std::string& title);

// Main loop task (web API, ArduinoOTA). Each takes panel::Lock: call with no SharedState lock held.
void onUpdateStarted();
void onPowerCommand();   // main loop task (web API)

}  // namespace setup_show_hw
