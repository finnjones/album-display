#include "power.h"

namespace {
constexpr uint32_t MANUAL_ON_DURATION_S = 3600;
}

void PowerController::manualOn(uint32_t uptimeS) {
  override_ = Override::On;
  onStartS_ = uptimeS;
}

void PowerController::manualOff() { override_ = Override::Off; }

void PowerController::cancelOverride() { override_ = Override::None; }

PowerDecision PowerController::tick(const Schedule& schedule, const ClockState& clock, uint32_t uptimeS) {
  bool saysOn = false;
  bool risingEdge = false;
  if (clock.synced) {
    saysOn = scheduleSaysOn(schedule, clock.weekday, clock.minuteOfDay);
    risingEdge = havePrev_ && !prevSaysOn_ && saysOn;
    havePrev_ = true;
    prevSaysOn_ = saysOn;
  }

  if (!schedule.enabled) {
    if (override_ == Override::Off) return {false, PowerReason::ManualOff, 0};
    return {true, PowerReason::ScheduleDisabled, 0};
  }

  if (override_ == Override::On) {
    const uint32_t elapsed = uptimeS - onStartS_;
    if ((clock.synced && saysOn) || elapsed >= MANUAL_ON_DURATION_S) {
      override_ = Override::None;
    } else {
      return {true, PowerReason::ManualOn, MANUAL_ON_DURATION_S - elapsed};
    }
  } else if (override_ == Override::Off) {
    if (risingEdge) {
      override_ = Override::None;
    } else {
      return {false, PowerReason::ManualOff, 0};
    }
  }

  if (!clock.synced) return {false, PowerReason::ClockNotSynced, 0};
  return {saysOn, PowerReason::Schedule, 0};
}
