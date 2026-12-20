#include "hw/sys_stats.h"

#include <esp_heap_caps.h>
#include <esp_system.h>

#include <atomic>

namespace sys_stats {
namespace {

const char* gReset = "other";  // written once in begin(), before any other task starts
std::atomic<uint32_t> gHeapLow{UINT32_MAX};
std::atomic<uint32_t> gPollOk{0}, gPollFailed{0}, gPollOpened{0}, gPollReused{0};

const char* resetName(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "power_on";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_SW: return "software";
    default: return "other";
  }
}

}  // namespace

void begin() { gReset = resetName(esp_reset_reason()); }

const char* lastResetName() { return gReset; }

void noteHeapLow(uint32_t freeBytes) {
  uint32_t low = gHeapLow.load(std::memory_order_relaxed);
  while (freeBytes < low && !gHeapLow.compare_exchange_weak(low, freeBytes, std::memory_order_relaxed)) {
  }
}

HeapReadout heap() {
  HeapReadout h;
  h.free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_8BIT);
  h.largest = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  noteHeapLow(h.free);
  h.minFree = gHeapLow.load(std::memory_order_relaxed);
  return h;
}

void countPoll(bool gotStatus, bool reusedConnection) {
  (gotStatus ? gPollOk : gPollFailed).fetch_add(1, std::memory_order_relaxed);
  (reusedConnection ? gPollReused : gPollOpened).fetch_add(1, std::memory_order_relaxed);
}

PollReadout poll() {
  PollReadout p;
  p.ok = gPollOk.load(std::memory_order_relaxed);
  p.failed = gPollFailed.load(std::memory_order_relaxed);
  p.opened = gPollOpened.load(std::memory_order_relaxed);
  p.reused = gPollReused.load(std::memory_order_relaxed);
  return p;
}

}  // namespace sys_stats
