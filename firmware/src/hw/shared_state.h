#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <stdint.h>

#include <atomic>
#include <string>
#include <vector>

#include "../core/idle_watch.h"
#include "../core/phone_link.h"
#include "../core/power.h"
#include "../core/settings.h"
#include "../core/spotify_limit.h"
#include "../core/spotify_service.h"

// State shared between the web task, the main loop and the Spotify task. Every read or write
// outside setup() holds `mutex`; hold it only briefly (no file or network I/O under it).
//
// The cover pixels are not kept here (RAM): they live in LittleFS /cover.bin (see cover_store)
// and in the panel's frame buffers. Only the Spotify task draws covers (see spotify_task.h).
struct SharedState {
  SemaphoreHandle_t mutex = nullptr;
  Settings settings;
  PowerController power;
  PowerDecision lastPower{false, PowerReason::ClockNotSynced, 0};  // written by the main loop
  // Any task, no lock: run the main loop's power decision and panel update on its next pass, not up to 200 ms later.
  std::atomic<bool> tickNow{false};
  bool online = false;  // station has an IP; mirrored from prov::online() by the main loop

  // Written only by the Spotify task, after the cover is on the panel.
  bool hasCover = false;
  std::string coverId, title;
  bool bootCoverDone = false;  // the saved cover (if any) has been restored at boot
  // Main loop -> Spotify task: the panel lost the cover (it drew a pattern); redraw it from flash.
  bool coverReloadPending = false;

  // The Spotify task; xTaskNotifyGive() wakes it at once after a request is queued here.
  TaskHandle_t worker = nullptr;

  LinkStatus link = LinkStatus::NotLinked;  // kept current by the Spotify task
  std::string lastError;
  LimitReadout limit;  // Spotify's holds and the request counts; republished by the Spotify task every pass
  // Written on every pass of the Spotify task: it is ready (online, linked, panel on, no hold, no update) and not in an
  // error backoff. The phone link plans its own checks by it.
  bool spotifyFree = false;

  // For the clock when nothing is playing (off_clock_hw works it out). spotifyPlaying: Spotify's last answer said music
  // plays; written by the Spotify task once that answer's cover is up or stored, cleared while the display is off.
  bool spotifyPlaying = false;
  bool spotifyChecking = false;  // the Spotify task is in a check (seconds of HTTPS) and cannot redraw the cover
  IdleWatch idle;

  // Requests from web_api to the Spotify task (the only code that touches SpotifyService).
  // pendingRefresh is a secret: never log it or put it in a response. The Spotify task
  // clears linkPending/unlinkPending and wipes the pending strings once applied.
  bool linkPending = false;
  bool unlinkPending = false;
  std::string pendingClientId, pendingRefresh;

  // The phone link (core/phone_link.h). The web task records messages and pictures; the Spotify task acts on them.
  PhoneLink phone;
  // At most one picture from the phone, waiting for the Spotify task; a newer one replaces it. Moved, never copied.
  std::vector<uint8_t> phoneJpeg;
  std::string phoneJpegId, phoneJpegAlbum;
#ifdef DEV_LOG_KEY
  uint32_t devHoldS = 0;  // development builds: POST /dev/hold asks the Spotify task to act as if Spotify said wait
#endif
};

// Wakes the Spotify task (if started) so it acts on a request without waiting out its sleep.
inline void wakeWorker(SharedState& s) {
  if (s.worker) xTaskNotifyGive(s.worker);
}

// Overwrites a secret's bytes before releasing its buffer (volatile, so the stores are kept).
inline void wipeSecret(std::string& s) {
  volatile char* p = s.empty() ? nullptr : &s[0];
  for (size_t i = 0; i < s.size(); i++) p[i] = 0;
  s.clear();
  s.shrink_to_fit();
}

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
