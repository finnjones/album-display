#pragma once
#include <stdint.h>

// When the setup hotspot opens by itself. Pure logic, no Arduino: every time is passed in, and every comparison
// is a difference so it survives the 49.7-day millis() wrap.
//
// Off the network (no address) for 5 minutes opens it. One exception: after a re-join the display started itself
// (core/link_watch.h) it can be on the Wi-Fi with no address, because leaving gave the address up and the router
// that hands out a new one is down. Changing the Wi-Fi settings would not help there, so the hotspot is held off
// while the display stays on the Wi-Fi, for at most 30 minutes since it lost the network.

constexpr uint32_t OFFLINE_BEFORE_HOTSPOT_MS = 300000;
constexpr uint32_t HOTSPOT_HOLD_MAX_MS = 1800000;

class HotspotRule {
 public:
  void restart(uint32_t nowMs);  // off the network, counted from now with no hold: power-on, hotspot closed or not started
  void onOwnRejoin();            // the display is about to leave the Wi-Fi and join it again by itself
  // Every pass. `online`: has an address; `onWifi`: joined to an access point. True: open the hotspot.
  bool step(uint32_t nowMs, bool online, bool onWifi);
  bool waitingForAddress() const { return holding_; }  // the last step() held the hotspot off

 private:
  bool offline_ = false;
  uint32_t offlineAt_ = 0;
  bool ownRejoin_ = false;  // a re-join of its own, and no address since
  bool holding_ = false;
  bool held_ = false;  // held at least once since offlineAt_
  uint32_t heldAt_ = 0;
};
