#pragma once
#include <stddef.h>
#include <stdint.h>

// Fixed-capacity text ring for the dev-only Wi-Fi log. Pure logic: the storage is supplied by the
// caller and there is no locking (the device wrapper in hw/dev_log.cpp holds a spinlock).
//
// Every line is prefixed "[<millis>] " when its first byte is written, so a partial line already
// carries its time stamp and an empty line is never prefixed on its own. '\r' is dropped.
// When full, the oldest bytes are overwritten. Readers address bytes by an absolute position
// (bytes ever written), so a reader that is overtaken simply skips to the oldest byte left.
class LogRing {
 public:
  LogRing(char* storage, size_t capacity) : buf_(storage), cap_(capacity) {}

  void write(uint32_t nowMs, const char* data, size_t n);

  size_t size() const { return count_; }
  // Absolute position of the oldest byte held (equals the write position when empty).
  uint32_t oldestPos() const { return total_ - static_cast<uint32_t>(count_); }
  // Copies up to max bytes starting at `pos` (moved up to the oldest byte if it was overwritten or
  // cleared), oldest first, and advances `pos` past them. Returns the byte count; 0 = caught up.
  size_t read(uint32_t& pos, char* dst, size_t max) const;
  // Drops everything held. Positions keep counting, so open readers stay valid.
  void clear();

 private:
  void put(char c);

  char* buf_;
  size_t cap_;
  size_t head_ = 0;     // next write index
  size_t count_ = 0;    // bytes held
  uint32_t total_ = 0;  // bytes ever written (wraps harmlessly)
  bool atLineStart_ = true;
};
