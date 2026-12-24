#pragma once
#include <stdint.h>

// When the clock (off mode, or nothing playing) owns the panel, how it fades, how fast it redraws, and what happens when a
// cover arrives while it shows. Pure logic: no Arduino, no heap, no virtuals. All times are millis()
// values and every comparison is a uint32_t difference, so it survives millis() wrap-around.

constexpr uint32_t CLOCK_FADE_IN_MS = 800, CLOCK_FADE_OUT_MS = 400, CLOCK_PREVIEW_MS = 10000;
constexpr uint8_t CLOCK_MIN_BRIGHTNESS_PCT = 1;  // may be raised by the Task 6 device check

struct ClockPanelInputs {
  bool enabled = false, previewing = false, powerOn = false, clockSynced = false;
  bool idle = false;  // the clock when nothing is playing is on, and nothing has played for its wait
  bool setupMode = false, showOwns = false, updateActive = false, bootCoverDone = false;
};

// Someone else has the panel (setup code, setup show, update): the clock leaves at once and touches nothing.
bool clockTaken(const ClockPanelInputs& in);
// (previewing || (powerOn ? idle : enabled)) && clockSynced && bootCoverDone && !clockTaken(in)
bool clockWanted(const ClockPanelInputs& in);

// Fade state machine. fade() and fading() are computed from the stored start time and level, so they
// are right even if step() has not run since; step() settles finished fade-ins and reports fade-outs.
class ClockRun {
 public:
  enum class Event : uint8_t { None, Started, Ended };  // Ended: a fade-out finished; the caller blanks the panel
  Event step(uint32_t nowMs, bool wanted, bool taken);
  void drop();                          // leave at once, no event (a cover or an update takes the panel)
  bool owns() const { return state_ != State::Idle; }  // fading in, showing or fading out
  bool fading(uint32_t nowMs) const;
  uint8_t fade(uint32_t nowMs) const;   // 0-255; 0 when not owning

 private:
  enum class State : uint8_t { Idle, FadingIn, Showing, FadingOut };
  uint32_t durationMs() const;          // of the fade now running, from startLevel_
  void begin(State s, uint32_t nowMs, uint8_t level);
  State state_ = State::Idle;
  uint8_t startLevel_ = 0;
  uint32_t startMs_ = 0;
};

uint32_t clockFrameMs(uint8_t second, bool fading);  // 33 when second < 3 or fading, else 66
uint8_t clockBrightnessPct(uint8_t setting);         // max(setting, CLOCK_MIN_BRIGHTNESS_PCT), capped at 100
// The brightness while the clock is wanted: the display's own (coverPct) on an idle display that is on, else the
// clock's (clockPct). The caller keeps the last one through a fade-out: a dim night clock must not flash bright then.
uint8_t clockPanelPct(const ClockPanelInputs& in, uint8_t clockPct, uint8_t coverPct);

enum class CoverGate : uint8_t { Free, EndsPreview, Hidden };
// Free: the clock does not own the panel. EndsPreview: a preview is showing; it ends and the cover is drawn.
// Hidden: the clock shows because the display is off or nothing plays; the cover is not drawn now.
CoverGate coverGate(bool clockOwns, bool previewing, bool powerOn, bool idle);

// The display is on again, or music plays again, but the clock still has the panel (its fade-out): the cover is redrawn
// right after. Never while idle: the clock stays then, and the Spotify checks go on under it.
bool clockLeaving(bool clockOwns, bool previewing, bool powerOn, bool idle);
