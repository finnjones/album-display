#pragma once
// Development-only Wi-Fi log (see docs/api.md, GET /log). Everything here exists only when
// DEV_LOG_KEY is defined; release builds drop that flag and compile none of it.
//
// platformio.ini force-includes this header into our own sources only (build_src_flags), so every
// `Serial` in src/ becomes the tee below; libraries keep the real Serial. The tee prints to the
// hardware UART as before and also copies each line, prefixed "[millis] ", into a 4 KB static ring.
#ifdef DEV_LOG_KEY

#include <Arduino.h>
#include <HardwareSerial.h>
#include <stdint.h>

// The real UART. Defined before `Serial` is redirected below. Use it for anything that must NOT
// reach the ring (the device-key line).
inline HardwareSerial& devLogHw() { return Serial; }

class DevLogTee : public Print {
 public:
  void begin(unsigned long baud) { devLogHw().begin(baud); }
  void flush() { devLogHw().flush(); }
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* data, size_t n) override;
  using Print::write;
};

extern DevLogTee gDevLog;

namespace devlog {
// Copies up to max bytes from absolute position `pos` (advanced), oldest first. 0 = caught up.
size_t read(uint32_t& pos, char* dst, size_t max);
uint32_t oldestPos();
void clear();
}  // namespace devlog

#undef Serial  // the core may define it as Serial0
#define Serial gDevLog
#define DEV_LOGF(...) gDevLog.printf(__VA_ARGS__)

#else

#define DEV_LOGF(...) ((void)0)

#endif
