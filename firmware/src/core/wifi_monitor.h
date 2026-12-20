#pragma once
#include <stdint.h>
#include <string>

#include "link_watch.h"
#include "wifi_history.h"
#include "wifi_signal.h"

// Composes the signal filter, the minute history and the link rules, and counts drops. Pure logic, no
// Arduino: every time is passed in.

struct WifiReadout {
  bool hasRssi = false;
  int8_t rssi = 0;
  SignalBand band = SignalBand::None;
  std::string bssid;
  uint8_t channel = 0;
  uint32_t drops = 0, rejoins = 0;
  std::string lastDrop;
  bool hasSinceOk = false;
  uint32_t sinceOkS = 0;
  bool probeOk = false;
};

class WifiMonitor {  // not thread-safe: the caller holds one lock around every call
 public:
  void onJoined(uint32_t nowMs, const std::string& bssid, uint8_t channel);
  void onDropped(uint32_t nowMs, uint8_t reason);  // every "disconnected" event may be passed in
  void onSample(uint32_t nowMs, int8_t rssi);
  void onOutbound(uint32_t nowMs, bool gotStatus);
  void onServed(uint32_t nowMs);
  void onProbeDone(uint32_t nowMs, bool answered);
  void onProbeSkipped();
  LinkAction step(uint32_t nowMs, bool joined, bool blocked, bool waitingForAddress = false);  // see LinkWatch::step
  bool takeWakePoll();
  SignalBand band() const;
  WifiReadout readout(uint32_t nowMs) const;
  const WifiHistory& history() const { return history_; }

 private:
  LinkWatch watch_;
  WifiHistory history_;
  SignalFilter filter_;
  bool joined_ = false;
  bool rejoinPending_ = false;  // step() returned Rejoin and no join has happened since
  std::string bssid_;
  uint8_t channel_ = 0;
  uint32_t drops_ = 0;
  std::string lastDrop_;
};
