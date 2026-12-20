#include "hw/wifi_link.h"

#include <Arduino.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <ping/ping_sock.h>

#include <atomic>

#include "core/api_json.h"
#include "hw/dev_log.h"
#include "hw/provisioning.h"

// Who may touch what:
// - Main loop task: everything below except the event ring's head and the ping atomics' stores. It alone
//   reads Wi-Fi state (address, channel, signal, gateway), creates ping sessions, re-joins and logs.
// - Spotify task: noteOutbound(), takeWakePoll(), band(), readout() and historyJson(): the monitor under
//   gMutex, nothing else.
// - Wi-Fi event task (Arduino's network events): onWifiEvent() only, which writes one ring slot and the
//   ring head (or the lost flag). No lock, no Wi-Fi call, no log.
// - Ping thread: onPingSuccess() / onPingEnd() only: two atomics, plus esp_ping_stop() and
//   esp_ping_delete_session() on its own session. After a session has started, the main loop never
//   touches its handle again (the thread frees it shortly after on_ping_end, so a late call could write
//   freed memory); it only watches gPingEnded.

namespace wifi_link {
namespace {

constexpr uint32_t SAMPLE_MS = 5000;
constexpr uint32_t PROBE_GIVE_UP_MS = 15000;  // a round of 3 echoes ends within about 4 s

// ---- The monitor and its lock (leaf lock: nothing else is taken, called or logged while held). ----
StaticSemaphore_t gMutexBuf;
SemaphoreHandle_t gMutex = nullptr;  // null until begin(): the public functions then do nothing
WifiMonitor gMonitor;
uint32_t gMonitorMs = 0;  // the latest time handed to the monitor

class Locked {
 public:
  Locked() : held_(gMutex != nullptr && xSemaphoreTake(gMutex, portMAX_DELAY) == pdTRUE) {}
  ~Locked() {
    if (held_) xSemaphoreGive(gMutex);
  }
  explicit operator bool() const { return held_; }

 private:
  bool held_;
};

// Call with gMutex held. Times come from several tasks, each read a little before its call reaches the
// monitor, so they can arrive slightly out of order; the monitor only ever sees time move forward.
uint32_t monitorTime(uint32_t t) {
  if ((int32_t)(t - gMonitorMs) > 0) gMonitorMs = t;
  return gMonitorMs;
}

// ---- Wi-Fi events: single producer (the event task), single consumer (loop()). ----
constexpr uint32_t EVENT_SLOTS = 32;  // a power of two, so the free-running indexes wrap cleanly
constexpr uint32_t EV_JOIN = 0x100;   // otherwise a drop, with the reason code in the low byte
std::atomic<uint32_t> gEvents[EVENT_SLOTS];
std::atomic<uint32_t> gEvHead{0};  // written by the event task only
std::atomic<uint32_t> gEvTail{0};  // written by loop() only
std::atomic<bool> gEvLost{false};  // the ring was full and an event was dropped

void pushEvent(uint32_t ev) {
  const uint32_t h = gEvHead.load(std::memory_order_relaxed);
  if (h - gEvTail.load(std::memory_order_acquire) >= EVENT_SLOTS) {
    gEvLost.store(true, std::memory_order_release);
    return;
  }
  gEvents[h % EVENT_SLOTS].store(ev, std::memory_order_relaxed);
  gEvHead.store(h + 1, std::memory_order_release);
}

void onWifiEvent(arduino_event_id_t event, arduino_event_info_t info) {
  if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
    pushEvent(EV_JOIN);
  } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    pushEvent(info.wifi_sta_disconnected.reason);
  }
}

// ---- Router probe: the ping thread's side. ----
std::atomic<bool> gPingAnswered{false};
std::atomic<bool> gPingEnded{false};

void onPingSuccess(esp_ping_handle_t hdl, void*) {
  gPingAnswered.store(true, std::memory_order_relaxed);
  esp_ping_stop(hdl);  // one answer is enough; the round ends after the current interval
}

void onPingEnd(esp_ping_handle_t hdl, void*) {
  esp_ping_delete_session(hdl);  // the thread frees the session once this returns
  gPingEnded.store(true, std::memory_order_release);
}

