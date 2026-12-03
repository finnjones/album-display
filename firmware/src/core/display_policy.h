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
// a different id has come along (a progressive JPEG would otherwise be downloaded every 5 s).
bool shouldFetchCover(const NowPlaying& np, const std::string& shownId, const std::string& undecodableId);

// What the panel should show.
enum class PanelContent { Setup, Placeholder, Cover };

struct PanelTarget {
  PanelContent content;
  uint8_t brightnessPct;  // 0-100, before the 50% ceiling
};

constexpr uint8_t SETUP_BRIGHTNESS_PCT = 10;

// setupMode: first-time setup (hotspot up, no Wi-Fi saved). It shows the dim setup pattern even
// though the clock is not set (spec, "First-time setup"). Otherwise the power decision rules:
// off is brightness 0 with the frame kept; on is the user's brightness. The content is a cover
// when one exists, else the placeholder.
PanelTarget panelTarget(bool setupMode, bool powerOn, bool hasCover, uint8_t brightnessPct);
