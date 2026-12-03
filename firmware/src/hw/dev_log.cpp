#include "hw/dev_log.h"

#ifdef DEV_LOG_KEY

#include "core/log_ring.h"

DevLogTee gDevLog;

namespace {

constexpr size_t RING_BYTES = 4096;  // static, not heap: RAM is tight during TLS
constexpr size_t WRITE_SLICE = 128;  // longest time interrupts stay masked on the write side

char sStorage[RING_BYTES];
LogRing sRing(sStorage, RING_BYTES);
portMUX_TYPE sMux = portMUX_INITIALIZER_UNLOCKED;

}  // namespace

size_t DevLogTee::write(const uint8_t* data, size_t n) {
  devLogHw().write(data, n);
  const uint32_t now = millis();
  for (size_t off = 0; off < n; off += WRITE_SLICE) {
    const size_t len = n - off < WRITE_SLICE ? n - off : WRITE_SLICE;
    portENTER_CRITICAL(&sMux);
    sRing.write(now, reinterpret_cast<const char*>(data + off), len);
    portEXIT_CRITICAL(&sMux);
  }
  return n;
}

namespace devlog {

size_t read(uint32_t& pos, char* dst, size_t max) {
  portENTER_CRITICAL(&sMux);
  const size_t n = sRing.read(pos, dst, max);
  portEXIT_CRITICAL(&sMux);
  return n;
}

uint32_t oldestPos() {
  portENTER_CRITICAL(&sMux);
  const uint32_t p = sRing.oldestPos();
  portEXIT_CRITICAL(&sMux);
  return p;
}

void clear() {
  portENTER_CRITICAL(&sMux);
  sRing.clear();
  portEXIT_CRITICAL(&sMux);
}

}  // namespace devlog

#endif
