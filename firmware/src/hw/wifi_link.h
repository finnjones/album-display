#pragma once
#include <stdint.h>

#include <string>

#include "core/wifi_monitor.h"

// Device glue around WifiMonitor (core/wifi_monitor.h): feeds it Wi-Fi events, a signal sample every
// 5 s, router probes and traffic results, and acts on what it returns (probe the router, re-join).
// One WifiMonitor behind one FreeRTOS mutex. The mutex is a leaf lock: it is held only around calls
// into the monitor, never while logging, building JSON or calling into Wi-Fi, and never taken by a
// Wi-Fi event or ping callback (those only store into atomics, which loop() drains).
namespace wifi_link {

void begin();                                          // setup(), before prov::begin()
// Main loop task, every iteration. waitingForAddress: prov::waitingForAddress().
void loop(uint32_t nowMs, bool joined, bool blocked, bool waitingForAddress);
void noteOutbound(bool gotStatus);                     // Spotify task: an outbound request ran
void noteServed();                                     // main loop task: a local API reply was sent
bool takeWakePoll();                                   // Spotify task
SignalBand band();                                     // any task
WifiReadout readout();                                 // any task
int rssiForInfo();                                     // any task: the median, or INFO_NO_RSSI
std::string historyJson();                             // any task

}  // namespace wifi_link
