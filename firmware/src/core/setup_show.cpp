#include "core/setup_show.h"

#include <math.h>

#include "core/display_policy.h"

namespace setup_show {

namespace {

constexpr uint32_t SWIRL_MS = 2000;
constexpr uint32_t JOINING_MIN_MS = 1000;
constexpr uint32_t ONLINE_MS = 1100;
constexpr uint32_t NEEDLE_DROP_MS = 1400;
constexpr uint32_t SLEEVE_MS = 2300;
constexpr uint32_t LIT_MS = 120000;

constexpr uint32_t RAMP_MS = 3000;      // the record reaches full speed after this
constexpr uint32_t TURN_MS = 1800;      // one turn at full speed (33 1/3 rpm)
constexpr uint32_t REBASE_MS = 1800u * 100000u;  // whole turns; keeps u small without moving the angle

bool reached(uint32_t now, uint32_t due) { return (int32_t)(now - due) >= 0; }
uint32_t later(uint32_t a, uint32_t b) { return reached(a, b) ? a : b; }

float smooth(float v) {
  if (v <= 0.0f) return 0.0f;
  if (v >= 1.0f) return 1.0f;
  return v * v * (3.0f - 2.0f * v);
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

void Show::credsReceived(uint32_t nowMs) {
  if (state_ != State::Idle) return;
  joinOk_ = joinStamped_ = linkStamped_ = coverHeld_ = false;
  link_ = Link::None;
  swirlStart_ = nowMs;
  enter(State::Swirl, nowMs);
}

void Show::joinOk() {
  if (state_ == State::Swirl || state_ == State::Joining) joinOk_ = true;
}

void Show::joinFailed() {}  // Task 4

void Show::setLink(Link l) {
  link_ = l;
  if (l != Link::Linked) linkStamped_ = false;
}

bool Show::offerCover(uint32_t nowMs) {
  if (state_ != State::NeedleDrop && state_ != State::Playing) return false;
  if (!coverHeld_) {
    coverHeld_ = true;
    coverMs_ = nowMs;
  }
  return true;
}

void Show::abandonCover(uint32_t) {}  // Task 4
void Show::powerCommand(uint32_t) {}  // Task 4
void Show::updateStarted() {}         // Task 4

void Show::advance(uint32_t nowMs) {
  // An event with no time of its own counts from the first frame that sees it.
  if (joinOk_ && !joinStamped_) {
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
        if (reached(nowMs, due)) { enter(State::Joining, due); moved = true; }
        break;
      case State::Joining:
        if (joinOk_) {
          due = later(stateStart_ + JOINING_MIN_MS, joinMs_);
          if (reached(nowMs, due)) { joinOk_ = false; enter(State::Online, due); moved = true; }
        }
        break;
      case State::Online:
        due = stateStart_ + ONLINE_MS;
        if (reached(nowMs, due)) { enter(State::Waiting, due); moved = true; }
        break;
      case State::Waiting:
        if (link_ == Link::Linked) {
          due = later(stateStart_, linkMs_);
          if (reached(nowMs, due)) { enter(State::NeedleDrop, due); moved = true; }
        }
        break;
      case State::NeedleDrop:
        due = stateStart_ + NEEDLE_DROP_MS;
        if (reached(nowMs, due)) { enter(State::Playing, due); moved = true; }
        break;
      case State::Playing:
        if (coverHeld_) {
          due = later(stateStart_, coverMs_);
          if (reached(nowMs, due)) { coverHeld_ = false; enter(State::Sleeve, due); moved = true; }
        }
        break;
      case State::Sleeve:
        due = stateStart_ + SLEEVE_MS;
        if (reached(nowMs, due)) { enter(State::Lit, due); moved = true; }
        break;
      case State::Lit:
        due = stateStart_ + LIT_MS;
        if (reached(nowMs, due)) { enter(State::Done, due); moved = true; }
        break;
      default:
        break;
    }
  }
  // Keep u = now - swirlStart_ from ever wrapping: whole turns of the record change nothing.
  if (drawing() && (uint32_t)(nowMs - swirlStart_) >= REBASE_MS + RAMP_MS) swirlStart_ += REBASE_MS;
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

  // The record's angle: a quadratic ramp to full speed, then steady. Reduced by whole turns before it
  // is scaled, so the 64-bit products stay small however long the show runs.
  uint64_t angle;
  if (u < RAMP_MS) {
    angle = (uint64_t)65536 * u * u / (2ull * RAMP_MS * TURN_MS);
  } else {
    angle = (uint64_t)65536 * ((u - RAMP_MS / 2) % TURN_MS) / TURN_MS;
  }
  sc.angle = (uint16_t)angle;

  if (state_ == State::Swirl) {
    sc.swirl = (uint16_t)(256.0f * smooth((float)t / 2000.0f) + 0.5f);
  } else {
    sc.swirl = 256;
  }

  if (state_ == State::Swirl || state_ == State::Joining) {
    if (u > 1000) sc.arc = to255(255.0f * smooth((float)(u - 1000) / 800.0f));
    sc.arcHead = (uint16_t)((uint64_t)u * 54238 / 1000);
  }

  switch (state_) {
    case State::Online:
      if (t < ONLINE_MS) sc.ring = to255(255.0f * (1.0f - (float)t / 1100.0f));
      if (t < 900) {
        sc.pulse = to255(255.0f * (1.0f - (float)t / 900.0f));
        sc.pulseR4 = (uint8_t)(40 + 104 * t / 1000);
      }
      break;
    case State::NeedleDrop: {
      sc.arm = to255(255.0f * smooth((float)t / 700.0f));
      if (t > 600) {
        const uint32_t n = t - 600;
        if (n < 500) sc.flash = to255(255.0f * (1.0f - (float)n / 500.0f));
        if (n < 800) {
          sc.tap = to255(255.0f * (1.0f - (float)n / 800.0f));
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
  return sc;
}

uint8_t Show::brightnessPct(uint32_t nowMs, uint8_t savedPct) const {
  const uint8_t target = savedPct > SETUP_BRIGHTNESS_PCT ? savedPct : SETUP_BRIGHTNESS_PCT;
  if (state_ != State::Swirl) return target;
  const uint32_t swirl = scene(nowMs).swirl;
  return (uint8_t)(SETUP_BRIGHTNESS_PCT + ((uint32_t)(target - SETUP_BRIGHTNESS_PCT) * swirl + 128) / 256);
}

}  // namespace setup_show
