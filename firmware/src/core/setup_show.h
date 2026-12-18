#pragma once
#include <stdint.h>

#include "core/show_render.h"

// The setup show's state machine: turns time and events into a show_render::Scene. Pure logic, no
// Arduino, no heap, no virtuals. The main loop calls advance(nowMs) on every loop iteration (offerCover,
// abandonCover and powerCommand call it too) and then reads state(), scene() and
// brightnessPct() with the same nowMs. Behaviour is the table in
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
  void joinFailed();                   // Swirl: Wind down once Swirl is over; Joining: Wind down at once
  void setLink(Link l);                // level, sampled by advance()
  // true = held for the slide: only in Needle drop or Playing. In Swirl..Waiting, Wind down and Fade out
  // it returns false and ends the show (Done); in Idle, Sleeve, Lit and Done, false and no change.
  bool offerCover(uint32_t nowMs);
  void abandonCover(uint32_t nowMs);   // Needle drop, Playing or Sleeve with a cover held: Lit, starting now
  void powerCommand(uint32_t nowMs);   // Lit: Done
  void updateStarted();                // any state but Idle: Done at once, cover dropped
  // offerCover, abandonCover and powerCommand are called from another thread between frames: each
  // first brings the state up to date to nowMs (as advance would), then acts at nowMs.

  // Time-driven transitions. Called on every main-loop iteration, and from offerCover,
  // abandonCover and powerCommand; call it before reading anything below.
  void advance(uint32_t nowMs);

  State state() const { return state_; }
  // True from a successful offerCover until the state leaves Sleeve (to Lit, or Done by updateStarted).
  bool holdsCover() const;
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
  void beginShow(uint32_t atMs);
  void beginWindDown(uint32_t atMs);
  void beginFadeOut(uint32_t atMs, bool fromPlaying);

  State state_ = State::Idle;
  Link link_ = Link::None;
  bool joinOk_ = false;       // joinOk() seen, not yet consumed
  bool joinStamped_ = false;  // joinMs_ holds the advance() time that first saw it
  bool linkStamped_ = false;  // linkMs_ likewise, for link_ == Linked
  bool joinFailed_ = false;   // joinFailed() seen (joinOk_ and joinFailed_ are never both set)
  bool coverHeld_ = false;    // offerCover() accepted, until Sleeve ends; coverMs_ is when
  bool credsPending_ = false; // credsReceived() during Wind down: Swirl begins when it ends
  bool carryOk_ = false;      // a join result that arrived during Wind down after credsPending_:
  bool carryFailed_ = false;  // carried into the restart (the first one wins)
  bool fadeFromPlaying_ = false;  // Fade out draws Playing (true) or Waiting (false)
  uint32_t stateStart_ = 0;   // when the current state's clock started
  uint32_t swirlStart_ = 0;   // the show's clock (u = now - swirlStart_); rebased by whole turns
  uint32_t joinMs_ = 0;
  uint32_t linkMs_ = 0;
  uint32_t coverMs_ = 0;
  uint16_t windAngle0_ = 0;   // Wind down: the record's angle when it began
  float windSpeed0_ = 0;      // and its speed then, in angle units per ms
};

static_assert(sizeof(Show) <= 64, "Show must stay small");

}  // namespace setup_show
