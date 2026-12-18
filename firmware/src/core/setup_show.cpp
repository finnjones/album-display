#include "core/setup_show.h"

#include "core/display_policy.h"

namespace setup_show {

namespace {

constexpr uint32_t SWIRL_MS = 2000;
constexpr uint32_t JOINING_MIN_MS = 1000;
constexpr uint32_t JOINING_MAX_MS = 60000;
constexpr uint32_t ONLINE_MS = 1100;
constexpr uint32_t PULSE_MS = 900;            // the gold pulse inside Online
constexpr uint32_t WAITING_MAX_MS = 600000;
constexpr uint32_t NEEDLE_DROP_MS = 1400;
constexpr uint32_t ARM_SWING_MS = 700;        // the tonearm's swing inside Needle drop
constexpr uint32_t TAP_MS = 800;              // the needle pulse inside Needle drop
constexpr uint32_t PLAYING_MAX_MS = 30000;
constexpr uint32_t SLEEVE_MS = 2300;
constexpr uint32_t LIT_MS = 120000;
constexpr uint32_t STOP_MS = 1500;            // Wind down: the record slows to a stop
constexpr uint32_t UNSWIRL_MS = 1000;         // Wind down: the swirl runs backwards
constexpr uint32_t WIND_DOWN_MS = STOP_MS + UNSWIRL_MS;
constexpr uint32_t FADE_MS = 1000;
constexpr uint32_t ARC_START_MS = 1000;       // the joining arc starts to appear this far into the show
constexpr uint32_t ARC_RISE_MS = 800;

constexpr uint32_t RAMP_MS = 3000;      // the record reaches full speed after this
constexpr uint32_t TURN_MS = 1800;      // one turn at full speed (33 1/3 rpm)
constexpr uint32_t REBASE_MS = 1800u * 100000u;  // whole turns; keeps u small without moving the angle

bool reached(uint32_t now, uint32_t due) { return (int32_t)(now - due) >= 0; }
// Signed difference: only safe because every state now ends within 10 minutes (or is final).
uint32_t later(uint32_t a, uint32_t b) { return reached(a, b) ? a : b; }

float smooth(float v) {
  if (v <= 0.0f) return 0.0f;
  if (v >= 1.0f) return 1.0f;
  return v * v * (3.0f - 2.0f * v);
}

// The record's angle at show-clock time u: a quadratic ramp to full speed, then steady. Reduced by whole
// turns before it is scaled, so the 64-bit products stay small however long the show runs.
uint16_t recordAngle(uint32_t u) {
  uint64_t angle;
  if (u < RAMP_MS) {
    angle = (uint64_t)65536 * u * u / (2ull * RAMP_MS * TURN_MS);
  } else {
    angle = (uint64_t)65536 * ((u - RAMP_MS / 2) % TURN_MS) / TURN_MS;
  }
  return (uint16_t)angle;
}

// The record's speed at u, in angle units per millisecond.
float recordSpeed(uint32_t u) {
  if (u >= RAMP_MS) return 65536.0f / (float)TURN_MS;
  return 65536.0f * (float)u / ((float)RAMP_MS * (float)TURN_MS);
}

uint8_t to255(float v) {
  if (v <= 0.0f) return 0;
  if (v >= 255.0f) return 255;
  return (uint8_t)(v + 0.5f);
}

}  // namespace

const char* name(State s) {
  switch (s) {
    case State::Idle: return "idle";
    case State::Swirl: return "swirl";
    case State::Joining: return "joining";
    case State::Online: return "online";
    case State::Waiting: return "waiting";
    case State::NeedleDrop: return "needle_drop";
    case State::Playing: return "playing";
    case State::Sleeve: return "sleeve";
    case State::Lit: return "lit";
    case State::WindDown: return "wind_down";
    case State::FadeOut: return "fade_out";
    case State::Done: return "done";
  }
  return "?";
}

void Show::enter(State s, uint32_t atMs) {
  state_ = s;
  stateStart_ = atMs;
}

void Show::beginShow(uint32_t atMs) {
  *this = Show();  // a fresh show starts a fresh clock: angle 0, swirl 0, nothing remembered
  swirlStart_ = atMs;
  enter(State::Swirl, atMs);
}

void Show::beginWindDown(uint32_t atMs) {
  const uint32_t u = atMs - swirlStart_;
  windAngle0_ = recordAngle(u);  // the record carries on from exactly here, at the speed it has now
  windSpeed0_ = recordSpeed(u);
  joinOk_ = joinFailed_ = joinStamped_ = false;
  enter(State::WindDown, atMs);
}

void Show::beginFadeOut(uint32_t atMs, bool fromPlaying) {
  fadeFromPlaying_ = fromPlaying;
  coverHeld_ = false;
  enter(State::FadeOut, atMs);
}

void Show::credsReceived(uint32_t nowMs) {
  if (state_ == State::Idle) {
    beginShow(nowMs);
  } else if (state_ == State::WindDown) {
    credsPending_ = true;  // Swirl begins the moment Wind down ends
  }
}

void Show::joinOk() {
  if (state_ == State::WindDown && credsPending_ && !carryOk_ && !carryFailed_) carryOk_ = true;
  if ((state_ == State::Swirl || state_ == State::Joining) && !joinFailed_) joinOk_ = true;
}

void Show::joinFailed() {
  if (state_ == State::WindDown && credsPending_ && !carryOk_ && !carryFailed_) carryFailed_ = true;
  if ((state_ == State::Swirl || state_ == State::Joining) && !joinOk_) joinFailed_ = true;
}

void Show::setLink(Link l) {
  link_ = l;
  if (l != Link::Linked) linkStamped_ = false;
}

bool Show::offerCover(uint32_t nowMs) {
  advance(nowMs);
  switch (state_) {
    case State::NeedleDrop:
    case State::Playing:
      if (!coverHeld_) {
        coverHeld_ = true;
        coverMs_ = nowMs;
      }
      return true;
    case State::Swirl: case State::Joining: case State::Online: case State::Waiting:
    case State::WindDown: case State::FadeOut:
      // Too early or too late for the slide: end the show so the cover is drawn the normal way.
      coverHeld_ = credsPending_ = false;
      state_ = State::Done;
      return false;
    default:  // Idle, Sleeve, Lit, Done
      return false;
  }
}

bool Show::holdsCover() const { return coverHeld_; }

void Show::abandonCover(uint32_t nowMs) {
  advance(nowMs);
  if (coverHeld_ && (state_ == State::NeedleDrop || state_ == State::Playing || state_ == State::Sleeve)) {
    coverHeld_ = false;
    enter(State::Lit, nowMs);
  }
}

void Show::powerCommand(uint32_t nowMs) {
  advance(nowMs);
  if (state_ == State::Lit) state_ = State::Done;
}

void Show::updateStarted() {
  if (state_ == State::Idle) return;
  coverHeld_ = credsPending_ = joinOk_ = joinFailed_ = false;
  state_ = State::Done;
}

void Show::advance(uint32_t nowMs) {
  // An event with no time of its own counts from the first frame that sees it.
  if ((joinOk_ || joinFailed_) && !joinStamped_) {
    joinStamped_ = true;
    joinMs_ = nowMs;
  }
  if (link_ == Link::Linked && !linkStamped_) {
    linkStamped_ = true;
    linkMs_ = nowMs;
  }
  // Each pass takes at most one transition; a late frame can take several, each clock starting at its
  // due time so the show does not stretch.
  for (bool moved = true; moved;) {
    moved = false;
    uint32_t due = 0;
    switch (state_) {
      case State::Swirl:
        due = stateStart_ + SWIRL_MS;
        if (reached(nowMs, due)) {
          if (!joinFailed_) {
            enter(State::Joining, due);
            moved = true;
          } else if (reached(nowMs, later(due, joinMs_))) {
            beginWindDown(later(due, joinMs_));
            moved = true;
          }
        }
        break;
      case State::Joining:
        if (joinFailed_) {
          due = later(stateStart_, joinMs_);
          if (reached(nowMs, due)) { beginWindDown(due); moved = true; }
        } else if (joinOk_) {
          due = later(stateStart_ + JOINING_MIN_MS, joinMs_);
          if (reached(nowMs, due)) { joinOk_ = false; enter(State::Online, due); moved = true; }
        } else {
          due = stateStart_ + JOINING_MAX_MS;
          if (reached(nowMs, due)) { beginWindDown(due); moved = true; }
        }
        break;
      case State::Online:
        due = stateStart_ + ONLINE_MS;
        if (reached(nowMs, due)) { enter(State::Waiting, due); moved = true; }
        break;
      case State::Waiting:
        due = stateStart_ + WAITING_MAX_MS;
        // A link noticed before the 10 minutes were up wins; one noticed later does not.
        if (link_ == Link::Linked && reached(due, later(stateStart_, linkMs_))) {
          due = later(stateStart_, linkMs_);
          if (reached(nowMs, due)) { enter(State::NeedleDrop, due); moved = true; }
        } else if (reached(nowMs, due)) {
          beginFadeOut(due, false);
          moved = true;
        }
        break;
      case State::NeedleDrop:
        due = stateStart_ + NEEDLE_DROP_MS;
        if (reached(nowMs, due)) {
          // A cover already accepted is still shown; a rejected link only matters without one.
          if (link_ == Link::Rejected && !coverHeld_) beginFadeOut(due, true);
          else enter(State::Playing, due);
          moved = true;
        }
        break;
      case State::Playing:
        if (coverHeld_) {
          due = later(stateStart_, coverMs_);
          if (reached(nowMs, due)) { enter(State::Sleeve, due); moved = true; }
        } else if (link_ == Link::Rejected) {
          beginFadeOut(nowMs, true);
          moved = true;
        } else {
          due = stateStart_ + PLAYING_MAX_MS;
          if (reached(nowMs, due)) { beginFadeOut(due, true); moved = true; }
        }
        break;
      case State::Sleeve:
        due = stateStart_ + SLEEVE_MS;
        if (reached(nowMs, due)) { coverHeld_ = false; enter(State::Lit, due); moved = true; }
        break;
      case State::Lit:
        due = stateStart_ + LIT_MS;
        if (reached(nowMs, due)) { enter(State::Done, due); moved = true; }
        break;
      case State::WindDown:
        due = stateStart_ + WIND_DOWN_MS;
        if (reached(nowMs, due)) {
          const bool again = credsPending_, ok = carryOk_, failed = carryFailed_;
          *this = Show();  // back to Idle, exactly as a fresh Show
          if (again) {
            beginShow(due);
            // A join result that came in during Wind down belongs to the restarted attempt.
            joinOk_ = ok;
            joinFailed_ = failed;
            joinStamped_ = ok || failed;
            joinMs_ = due;
          }
          moved = true;
        }
        break;
      case State::FadeOut:
        due = stateStart_ + FADE_MS;
        if (reached(nowMs, due)) { state_ = State::Done; moved = true; }
        break;
      default:
        break;
    }
  }
  // Keep u = now - swirlStart_ from ever wrapping: whole turns of the record change nothing.
  // (Signed, so a nowMs a little before swirlStart_, from a caller on another thread, is not "far past".)
  if (drawing() && (int32_t)(nowMs - swirlStart_) >= (int32_t)(REBASE_MS + RAMP_MS)) swirlStart_ += REBASE_MS;
}

bool Show::drawing() const {
  switch (state_) {
    case State::Swirl: case State::Joining: case State::Online: case State::Waiting:
    case State::NeedleDrop: case State::Playing: case State::Sleeve:
    case State::WindDown: case State::FadeOut:
      return true;
    default:
      return false;
  }
}

bool Show::forcesOn() const {
  return state_ == State::NeedleDrop || state_ == State::Playing || state_ == State::Sleeve ||
         state_ == State::Lit;
}

show_render::Scene Show::scene(uint32_t nowMs) const {
  show_render::Scene sc;
  if (!drawing()) return sc;
  const uint32_t t = nowMs - stateStart_;
  const uint32_t u = nowMs - swirlStart_;

  if (state_ == State::WindDown) {
    // Speed falls linearly to zero over STOP_MS, so the angle gains v0*(t - t^2/(2*STOP_MS)); then held.
    const float tt = (float)(t < STOP_MS ? t : STOP_MS);
    const float gained = windSpeed0_ * (tt - tt * tt / (2.0f * (float)STOP_MS));
    sc.angle = (uint16_t)(windAngle0_ + (uint32_t)gained);
    sc.swirl = 256;
    if (t > STOP_MS) sc.swirl = (uint16_t)(256.0f * (1.0f - smooth((float)(t - STOP_MS) / (float)UNSWIRL_MS)) + 0.5f);
    return sc;
  }

  sc.angle = recordAngle(u);

  // Fade out shows whatever the state it left would have shown (Waiting or Playing), plus the fade.
  State shown = state_;
  if (state_ == State::FadeOut) shown = fadeFromPlaying_ ? State::Playing : State::Waiting;

  if (shown == State::Swirl) {
    sc.swirl = (uint16_t)(256.0f * smooth((float)t / (float)SWIRL_MS) + 0.5f);
  } else {
    sc.swirl = 256;
  }

  if (shown == State::Swirl || shown == State::Joining) {
    if (u > ARC_START_MS) sc.arc = to255(255.0f * smooth((float)(u - ARC_START_MS) / (float)ARC_RISE_MS));
    sc.arcHead = (uint16_t)((uint64_t)u * 54238 / 1000);
  }

  switch (shown) {
    case State::Online:
      if (t < ONLINE_MS) sc.ring = to255(255.0f * (1.0f - (float)t / (float)ONLINE_MS));
      if (t < PULSE_MS) {
        sc.pulse = to255(255.0f * (1.0f - (float)t / (float)PULSE_MS));
        sc.pulseR4 = (uint8_t)(40 + 104 * t / 1000);
      }
      break;
    case State::NeedleDrop: {
      sc.arm = to255(255.0f * smooth((float)t / (float)ARM_SWING_MS));
      if (t > 600) {
        const uint32_t n = t - 600;
        if (n < 500) sc.flash = to255(255.0f * (1.0f - (float)n / 500.0f));
        if (n < TAP_MS) {
          sc.tap = to255(255.0f * (1.0f - (float)n / (float)TAP_MS));
          sc.tapR4 = (uint8_t)(104 * n / 1000);
        }
      }
      break;
    }
    case State::Playing:
      sc.arm = 255;
      break;
    case State::Sleeve:
      sc.arm = 255;
      sc.sleeve = (uint8_t)(65.0f * smooth((float)t / (float)SLEEVE_MS) + 0.5f);
      break;
    default:
      break;
  }

  if (state_ == State::FadeOut) sc.fade = to255(255.0f * (1.0f - (float)(t < FADE_MS ? t : FADE_MS) / (float)FADE_MS));
  return sc;
}

uint8_t Show::brightnessPct(uint32_t nowMs, uint8_t savedPct) const {
  const uint8_t target = savedPct > SETUP_BRIGHTNESS_PCT ? savedPct : SETUP_BRIGHTNESS_PCT;
  if (state_ != State::Swirl && state_ != State::WindDown) return target;
  const uint32_t swirl = scene(nowMs).swirl;
  return (uint8_t)(SETUP_BRIGHTNESS_PCT + ((uint32_t)(target - SETUP_BRIGHTNESS_PCT) * swirl + 128) / 256);
}

}  // namespace setup_show
