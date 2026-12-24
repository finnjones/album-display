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
  // checking: a Spotify check is running. Nobody could redraw the cover before it is over, so a display that was idle
  // at the last call stays idle until then.
  bool idle(int64_t nowMs, uint32_t waitMs, bool checking = false) {
    idle_ = (!playing_ && nowMs - quietSinceMs_ >= waitMs) || (idle_ && checking);
    return idle_;
  }

 private:
  bool playing_ = false;
  bool idle_ = false;  // the last answer
  int64_t quietSinceMs_ = 0;
};
