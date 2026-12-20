#pragma once
#include <stdint.h>

// Trying the saved network while the setup hotspot is up. Pure logic, no Arduino: times are passed in and compared
// as differences, so it survives the millis() wrap.
//
// One attempt a minute. An attempt and a phone doing the setup get in each other's way: the radio leaves the
// hotspot's channel to look for the saved network, and the Wi-Fi driver refuses the phone's scan and the new Wi-Fi
// details while it is connecting. So a phone on the hotspot stops the attempts, but for at most 10 minutes at a
// time: a phone that joins and stays must not keep the display off its network.

constexpr uint32_t SAVED_WIFI_RETRY_MS = 60000;
constexpr uint32_t PHONE_PAUSE_MS = 600000;

enum class RetryAction : uint8_t {
  None,
  Join,   // try the saved network once
  Leave,  // a phone has just joined the hotspot: stop the attempt that may be running
};

class SavedWifiRetry {
 public:
  void restart(uint32_t nowMs);  // the hotspot has opened, or the Wi-Fi details from the app did not work
  RetryAction step(uint32_t nowMs, bool phoneJoined);  // every pass while the hotspot is up and off the network

 private:
  uint32_t lastTryAt_ = 0;
  bool phone_ = false;
  bool paused_ = false;
  uint32_t pausedAt_ = 0;
};
