#include "core/log_ring.h"

void LogRing::put(char c) {
  buf_[head_] = c;
  head_ = (head_ + 1) % cap_;
  if (count_ < cap_) count_++;
  total_++;
}

void LogRing::write(uint32_t nowMs, const char* data, size_t n) {
  for (size_t i = 0; i < n; i++) {
    const char c = data[i];
    if (c == '\r') continue;
    if (atLineStart_) {
      char digits[10];
      size_t nd = 0;
      uint32_t v = nowMs;
      do {
        digits[nd++] = static_cast<char>('0' + v % 10);
        v /= 10;
      } while (v);
      put('[');
      while (nd) put(digits[--nd]);
      put(']');
      put(' ');
      atLineStart_ = false;
    }
    put(c);
    if (c == '\n') atLineStart_ = true;
  }
}

size_t LogRing::read(uint32_t& pos, char* dst, size_t max) const {
  const uint32_t oldest = oldestPos();
  if (static_cast<int32_t>(pos - oldest) < 0) pos = oldest;
  const uint32_t off = pos - oldest;
  if (off >= count_) return 0;
  size_t n = count_ - off;
  if (n > max) n = max;
  size_t idx = (head_ + cap_ - count_ + off) % cap_;
  for (size_t i = 0; i < n; i++) {
    dst[i] = buf_[idx];
    idx = (idx + 1) % cap_;
  }
  pos += static_cast<uint32_t>(n);
  return n;
}

void LogRing::clear() {
  head_ = 0;
  count_ = 0;
  atLineStart_ = true;
}
