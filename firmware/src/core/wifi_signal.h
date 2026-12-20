#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>

// Wi-Fi signal bands, the smoothing filter and drop-reason names. Pure logic, no Arduino.

enum class SignalBand : uint8_t { None, Good, Fair, Weak, VeryWeak };

// good >= -65, fair -66..-75, weak -76..-85, very_weak < -85.
SignalBand bandFor(int rssi);

// "", "good", "fair", "weak", "very_weak".
const char* bandName(SignalBand b);

// Transport time limit: 20 s on a weak link, 10 s otherwise.
uint32_t transportLimitMs(SignalBand b);

// Name of a Wi-Fi disconnect reason code; unnamed codes read "reason_<number>".
std::string dropReasonName(uint8_t code);

// The last 5 signal samples.
class SignalFilter {
 public:
  void add(int8_t rssi);
  void clear();
  size_t count() const { return count_; }
  // Median of the samples held; with an even count the weaker of the two middle values; 0 when empty.
  int8_t median() const;

 private:
  static constexpr size_t WINDOW = 5;
  int8_t samples_[WINDOW] = {};
  size_t next_ = 0;
  size_t count_ = 0;
};
