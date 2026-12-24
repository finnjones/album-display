#pragma once
#include <stdint.h>

#include "core/clock_policy.h"
#include "hw/shared_state.h"

// The clock on the device, when the display is off or nothing is playing: owns the panel while core/clock_policy
// says so, draws the face from the main loop row by row (panel::drawFrame, no frame copy, no heap) at the clock's
// own brightness (the display's, when it shows because nothing plays), and runs the 10 s preview. The setup show, the setup code and updates take the panel from it; it never takes
// the panel from them. Every access to the module's state, from either task, is under panel::Lock (taken
// before SharedState::mutex); owns() reads an atomic mirror instead.
namespace off_clock_hw {

void begin(SharedState& state);

// Main loop, every pass, after setup_show_hw::loop. Takes panel::Lock: call it with no SharedState lock
// held. showOwns: setup_show_hw::loop's answer; setupMode: the setup code's rule from the last tick().
// Returns true while the clock owns the panel: the caller must then draw nothing and leave brightness
// alone. nowMs is not used: the module reads millis() under the panel lock, as beforeCover() does.
bool loop(uint32_t nowMs, bool showOwns, bool setupMode);

// Any task, any lock: takes no lock.
bool owns();

// Any task, no SharedState lock held (takes panel::Lock): the display has been switched on, or music plays again, and
// the clock is fading out. The cover's redraw from flash is asked for as the fade ends.
bool leaving();

enum class Preview { Started, Busy, ClockNotSet };
// Main loop task (web handler), no SharedState lock held. Shows the clock for CLOCK_PREVIEW_MS from now
// (a second call restarts the time). Busy: the setup hotspot is up, the setup show or its replay runs,
// or an update is active. ClockNotSet: the display does not know the time.
Preview startPreview();

// Spotify task, panel::Lock held, just before it would draw a cover. Free: draw as today. EndsPreview: the
// preview has been ended and the panel set to brightness 0; draw, then call coverDrawn(). Hidden: do not
// draw (publish the cover only; the panel is repainted from flash when the clock leaves).
CoverGate beforeCover();
// panel::Lock held: sets the cover brightness if the power decision is on.
void coverDrawn();

// Main loop task (web API, ArduinoOTA), no SharedState lock held: an update is starting. If the clock owns
// the panel it leaves at once, blanks it and sets the brightness tick() would set during an update.
void onUpdateStarted();

}  // namespace off_clock_hw