// ---- Main loop state. ----
bool gJoinedSeen = false;  // a join was drained and no drop since: samples may be passed in
uint32_t gJoinedAtMs = 0;
uint32_t gLastSampleMs = 0;
bool gSessionBusy = false;   // a ping session exists whose end has not been seen
bool gRoundOpen = false;     // the monitor still waits for this round's onProbeDone / onProbeSkipped
bool gRoundSpoiled = false;  // the link dropped, a re-join began or a blocked spell began during it
uint32_t gRoundStartMs = 0;

void sample(uint32_t nowMs) {
  gLastSampleMs = nowMs;
  const int8_t rssi = WiFi.RSSI();
  if (rssi == 0) return;  // 0 means no reading
  Locked l;
  if (l) gMonitor.onSample(monitorTime(nowMs), rssi);
}

void handleJoin(uint32_t nowMs) {
  String b = WiFi.BSSIDstr();
  b.toLowerCase();
  const std::string bssid(b.c_str(), b.length());
  const int32_t channel = WiFi.channel();
  const int8_t rssi = WiFi.RSSI();
  {
    Locked l;
    if (l) {
      const uint32_t t = monitorTime(nowMs);
      gMonitor.onJoined(t, bssid, (uint8_t)channel);
      if (rssi != 0) gMonitor.onSample(t, rssi);
    }
  }
  gJoinedSeen = true;
  gJoinedAtMs = nowMs;
  gLastSampleMs = nowMs;
  DEV_LOGF("wifi: joined %s ch %d rssi %d\n", bssid.c_str(), (int)channel, (int)rssi);
}

void handleDrop(uint32_t nowMs, uint8_t reason) {
  if (!gJoinedSeen) {  // a failed reconnect attempt: the monitor ignores it, and it is not logged
    Locked l;
    if (l) gMonitor.onDropped(monitorTime(nowMs), reason);
    return;
  }
#ifdef DEV_LOG_KEY
  WifiReadout was;
#endif
  {
    Locked l;
    if (l) {
      const uint32_t t = monitorTime(nowMs);
#ifdef DEV_LOG_KEY
      was = gMonitor.readout(t);
#endif
      gMonitor.onDropped(t, reason);
    }
  }
  gJoinedSeen = false;
  if (gRoundOpen) gRoundSpoiled = true;
  DEV_LOGF("wifi: dropped %s (was %s ch %u rssi %d)\n", dropReasonName(reason).c_str(), was.bssid.c_str(),
           (unsigned)was.channel, (int)was.rssi);
}

// In the order they happened. If the ring overflowed (the main loop was held up for a long time), the
// newest events were lost: line the monitor up with the station's real state (reason of such a drop
// unknown, reads "reason_0").
void drainEvents(uint32_t nowMs, bool joined) {
  uint32_t t = gEvTail.load(std::memory_order_relaxed);
  const uint32_t h = gEvHead.load(std::memory_order_acquire);
  for (; t != h; t++) {
    const uint32_t ev = gEvents[t % EVENT_SLOTS].load(std::memory_order_relaxed);
    if (ev & EV_JOIN) handleJoin(nowMs);
    else handleDrop(nowMs, (uint8_t)(ev & 0xFF));
  }
  gEvTail.store(t, std::memory_order_release);
  if (gEvLost.exchange(false, std::memory_order_acq_rel)) {
    if (joined && !gJoinedSeen) handleJoin(nowMs);
    else if (!joined && gJoinedSeen) handleDrop(nowMs, 0);
  }
}

// Starts one round of 3 echoes to the gateway. False when none was started (the caller reports it
// skipped); never a second session while one exists.
bool startProbe(uint32_t nowMs) {
  if (gSessionBusy) return false;  // a given-up round's session has not ended yet
  const IPAddress gw = WiFi.gatewayIP();
  if (gw.type() != IPv4 || (uint32_t)gw == 0) return false;
  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  IP_ADDR4(&cfg.target_addr, gw[0], gw[1], gw[2], gw[3]);
  cfg.count = 3;
  cfg.interval_ms = 1000;
  cfg.timeout_ms = 1000;
  cfg.data_size = 32;
  esp_ping_callbacks_t cbs = {};
  cbs.on_ping_success = onPingSuccess;
  cbs.on_ping_end = onPingEnd;
  gPingAnswered.store(false, std::memory_order_relaxed);
  gPingEnded.store(false, std::memory_order_relaxed);
  esp_ping_handle_t session = nullptr;
  if (esp_ping_new_session(&cfg, &cbs, &session) != ESP_OK) return false;
  if (esp_ping_start(session) != ESP_OK) {
    esp_ping_delete_session(session);  // never started: its thread is idle and frees itself
    return false;
  }
  gSessionBusy = true;
  gRoundOpen = true;
  gRoundSpoiled = false;
  gRoundStartMs = nowMs;
  return true;
}

