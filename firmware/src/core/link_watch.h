#pragma once
#include <stdint.h>

// Proof of life, router probe, re-join and Spotify-poll wake rules. Pure logic, no Arduino: every time is
// passed in, and every comparison is a difference so it survives the 49.7-day millis() wrap.

constexpr uint32_t PROBE_QUIET_MS = 30000, PROBE_GAP_MS = 30000, WAKE_QUIET_MS = 30000;
constexpr uint32_t REJOIN_QUIET_MS = 120000, REJOIN_CALM_MS = 1800000;
constexpr uint8_t REJOIN_MIN_FAILURES = 2;
constexpr uint32_t REJOIN_GAP_MS[3] = {0, 300000, 900000};  // least time since the previous re-join, by level

enum class LinkAction : uint8_t { None, Probe, Rejoin };

class LinkWatch {
 public:
  void onJoined(uint32_t nowMs);                    // the station got an address
  void onProof(uint32_t nowMs);                     // proof of life
  void onFailure(uint32_t nowMs);                   // an outbound request failed in transport
  void onProbeDone(uint32_t nowMs, bool answered);  // a probe round ended
  void onProbeSkipped();                            // a round step() asked for could not be started
  // `waitingForAddress` (only with joined false): on the Wi-Fi without an address after a re-join of its own. The
  // display then re-joins again at the same growing waits; it has no address to probe from.
  LinkAction step(uint32_t nowMs, bool joined, bool blocked, bool waitingForAddress = false);
  bool takeWakePoll();  // true once per wake
  bool everProof() const { return everProof_; }
  uint32_t sinceProofMs(uint32_t nowMs) const { return nowMs - lastProof_; }  // meaningful only when everProof()
  bool probeEverOk() const { return probeEverOk_; }
  uint32_t rejoins() const { return rejoins_; }

 private:
  void moveQuietStart(uint32_t nowMs);
  bool rejoinIfDue(uint32_t nowMs);

  uint32_t quietStart_ = 0;
  uint8_t failures_ = 0;
  bool wake_ = false;
  bool everProof_ = false;
  uint32_t lastProof_ = 0;
  bool probeEverOk_ = false;
  bool probeInFlight_ = false;
  bool probedYet_ = false;
  uint32_t lastProbeStart_ = 0;
  uint8_t level_ = 0;
  uint32_t rejoins_ = 0;
  uint32_t lastRejoin_ = 0;
  bool triggerSeen_ = false;
  uint32_t lastTriggerMet_ = 0;
};
