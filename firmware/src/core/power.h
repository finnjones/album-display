#pragma once
#include <stdint.h>
#include "schedule.h"

// Power decisions: schedule plus manual overrides, failing dark. Pure logic, no Arduino.

struct ClockState {
  bool synced;
  uint8_t weekday;      // 0 = Sunday … 6 = Saturday
  uint16_t minuteOfDay;  // h*60 + m
};

enum class PowerReason { Schedule, ManualOn, ManualOff, ClockNotSynced, ScheduleDisabled };

struct PowerDecision {
  bool on;
  PowerReason reason;
  uint32_t manualOnRemainingS;  // non-zero only while reason == ManualOn
};

class PowerController {
 public:
  // Force on, starting at uptimeS. Clears any manual off.
  void manualOn(uint32_t uptimeS);
  // Force off until the schedule next switches on. Clears any manual on.
  void manualOff();
  void cancelOverride();
  // Call regularly (every tick, even while an override is active).
  PowerDecision tick(const Schedule& schedule, const ClockState& clock, uint32_t uptimeS);

 private:
  enum class Override { None, On, Off };
  Override override_ = Override::None;
  uint32_t onStartS_ = 0;
  bool havePrev_ = false;
  bool prevSaysOn_ = false;
};
