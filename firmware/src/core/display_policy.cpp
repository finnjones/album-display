#include "display_policy.h"

bool pollFailed(const PollResult& r) { return r.networkError || r.rateLimited; }

void RecentPolicy::reset() {
  due_ = true;
  inNothing_ = false;
}

void RecentPolicy::onRecent(const PollResult& r) {
  if (pollFailed(r) || r.link != LinkStatus::Linked) return;  // stays due
  due_ = false;
  // The recently-played answer stands in for "nothing playing", so a following Nothing from
  // currently-playing is not a new transition (no second call straight after the boot call).
  inNothing_ = true;
}

void RecentPolicy::onNowPlaying(const PollResult& r) {
  if (pollFailed(r) || r.link != LinkStatus::Linked) return;
  if (r.np.state == PlayState::Nothing) {
    if (!inNothing_) due_ = true;
    inNothing_ = true;
  } else {
    inNothing_ = false;
  }
}

bool shouldFetchCover(const NowPlaying& np, const std::string& shownId, const std::string& undecodableId) {
  if (!np.hasCover || np.coverId.empty() || np.imageUrl.empty()) return false;
  if (np.coverId == shownId) return false;
  return np.coverId != undecodableId;
}

bool showSetupCode(const SetupCodeInputs& in) {
  if (!in.hotspotUp) return false;
  if (!in.fallback) return !in.savedWifi;
  return !in.online && (in.powerOn || !in.clockSynced);
}

PanelTarget panelTarget(bool setupMode, bool powerOn, bool hasCover, uint8_t brightnessPct) {
  if (setupMode) return {PanelContent::Setup, SETUP_BRIGHTNESS_PCT};
  return {hasCover ? PanelContent::Cover : PanelContent::Placeholder, powerOn ? brightnessPct : (uint8_t)0};
}

bool coverRetryAllowed(const std::string& failedId, const std::string& wantedId, uint32_t sinceFailureMs) {
  if (failedId.empty() || failedId != wantedId) return true;
  return sinceFailureMs >= COVER_RETRY_MS;
}
