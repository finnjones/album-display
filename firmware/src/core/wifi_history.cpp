#include "wifi_history.h"

static constexpr uint32_t MINUTE_MS = 60000;

void WifiHistory::noteSample(int8_t rssi) {
  if (curRssi_ == NO_RSSI || rssi < curRssi_) curRssi_ = rssi;
}

void WifiHistory::noteOk() { curOk_ = 1; }

void WifiHistory::noteFailed() {
  if (curOk_ != 1) curOk_ = 0;
}

void WifiHistory::push(int8_t rssi, int8_t ok) {
  size_t at = slot(count_);
  if (count_ == CAPACITY) {
    start_ = (start_ + 1) % CAPACITY;  // the oldest minute is overwritten
  } else {
    count_++;
  }
  rssi_[at] = rssi;
  ok_[at] = ok;
}

void WifiHistory::tick(uint32_t nowMs) {
  if (!opened_) {
    opened_ = true;
    minuteStartMs_ = nowMs;
    return;
  }
  uint32_t minutes = (uint32_t)(nowMs - minuteStartMs_) / MINUTE_MS;
  if (minutes == 0) return;
  push(curRssi_, curOk_);
  curRssi_ = NO_RSSI;
  curOk_ = -1;
  // Minutes that passed with no tick hold nothing; more than CAPACITY of them would overwrite everything anyway.
  uint32_t empties = minutes - 1;
  if (empties > CAPACITY) empties = CAPACITY;
  for (uint32_t i = 0; i < empties; i++) push(NO_RSSI, -1);
  minuteStartMs_ += minutes * MINUTE_MS;
}

int8_t WifiHistory::rssiMin(size_t i) const { return i < count_ ? rssi_[slot(i)] : NO_RSSI; }

int8_t WifiHistory::ok(size_t i) const { return i < count_ ? ok_[slot(i)] : -1; }
