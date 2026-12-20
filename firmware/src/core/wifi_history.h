#pragma once
#include <stddef.h>
#include <stdint.h>

// 120 one-minute entries of Wi-Fi signal and whether anything got through. Ring of two int8_t arrays,
// no heap. Pure logic, no Arduino.
class WifiHistory {
 public:
  static constexpr size_t CAPACITY = 120;
  static constexpr int8_t NO_RSSI = 127;  // no sample in that minute: not joined

  void noteSample(int8_t rssi);  // keeps the weakest sample of the open minute
  void noteOk();                 // something got through
  void noteFailed();             // something was tried and failed
  // The first call opens a minute; later calls close one minute per 60000 ms elapsed.
  void tick(uint32_t nowMs);
  size_t size() const { return count_; }  // closed minutes, at most CAPACITY
  int8_t rssiMin(size_t i) const;         // i = 0 is the oldest
  int8_t ok(size_t i) const;              // 1, 0, or -1 when nothing was tried

 private:
  void push(int8_t rssi, int8_t ok);
  size_t slot(size_t i) const { return (start_ + i) % CAPACITY; }

  int8_t rssi_[CAPACITY] = {};
  int8_t ok_[CAPACITY] = {};
  size_t start_ = 0;  // ring index of the oldest closed minute
  size_t count_ = 0;
  bool opened_ = false;
  uint32_t minuteStartMs_ = 0;
  int8_t curRssi_ = NO_RSSI;
  int8_t curOk_ = -1;
};
