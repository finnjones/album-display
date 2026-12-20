#pragma once
#include <stdint.h>

// When the setup hotspot opens by itself. Pure logic, no Arduino: every time is passed in, and every comparison
// is a difference so it survives the 49.7-day millis() wrap.
//
// The hotspot is for giving the display new Wi-Fi details, and the code for joining it is shown on the panel in
// place of the cover. So it opens 5 minutes after the display was switched on without getting onto the saved
// network (time for a router to start after a power cut). A display that has been on the network since it was
// switched on keeps its cover and keeps trying: the hotspot then opens only after a day off the network. Switching
// the display off and on is the way to get it sooner. With no saved network there is nothing to wait for: 5 minutes.

constexpr uint32_t HOTSPOT_AFTER_POWER_ON_MS = 300000;
constexpr uint32_t HOTSPOT_AFTER_ONLINE_MS = 86400000;
constexpr uint32_t HOTSPOT_START_AGAIN_MS = 300000;
constexpr uint32_t REJOIN_LEFT_BY_MS = 10000;  // still online this long after onOwnRejoin(): it never left

class HotspotRule {
 public:
  void restart(uint32_t nowMs);      // off the network, counted from now: power-on, or the hotspot has closed
  void startFailed(uint32_t nowMs);  // step() said to open the hotspot and it did not start: try again in 5 minutes
  void onOwnRejoin(uint32_t nowMs);  // the display is about to leave the Wi-Fi and join it again by itself
  // Every pass. `online`: has an address; `onWifi`: joined to an access point; `savedWifi`: there is a network to
  // try. True: open the hotspot.
  bool step(uint32_t nowMs, bool online, bool onWifi, bool savedWifi);
  // On the Wi-Fi with no address after a re-join of its own (core/link_watch.h): leaving gave the address up, and
  // the router that hands out a new one is down.
  bool waitingForAddress() const { return waiting_; }

 private:
  bool offline_ = false;
  uint32_t offlineAt_ = 0;
  bool beenOnline_ = false;  // since power-on
  bool due_ = false;         // kept until an address or restart(), so millis() wrapping cannot undo it
  bool startFailed_ = false;
  uint32_t startFailedAt_ = 0;
  bool ownRejoin_ = false;  // a re-join of its own, and no address since
  uint32_t ownRejoinAt_ = 0;
  bool waiting_ = false;
};
