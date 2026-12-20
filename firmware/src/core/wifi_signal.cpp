#include "wifi_signal.h"

SignalBand bandFor(int rssi) {
  if (rssi >= -65) return SignalBand::Good;
  if (rssi >= -75) return SignalBand::Fair;
  if (rssi >= -85) return SignalBand::Weak;
  return SignalBand::VeryWeak;
}

const char* bandName(SignalBand b) {
  switch (b) {
    case SignalBand::Good: return "good";
    case SignalBand::Fair: return "fair";
    case SignalBand::Weak: return "weak";
    case SignalBand::VeryWeak: return "very_weak";
    default: return "";
  }
}

uint32_t transportLimitMs(SignalBand b) {
  return (b == SignalBand::Weak || b == SignalBand::VeryWeak) ? 20000 : 10000;
}

std::string dropReasonName(uint8_t code) {
  switch (code) {
    case 1: return "unspecified";
    case 2: return "auth_expire";
    case 3: return "auth_leave";
    case 4: return "assoc_expire";
    case 5: return "assoc_toomany";
    case 6: return "not_authed";
    case 7: return "not_assoced";
    case 8: return "assoc_leave";
    case 15: return "4way_handshake_timeout";
    case 200: return "beacon_timeout";
    case 201: return "no_ap_found";
    case 202: return "auth_fail";
    case 203: return "assoc_fail";
    case 204: return "handshake_timeout";
    case 205: return "connection_fail";
    case 206: return "ap_tsf_reset";
    case 207: return "roaming";
    default: return "reason_" + std::to_string((unsigned)code);
  }
}

void SignalFilter::add(int8_t rssi) {
  samples_[next_] = rssi;
  next_ = (next_ + 1) % WINDOW;
  if (count_ < WINDOW) count_++;
}

void SignalFilter::clear() {
  next_ = 0;
  count_ = 0;
}

int8_t SignalFilter::median() const {
  if (count_ == 0) return 0;
  int8_t sorted[WINDOW];
  for (size_t i = 0; i < count_; i++) sorted[i] = samples_[i];  // order is irrelevant; only count_ are valid
  for (size_t i = 1; i < count_; i++) {
    int8_t v = sorted[i];
    size_t j = i;
    while (j > 0 && sorted[j - 1] > v) {
      sorted[j] = sorted[j - 1];
      j--;
    }
    sorted[j] = v;
  }
  // Ascending order: for an even count the lower middle value is the weaker one.
  return sorted[(count_ - 1) / 2];
}
