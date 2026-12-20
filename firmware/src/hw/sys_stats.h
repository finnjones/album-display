#pragma once
#include <stdint.h>

#include "core/api_json.h"

// Restart reason, 8-bit heap low-water mark and Spotify poll counters for GET /state. Everything but
// begin() is safe from any task (atomics, no lock).
namespace sys_stats {

void begin();                  // setup(): reads the restart reason once
const char* lastResetName();   // power_on | brownout | panic | watchdog | software | other
void noteHeapLow(uint32_t freeBytes);
HeapReadout heap();            // 8-bit heap free and largest block now; lowest figure noted since start
void countPoll(bool gotStatus, bool reusedConnection);  // Spotify task
PollReadout poll();

}  // namespace sys_stats
