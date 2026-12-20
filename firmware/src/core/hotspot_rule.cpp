#include "hotspot_rule.h"

void HotspotRule::restart(uint32_t nowMs) {
  offline_ = true;
  offlineAt_ = nowMs;
  ownRejoin_ = holding_ = held_ = false;
}

void HotspotRule::onOwnRejoin() { ownRejoin_ = true; }

bool HotspotRule::step(uint32_t nowMs, bool online, bool onWifi) {
  holding_ = false;
  if (online) {
    if (offline_) ownRejoin_ = false;  // not while it has yet to leave: the station can still read as online then
    offline_ = false;
    return false;
  }
  if (!offline_) {
    offline_ = true;
    offlineAt_ = nowMs;
    held_ = false;
  }
  const uint32_t offMs = nowMs - offlineAt_;
  if (ownRejoin_ && offMs < HOTSPOT_HOLD_MAX_MS) {
    if (onWifi) {
      holding_ = held_ = true;
      heldAt_ = nowMs;
      return false;
    }
    if (held_) return nowMs - heldAt_ >= OFFLINE_BEFORE_HOTSPOT_MS;  // lost the Wi-Fi itself: 5 minutes from then
  }
  return offMs >= OFFLINE_BEFORE_HOTSPOT_MS;
}
