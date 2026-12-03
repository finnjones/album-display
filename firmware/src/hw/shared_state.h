#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <stdint.h>

#include <string>

#include "../core/power.h"
#include "../core/settings.h"
#include "../core/spotify_service.h"

// State shared between the web task, the main loop and the Spotify task. Every read or write
// outside setup() holds `mutex`; hold it only briefly (no file or network I/O under it).
//
// The cover pixels are not kept here (RAM): they live in LittleFS /cover.bin (see cover_store)
// and in the panel's frame buffers.
struct SharedState {
  SemaphoreHandle_t mutex = nullptr;
  Settings settings;
  PowerController power;
  PowerDecision lastPower{false, PowerReason::ClockNotSynced, 0};

  bool hasCover = false;
  std::string coverId, title;
  bool coverDirty = false;

  LinkStatus link = LinkStatus::NotLinked;  // kept current by the Spotify task
  std::string lastError;

  // Requests from web_api to the Spotify task (the only code that touches SpotifyService).
  // pendingRefresh is a secret: never log it or put it in a response. The Spotify task
  // clears linkPending/unlinkPending and wipes the pending strings once applied.
  bool linkPending = false;
  bool unlinkPending = false;
  std::string pendingClientId, pendingRefresh;
};

// RAII lock for SharedState::mutex.
class StateLock {
 public:
  explicit StateLock(SharedState& s) : m_(s.mutex) { xSemaphoreTake(m_, portMAX_DELAY); }
  ~StateLock() { xSemaphoreGive(m_); }
  StateLock(const StateLock&) = delete;
  StateLock& operator=(const StateLock&) = delete;

 private:
  SemaphoreHandle_t m_;
};
