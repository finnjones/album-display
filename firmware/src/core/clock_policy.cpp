#include "core/clock_policy.h"

bool clockTaken(const ClockPanelInputs& in) { return in.setupMode || in.showOwns || in.updateActive; }

bool clockWanted(const ClockPanelInputs& in) {
  return (in.previewing || (in.powerOn ? in.idle : in.enabled)) && in.clockSynced && in.bootCoverDone &&
         !clockTaken(in);
}

uint32_t ClockRun::durationMs() const {
  if (state_ == State::FadingIn) return CLOCK_FADE_IN_MS * (255u - startLevel_) / 255u;
  if (state_ == State::FadingOut) return CLOCK_FADE_OUT_MS * startLevel_ / 255u;
  return 0;
}

void ClockRun::begin(State s, uint32_t nowMs, uint8_t level) {
  state_ = s;
  startMs_ = nowMs;
  startLevel_ = level;
}

bool ClockRun::fading(uint32_t nowMs) const {
  if (state_ != State::FadingIn && state_ != State::FadingOut) return false;
  return (uint32_t)(nowMs - startMs_) < durationMs();
}

uint8_t ClockRun::fade(uint32_t nowMs) const {
  switch (state_) {
    case State::Idle:
      return 0;
    case State::Showing:
      return 255;
    case State::FadingIn: {
      uint32_t d = durationMs(), e = nowMs - startMs_;
      if (e >= d) return 255;
      return (uint8_t)(startLevel_ + (255u - startLevel_) * e / d);
    }
    case State::FadingOut: {
      uint32_t d = durationMs(), e = nowMs - startMs_;
      if (e >= d) return 0;
      return (uint8_t)(startLevel_ * (d - e) / d);
    }
  }
  return 0;
}

ClockRun::Event ClockRun::step(uint32_t nowMs, bool wanted, bool taken) {
  if (state_ == State::Idle) {
    if (!wanted || taken) return Event::None;
    begin(State::FadingIn, nowMs, 0);
    if (durationMs() == 0) state_ = State::Showing;
    return Event::Started;
  }
  if (taken) {
    drop();
    return Event::None;
  }
  if (state_ == State::FadingIn && (uint32_t)(nowMs - startMs_) >= durationMs()) state_ = State::Showing;
  if (state_ == State::FadingOut && wanted) {
    begin(State::FadingIn, nowMs, fade(nowMs));
    if (durationMs() == 0) state_ = State::Showing;
    return Event::None;
  }
  if (!wanted && state_ != State::FadingOut) begin(State::FadingOut, nowMs, fade(nowMs));
  if (state_ == State::FadingOut && (uint32_t)(nowMs - startMs_) >= durationMs()) {
    drop();
    return Event::Ended;
  }
  return Event::None;
}

void ClockRun::drop() {
  state_ = State::Idle;
  startLevel_ = 0;
}

uint32_t clockFrameMs(uint8_t second, bool fading) { return (second < 3 || fading) ? 33 : 66; }

uint8_t clockBrightnessPct(uint8_t setting) {
  if (setting < CLOCK_MIN_BRIGHTNESS_PCT) return CLOCK_MIN_BRIGHTNESS_PCT;
  return setting > 100 ? 100 : setting;
}

uint8_t clockPanelPct(const ClockPanelInputs& in, uint8_t clockPct, uint8_t coverPct) {
  return in.powerOn && in.idle && !in.previewing ? coverPct : clockBrightnessPct(clockPct);
}

CoverGate coverGate(bool clockOwns, bool previewing, bool powerOn, bool idle) {
  if (!clockOwns) return CoverGate::Free;
  return (previewing && powerOn && !idle) ? CoverGate::EndsPreview : CoverGate::Hidden;
}

bool clockLeaving(bool clockOwns, bool previewing, bool powerOn, bool idle) {
  return clockOwns && !previewing && powerOn && !idle;
}
