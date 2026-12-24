#pragma once
#include <stdint.h>

// How long nothing has played, for the clock when nothing is playing. Pure logic, no Arduino. Times: monotonic ms from
// the device's own clock. Quiet since the start (0) until something plays.
class IdleWatch {
 public:
  void update(int64_t nowMs, bool playing) {
    if (playing_ && !playing) quietSinceMs_ = nowMs;
    playing_ = playing;
  }
  bool idle(int64_t nowMs, uint32_t waitMs) const { return !playing_ && nowMs - quietSinceMs_ >= waitMs; }

 private:
  bool playing_ = false;
  int64_t quietSinceMs_ = 0;
};
