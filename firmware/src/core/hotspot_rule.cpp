#include "hotspot_rule.h"

void HotspotRule::restart(uint32_t nowMs) {
  offline_ = true;
  offlineAt_ = nowMs;
  due_ = startFailed_ = ownRejoin_ = waiting_ = false;
}

void HotspotRule::startFailed(uint32_t nowMs) {
  startFailed_ = true;
  startFailedAt_ = nowMs;
}

void HotspotRule::onOwnRejoin(uint32_t nowMs) {
  ownRejoin_ = true;
  ownRejoinAt_ = nowMs;
}

bool HotspotRule::step(uint32_t nowMs, bool online, bool onWifi, bool savedWifi) {
  if (online) {
    // Right after onOwnRejoin() the station can still read as online: it has yet to leave.
    if (offline_ || nowMs - ownRejoinAt_ >= REJOIN_LEFT_BY_MS) ownRejoin_ = false;
    beenOnline_ = true;
    offline_ = due_ = startFailed_ = waiting_ = false;
    return false;
  }
  if (!offline_) {
    offline_ = true;
    offlineAt_ = nowMs;
  }
  waiting_ = ownRejoin_ && onWifi;
  if (nowMs - offlineAt_ >= (beenOnline_ && savedWifi ? HOTSPOT_AFTER_ONLINE_MS : HOTSPOT_AFTER_POWER_ON_MS)) due_ = true;
  return due_ && !(startFailed_ && nowMs - startFailedAt_ < HOTSPOT_START_AGAIN_MS);
}
