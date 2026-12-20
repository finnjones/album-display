#pragma once
#include <stdint.h>

#include <string>

#include "spotify_service.h"

// Decisions the Spotify task and the main loop make about what the panel shows. Pure logic,
// no Arduino.

// A poll that failed for a transient reason (network error or 429). It says nothing about what
// is playing, so it must not change the cover or trigger recently-played.
bool pollFailed(const PollResult& r);

// When to ask /me/player/recently-played (spec: "on boot, and when currently-playing returns
// nothing, ask recently-played once").
//  - Due once after the task first comes online and linked (and again after a new link),
//    whether or not a cover was restored from flash.
//  - Due again once per transition of currently-playing into Nothing.
//  - Never triggered by a failed poll; a failed recently-played call stays due and is retried
//    on the next cycle.
class RecentPolicy {
 public:
  // Fresh start (boot or new link): the boot call is due.
  void reset();
  bool due() const { return due_; }
  // Report every recently-played result.
  void onRecent(const PollResult& r);
  // Report every currently-playing result.
  void onNowPlaying(const PollResult& r);

 private:
  bool due_ = true;
  bool inNothing_ = false;  // currently-playing last said Nothing (or recently-played covered it)
};

// True when np names a cover that differs from the one showing and is worth downloading.
// undecodableId is the last cover id whose image failed to decode: it is not fetched again until
// a different id has come along (a progressive JPEG would otherwise be downloaded again on every poll, about once a second).
bool shouldFetchCover(const NowPlaying& np, const std::string& shownId, const std::string& undecodableId);

// What the panel should show.
enum class PanelContent { Setup, Placeholder, Cover };

struct PanelTarget {
  PanelContent content;
  uint8_t brightnessPct;  // 0-100, before the 50% ceiling
};

constexpr uint8_t SETUP_BRIGHTNESS_PCT = 10;

// Whether the panel shows the setup code, the only place the codes for joining the hotspot can be read.
struct SetupCodeInputs {
  bool hotspotUp = false;
  bool fallback = false;     // the hotspot opened because the saved Wi-Fi could not be reached
  bool savedWifi = false;    // Wi-Fi details are stored now
  bool online = false;
  bool clockSynced = false;
  bool powerOn = false;      // the power decision (schedule, or switched by hand)
};
// First-time setup: always, until the app has sent the Wi-Fi details. With the saved Wi-Fi unreachable: until the
// display is back on a network, and dark when the power decision says off. Just after it is switched on the clock is
// not set, so that decision means nothing yet and the code shows.
bool showSetupCode(const SetupCodeInputs& in);

// setupMode: showSetupCode(). It shows the dim setup pattern even
// though the clock is not set (spec, "First-time setup"). Otherwise the power decision rules:
// off is brightness 0 with the frame kept; on is the user's brightness. The content is a cover
// when one exists, else the placeholder.
PanelTarget panelTarget(bool setupMode, bool powerOn, bool hasCover, uint8_t brightnessPct);

// After a cover download fails completely (plain and HTTPS both), the same cover id is not tried
// again for this long; a different id is fetched at once.
constexpr uint32_t COVER_RETRY_MS = 15000;

// Wrap-safe milliseconds from `then` to `now`.
inline uint32_t coverSinceMs(uint32_t now, uint32_t then) { return now - then; }

// failedId: the cover id whose download last failed ("" if none). wantedId: the id wanted now.
// sinceFailureMs: time since that failure. True when a fetch of wantedId may be tried.
bool coverRetryAllowed(const std::string& failedId, const std::string& wantedId, uint32_t sinceFailureMs);
