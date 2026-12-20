#pragma once
#include <stdint.h>

// What to do about the saved network while the setup hotspot is up because that network could not be reached. Pure
// logic, no Arduino: times are passed in and compared as differences, so it survives the millis() wrap.
//
// Opening the hotspot, and details from the app that did not work, leave the saved network blank in memory: it is put
// back first. Then one attempt a minute. An attempt and a phone doing the setup get in each other's way: the radio
// leaves the hotspot's channel to look for the saved network, and the Wi-Fi driver refuses the phone's scan and the
// new Wi-Fi details while it is connecting. So a phone on the hotspot pauses the attempts, but for at most 10 minutes
// at a time: a phone that joins and stays must not keep the display off its network.

constexpr uint32_t SAVED_WIFI_RETRY_MS = 60000;
constexpr uint32_t PHONE_PAUSE_MS = 600000;
// An attempt has this long even when a phone joins meanwhile. One that finds the saved network moves the hotspot to
// its channel, which can throw the phone off; the phone coming back must not be what ends it.
constexpr uint32_t ATTEMPT_MS = 15000;
// Details from the app that have neither worked nor failed (a network that gives no address, say). The app gives up
// after the same time, and the provisioning library takes no others until these are dropped.
constexpr uint32_t DETAILS_LIMIT_MS = 60000;

enum class RetryAction : uint8_t {
  None,
  PutBack,      // the saved network is blank in memory: put it back (again every pass until savedBlank is false)
  DropDetails,  // give up on the details from the app (again every pass until detailsPending is false)
  Join,         // try the saved network once
  Leave,        // a phone has joined the hotspot: stop the attempt that may still be running
};

struct HotspotNow {
  bool online = false;
  bool phoneJoined = false;
  bool savedBlank = false;
  bool detailsPending = false;  // details from the app are being tried
  uint32_t detailsAt = 0;       // when they came
  bool detailsOk = false;       // they worked, and are the saved network now
};

class SavedWifiRetry {
 public:
  void restart(uint32_t nowMs);  // the saved network has been put back
  RetryAction step(uint32_t nowMs, const HotspotNow& in);  // every pass while this hotspot is up

 private:
  uint32_t lastTryAt_ = 0;
  bool phone_ = false;
  bool paused_ = false;
  uint32_t pausedAt_ = 0;
  bool leave_ = false;  // Leave is still to come
};
