#include "wifi_monitor.h"

void WifiMonitor::onJoined(uint32_t nowMs, const std::string& bssid, uint8_t channel) {
  joined_ = true;
  rejoinPending_ = false;
  filter_.clear();
  bssid_ = bssid;
  channel_ = channel;
  watch_.onJoined(nowMs);
}

void WifiMonitor::onDropped(uint32_t, uint8_t reason) {
  if (!joined_) return;  // the framework repeats the event at every failed retry: one loss counts once
  joined_ = false;
  filter_.clear();
  bssid_.clear();
  channel_ = 0;
  if (rejoinPending_) return;  // the display dropped the link itself
  drops_++;
  lastDrop_ = dropReasonName(reason);
}

void WifiMonitor::onSample(uint32_t, int8_t rssi) {
  filter_.add(rssi);
  history_.noteSample(rssi);
}

void WifiMonitor::onOutbound(uint32_t nowMs, bool gotStatus) {
  if (gotStatus) {
    watch_.onProof(nowMs);
    history_.noteOk();
  } else {
    watch_.onFailure(nowMs);
    history_.noteFailed();
  }
}

void WifiMonitor::onServed(uint32_t nowMs) {
  watch_.onProof(nowMs);
  history_.noteOk();
}

void WifiMonitor::onProbeDone(uint32_t nowMs, bool answered) {
  const bool knewRouter = watch_.probeEverOk();
  watch_.onProbeDone(nowMs, answered);  // always passes through: it clears the probe-in-flight state
  if (answered) {
    history_.noteOk();
  } else if (knewRouter) {
    history_.noteFailed();
  }
}

void WifiMonitor::onProbeSkipped() { watch_.onProbeSkipped(); }

LinkAction WifiMonitor::step(uint32_t nowMs, bool joined, bool blocked, bool waitingForAddress) {
  history_.tick(nowMs);
  if (!joined) history_.noteFailed();
  const LinkAction a = watch_.step(nowMs, joined, blocked, waitingForAddress);
  if (a == LinkAction::Rejoin) rejoinPending_ = true;
  return a;
}

bool WifiMonitor::takeWakePoll() { return watch_.takeWakePoll(); }

SignalBand WifiMonitor::band() const { return filter_.count() > 0 ? bandFor(filter_.median()) : SignalBand::None; }

WifiReadout WifiMonitor::readout(uint32_t nowMs) const {
  WifiReadout r;
  if (filter_.count() > 0) {
    r.hasRssi = true;
    r.rssi = filter_.median();
    r.band = bandFor(r.rssi);
  }
  r.bssid = bssid_;
  r.channel = channel_;
  r.drops = drops_;
  r.rejoins = watch_.rejoins();
  r.lastDrop = lastDrop_;
  if (watch_.everProof()) {
    r.hasSinceOk = true;
    r.sinceOkS = watch_.sinceProofMs(nowMs) / 1000;
  }
  r.probeOk = watch_.probeEverOk();
  return r;
}