// Reports the open round once its session has ended (or once it has run far too long), exactly once.
void finishProbe(uint32_t nowMs) {
  if (!gSessionBusy) return;
  if (gPingEnded.load(std::memory_order_acquire)) {
    gSessionBusy = false;
    if (!gRoundOpen) return;  // already reported as skipped when it was given up
    gRoundOpen = false;
    const bool answered = gPingAnswered.load(std::memory_order_relaxed);
    Locked l;
    if (!l) return;
    if (gRoundSpoiled) gMonitor.onProbeSkipped();
    else gMonitor.onProbeDone(monitorTime(nowMs), answered);
    return;
  }
  if (gRoundOpen && nowMs - gRoundStartMs >= PROBE_GIVE_UP_MS) {
    gRoundOpen = false;  // the session stays busy until it ends: no new one before that
    {
      Locked l;
      if (l) gMonitor.onProbeSkipped();
    }
    DEV_LOGF("wifi: probe round did not end, given up\n");
  }
}

void rejoin(uint32_t nowMs, const WifiReadout& r) {
  uint32_t quietS = (nowMs - gJoinedAtMs) / 1000;
  if (r.hasSinceOk && r.sinceOkS < quietS) quietS = r.sinceOkS;
  DEV_LOGF("wifi: re-joining (quiet %u s)\n", (unsigned)quietS);
  (void)quietS;
  if (gRoundOpen) gRoundSpoiled = true;
  if (!prov::rejoin()) DEV_LOGF("wifi: re-join not started (hotspot up or no saved network)\n");
}

}  // namespace

void begin() {
  if (gMutex) return;
  gMutex = xSemaphoreCreateMutexStatic(&gMutexBuf);
  WiFi.onEvent(onWifiEvent, ARDUINO_EVENT_WIFI_STA_GOT_IP);
  WiFi.onEvent(onWifiEvent, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
}

void loop(uint32_t nowMs, bool joined, bool blocked, bool waitingForAddress) {
  if (!gMutex) return;
  drainEvents(nowMs, joined);
  if (gJoinedSeen && nowMs - gLastSampleMs >= SAMPLE_MS) sample(nowMs);
  if (gRoundOpen && (!gJoinedSeen || !joined || blocked)) gRoundSpoiled = true;
  finishProbe(nowMs);

  LinkAction action;
  WifiReadout r;
  {
    Locked l;
    if (!l) return;
    const uint32_t t = monitorTime(nowMs);
    action = gMonitor.step(t, joined, blocked, waitingForAddress);
    if (action == LinkAction::Rejoin) r = gMonitor.readout(t);
  }
  if (action == LinkAction::Probe && !startProbe(nowMs)) {
    Locked l;
    if (l) gMonitor.onProbeSkipped();
  } else if (action == LinkAction::Rejoin) {
    rejoin(nowMs, r);
  }
}

void noteOutbound(bool gotStatus) {
  Locked l;
  if (l) gMonitor.onOutbound(monitorTime(millis()), gotStatus);
}

void noteServed() {
  Locked l;
  if (l) gMonitor.onServed(monitorTime(millis()));
}

bool takeWakePoll() {
  Locked l;
  return l && gMonitor.takeWakePoll();
}

SignalBand band() {
  Locked l;
  return l ? gMonitor.band() : SignalBand::None;
}

WifiReadout readout() {
  Locked l;
  if (!l) return WifiReadout();
  return gMonitor.readout(monitorTime(millis()));
}

int rssiForInfo() {
  const WifiReadout r = readout();
  return r.hasRssi ? r.rssi : INFO_NO_RSSI;
}

std::string historyJson() {
  WifiHistory copy;  // 240 bytes of entries: copied under the lock, turned into JSON outside it
  {
    Locked l;
    if (l) copy = gMonitor.history();
  }
  return wifiHistoryToJson(copy);
}

}  // namespace wifi_link
