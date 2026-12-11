#pragma once
#include <stdint.h>

#include "core/show_render.h"

// The setup show's state machine: turns time and events into a show_render::Scene. Pure logic, no
// Arduino, no heap, no virtuals. The main loop calls advance(nowMs) once per frame and then reads
// state(), scene() and brightnessPct() with the same nowMs. Behaviour is the table in
// docs/superpowers/specs/2026-12-10-setup-show-design.md. All times are millis() values and every
// comparison is a uint32_t difference, so it survives millis() wrap-around.
namespace setup_show {

enum class State : uint8_t {
  Idle, Swirl, Joining, Online, Waiting, NeedleDrop, Playing, Sleeve, Lit, WindDown, FadeOut, Done
};
enum class Link : uint8_t { None, Linked, Rejected };

// "idle", "swirl", "joining", "online", "waiting", "needle_drop", "playing", "sleeve", "lit",
// "wind_down", "fade_out", "done".
const char* name(State s);

class Show {
 public:
  // Events. Safe in any state; each is acted on, remembered or ignored as the spec's table and rules say.
  // Events are remembered and animations are not cut short: a transition happens when the current
  // state's minimum time is over and its new clock starts then, or when the event was noticed if later.
  void credsReceived(uint32_t nowMs);  // Idle: Swirl begins now
  void joinOk();                       // remembered until Joining has run its 1000 ms minimum
  void joinFailed();                   // (Task 4)
  void setLink(Link l);                // level, sampled by advance()
  bool offerCover(uint32_t nowMs);     // true = held for the slide (Task 4 completes the rules)
  void abandonCover(uint32_t nowMs);   // (Task 4)
  void powerCommand(uint32_t nowMs);   // (Task 4)
  void updateStarted();                // (Task 4)

  // Time-driven transitions. Call once per frame, and before reading anything below.
  void advance(uint32_t nowMs);

  State state() const { return state_; }
  // Swirl, Joining, Online, Waiting, NeedleDrop, Playing, Sleeve, WindDown, FadeOut: the show draws
  // every frame and sets brightness.
  bool drawing() const;
  // NeedleDrop, Playing, Sleeve, Lit: the display counts as on for Spotify polling and the panel.
  bool forcesOn() const;
  show_render::Scene scene(uint32_t nowMs) const;
  // Swirl: rises from SETUP_BRIGHTNESS_PCT to max(savedPct, SETUP_BRIGHTNESS_PCT) in step with
  // scene().swirl; every other state: that value.
  uint8_t brightnessPct(uint32_t nowMs, uint8_t savedPct) const;

 private:
  void enter(State s, uint32_t atMs);

  State state_ = State::Idle;
  Link link_ = Link::None;
  bool joinOk_ = false;       // joinOk() seen, not yet consumed
  bool joinStamped_ = false;  // joinMs_ holds the advance() time that first saw it
  bool linkStamped_ = false;  // linkMs_ likewise, for link_ == Linked
  bool coverHeld_ = false;    // offerCover() accepted; coverMs_ is when
  uint32_t stateStart_ = 0;   // when the current state's clock started
  uint32_t swirlStart_ = 0;   // the show's clock (u = now - swirlStart_); rebased by whole turns
  uint32_t joinMs_ = 0;
  uint32_t linkMs_ = 0;
  uint32_t coverMs_ = 0;
};

static_assert(sizeof(Show) <= 64, "Show must stay small");

}  // namespace setup_show
