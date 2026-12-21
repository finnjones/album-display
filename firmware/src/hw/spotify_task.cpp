#include "hw/spotify_task.h"

#include <Arduino.h>
#include <esp_heap_caps.h>

#include <atomic>
#include <exception>
#include <string>
#include <vector>

#include "config.h"
#include "core/cover_recency.h"
#include "core/cover_url.h"
#include "core/display_policy.h"
#include "core/image.h"
#include "core/poll_policy.h"
#include "core/spotify_service.h"
#include "hw/cover_store.h"
#include "hw/dev_log.h"
#include "hw/https_transport.h"
#include "hw/jpeg.h"
#include "hw/nvs_store.h"
#include "hw/ota.h"
#include "hw/panel.h"
#include "hw/setup_show_hw.h"
#include "hw/wallclock.h"
#include "hw/wifi_link.h"

namespace spotify_task {
namespace {

// Stack: the loop task (8,192 B) ran the same TLS + JSON + decode + LittleFS path in the Task 7/8
// smoke runs with a lowest free stack of 3,120-3,408 B, i.e. ~5.1 KB used at peak. 8 KB keeps
// ~3 KB of margin; the "spotify: ... stack free" line per poll cycle shows the real low-water
// mark, so this can be trimmed (each KB comes straight out of the TLS-time heap) once measured.
constexpr uint32_t STACK_BYTES = 8192;
constexpr UBaseType_t PRIORITY = 1;  // same as the Arduino loop task; Wi-Fi/lwIP run far higher
constexpr BaseType_t CORE = 0;
constexpr size_t MAX_JPEG_BYTES = 32768;
constexpr const char* KEY_COVER_SEEN = "cover_seen";  // CoverRecency::storedForm() of the saved cover
constexpr uint32_t IDLE_CHECK_MS = 1000;  // longest sleep before re-checking state

// lastError codes (docs/api.md).
constexpr const char* ERR_LINK_SAVE = "spotify_link_save_failed";
constexpr const char* ERR_UNREACHABLE = "spotify_unreachable";
constexpr const char* ERR_RATE_LIMITED = "spotify_rate_limited";
constexpr const char* ERR_DOWNLOAD = "cover_download_failed";
constexpr const char* ERR_DECODE = "cover_decode_failed";
constexpr const char* ERR_SAVE = "cover_save_failed";
constexpr const char* ERR_NO_MEMORY = "out_of_memory";

SharedState* gS = nullptr;
HttpsTransport gTransport;
NvsStore gStore("album");          // same namespace as the Spotify keys always used
SpotifyService* gSpotify = nullptr;  // built in start(): NVS is not ready during static init

// Task-local state (no lock needed).
RecentPolicy gRecent;
std::string gShownId, gShownTitle;  // mirror of what this task last put on the panel
CoverRecency gRecency;  // when the cover on the panel was last known to be playing
std::string gUndecodableId;
std::string gFailedFetchId;     // cover id whose download last failed completely
uint32_t gFailedFetchAtMs = 0;
std::string gHeldLoggedId;      // id for which the holding-back line was already printed
PlayState gLastState = PlayState::Nothing;
uint8_t gErrors = 0;
uint32_t gRetryAfterS = 0;
LinkStatus gPublishedLink = LinkStatus::NotLinked;
uint32_t gPollEndMs = 0;      // when the last currently-playing request finished (0: none this cycle)
uint32_t gPollElapsedMs = 0;  // how long that request took, cover download not included
bool gPollNow = false;  // a new link: poll at once even if a poll is already scheduled

#if HOLD_SPOTIFY_CONNECTION
std::atomic<bool> gShowRunning{false};  // set by the main loop; read on every pass (each at most 1 s apart)
bool showRunning() { return gShowRunning.load(); }
#else
bool showRunning() { return false; }
#endif

uint32_t heap8() { return (uint32_t)heap_caps_get_free_size(MALLOC_CAP_8BIT); }

const char* playName(PlayState s) {
  switch (s) {
    case PlayState::Playing: return "playing";
    case PlayState::Paused: return "paused";
    default: return "nothing";
  }
}

const char* linkName(LinkStatus s) {
  switch (s) {
    case LinkStatus::Linked: return "linked";
    case LinkStatus::NeedsRelink: return "needs_relink";
    default: return "not_linked";
  }
}

void setError(const char* code) {
  StateLock lock(*gS);
  gS->lastError = code;
}

// Clears lastError only if it is `code` (a later success undoes only its own failure).
void clearError(const char* code) {
  StateLock lock(*gS);
  if (gS->lastError == code) gS->lastError.clear();
}

void publishLink() {
  LinkStatus st = gSpotify->status();
  {
    StateLock lock(*gS);
    gS->link = st;
  }
  if (st != gPublishedLink) {
    Serial.printf("spotify: link %s -> %s\n", linkName(gPublishedLink), linkName(st));
    if (st == LinkStatus::NeedsRelink) Serial.println("spotify: refresh token rejected; polling stopped until re-link");
    gPublishedLink = st;
  }
}

// Draws px and publishes it as the current cover, as one step against the main loop's drawing.
void showCover(const uint16_t* px, const std::string& id, const std::string& title) {
  if (setup_show_hw::presentCover(px, id, title)) return;  // the setup show slid it in and published it
  panel::Lock pl;
  panel::draw565(px);
  StateLock lock(*gS);
  gS->hasCover = true;
  gS->coverId = id;
  gS->title = title;
}

// Writes when the shown cover was last seen playing, once it is due (a new cover, or 10 minutes on).
uint32_t gRecencyFailedAtMs = 0;  // a write failed: the next try waits a minute, not a poll
void storeRecency() {
  if (!gRecency.storeDue()) return;
  if (gRecencyFailedAtMs != 0 && millis() - gRecencyFailedAtMs < 60000) return;
  if (gStore.putString(KEY_COVER_SEEN, gRecency.storedForm())) {
    gRecency.stored();
    gRecencyFailedAtMs = 0;
  } else {
    const uint32_t t = millis();
    gRecencyFailedAtMs = t ? t : 1;
  }
}

// Restores /cover.bin onto the panel. Returns false (and publishes "no cover") when there is no
// usable saved cover. Allocates ~16 KB for a moment; never called while TLS is open.
bool restoreSavedCover() {
  std::string id;
  bool ok;
  {
    std::vector<uint8_t> blob;
    std::vector<uint16_t> px(COVER_PIXELS);
    ok = cover_store::load(blob) && unpackSavedCover(blob, id, px.data());
    std::vector<uint8_t>().swap(blob);
    if (ok) showCover(px.data(), id, std::string());  // the title is not saved; the next poll fills it
  }
  if (!ok) {
    panel::Lock pl;  // same lock order as showCover, so the loop sees one consistent change
    StateLock lock(*gS);
    gS->hasCover = false;
    gS->coverId.clear();
    gS->title.clear();
    id.clear();
  }
  gShownId = id;
  gShownTitle.clear();
  std::string seen;
  if (!ok || !gStore.getString(KEY_COVER_SEEN, seen)) seen.clear();
  gRecency.restore(id, seen);
  return ok;
}

// Download, decode, resample, show, save. Any failure keeps the old cover. fromHistory: np is a recently-played
// answer, and its time is when it was played.
void fetchCover(const NowPlaying& np, bool fromHistory) {
  const uint32_t t0 = millis();
  std::vector<uint16_t> px;
  uint16_t w = 0, h = 0;
  const uint8_t scale = jpegScaleFor(np.imageWidth);
  {
    std::vector<uint8_t> img;
    std::vector<uint16_t> dec;
    // Plain HTTP from i.scdn.co first (no TLS handshake); if that does not give a 200 with an
    // image the decoder accepts, the original HTTPS URL once. Never two connections at once.
    const std::string plainUrl = plainCoverUrl(np.imageUrl);
    bool downloaded = false, decoded = false;
    for (int attempt = plainUrl.empty() ? 1 : 0; attempt < 2 && !decoded; ++attempt) {
      if (attempt == 1 && !plainUrl.empty()) Serial.println("cover: plain fetch failed, trying https");
      std::vector<uint8_t>().swap(img);
      std::vector<uint16_t>().swap(dec);
      DEV_LOGF("cover: %s download start\n", np.coverId.c_str());
      downloaded = gTransport.download(attempt == 0 ? plainUrl : np.imageUrl, img, MAX_JPEG_BYTES);
      DEV_LOGF("cover: %s download %s, %u B, %u ms\n", np.coverId.c_str(), downloaded ? "done" : "FAILED",
               (unsigned)img.size(), (unsigned)(millis() - t0));
      if (!downloaded) {  // the connection is closed on return
        if (ota::uploading()) return;  // refused or cut short by an OTA upload: not a failure
        continue;
      }
      decoded = jpeg::decode(img, scale, dec, w, h);
      DEV_LOGF("cover: decode %s at %u ms\n", decoded ? "done" : "FAILED", (unsigned)(millis() - t0));
    }
    if (!downloaded) {
      Serial.printf("cover: %s download failed; keeping the old cover\n", np.coverId.c_str());
      gFailedFetchId = np.coverId;
      gFailedFetchAtMs = millis();
      gHeldLoggedId.clear();
      setError(ERR_DOWNLOAD);
      return;
    }
    if (!decoded) {
      Serial.printf("cover: %s decode failed (%u B, scale %u; progressive?); keeping the old cover\n",
                    np.coverId.c_str(), (unsigned)img.size(), scale);
      gUndecodableId = np.coverId;
      setError(ERR_DECODE);
      return;
    }
    std::vector<uint8_t>().swap(img);
    if (w == PANEL_W && h == PANEL_H) {
      px.swap(dec);
    } else {
      px.resize(COVER_PIXELS);
      resampleTo64(dec.data(), w, h, px.data());
    }
  }

  showCover(px.data(), np.coverId, np.title);
  DEV_LOGF("cover: draw done at %u ms\n", (unsigned)(millis() - t0));
  gShownId = np.coverId;
  gShownTitle = np.title;
  gRecency.shown(np.coverId, fromHistory ? np.spotifyAtMs : 0);
  gUndecodableId.clear();
  gFailedFetchId.clear();
  clearError(ERR_DOWNLOAD);
  clearError(ERR_DECODE);
  clearError(ERR_NO_MEMORY);

  std::vector<uint8_t> blob;
  const bool packed = packCover(np.coverId, px.data(), blob);
  std::vector<uint16_t>().swap(px);
  const bool saved = packed && cover_store::save(blob);
  if (saved) clearError(ERR_SAVE);
  else setError(ERR_SAVE);
  Serial.printf("cover: %s \"%s\" shown (%ux%u at scale %u, %u ms), %s | heap8 %u\n", np.coverId.c_str(),
                np.title.c_str(), w, h, scale, (unsigned)(millis() - t0), saved ? "saved" : "SAVE FAILED",
                (unsigned)heap8());
}

void applyCover(const NowPlaying& np, bool fromHistory) {
  if (np.hasCover && np.coverId == gShownId) {
    if (np.title != gShownTitle) {  // e.g. first poll after a restore from flash
      gShownTitle = np.title;
      StateLock lock(*gS);
      gS->title = np.title;
    }
    return;
  }
  if (!shouldFetchCover(np, gShownId, gUndecodableId)) return;
  if (!coverRetryAllowed(gFailedFetchId, np.coverId, coverSinceMs(millis(), gFailedFetchAtMs))) {
    if (gHeldLoggedId != np.coverId) {  // once per held-back cover, not on every poll
      gHeldLoggedId = np.coverId;
      Serial.printf("cover: %s failed to download; holding back retries for %u s\n", np.coverId.c_str(),
                    (unsigned)(COVER_RETRY_MS / 1000));
    }
    return;
  }
  if (fromHistory && !gRecency.recentMayReplace(np.spotifyAtMs)) {
    Serial.printf("cover: %s from recently-played was played before %s was last seen playing; keeping it\n",
                  np.coverId.c_str(), gShownId.c_str());
    return;
  }
  fetchCover(np, fromHistory);
}

// Handles one poll result. Returns false when the cycle should stop here (failure or no link).
bool handle(const PollResult& r, bool nowPlaying) {
  publishLink();
  if (r.link != LinkStatus::Linked) return false;
  if (r.rateLimited) {
    gRetryAfterS = r.retryAfterS;
    if (r.retryAfterS == 0 && gErrors < 255) gErrors++;  // 429 without Retry-After: back off
    setError(ERR_RATE_LIMITED);
    return false;
  }
  if (r.networkError) {
    if (gErrors < 255) gErrors++;
    setError(ERR_UNREACHABLE);
    return false;
  }
  gErrors = 0;
  clearError(ERR_UNREACHABLE);
  clearError(ERR_RATE_LIMITED);
  if (nowPlaying) gLastState = r.np.state;
  applyCover(r.np, !nowPlaying);
  if (nowPlaying && r.np.hasCover && r.np.coverId == gShownId) {
    gRecency.seenPlaying(wallclock::epochMs(), r.np.spotifyAtMs);
  }
  storeRecency();
  return true;
}

void callRecent() {
  if (ota::uploading()) return;
  PollResult rr = gSpotify->pollRecentlyPlayed(millis());
  if (ota::uploading()) return;  // the transport refused it: drop the result, change no state
  gRecent.onRecent(rr);
  Serial.printf("spotify: recently-played -> %s%s%s\n", rr.np.hasCover ? rr.np.coverId.c_str() : "no cover",
                rr.networkError ? " (network error)" : "", rr.rateLimited ? " (rate limited)" : "");
  handle(rr, false);
}

// One poll cycle: recently-played if due (boot / new link), currently-playing, then
// recently-played again if currently-playing just went to Nothing.
void cycle() {
  gRetryAfterS = 0;
  gPollEndMs = 0;
  gPollElapsedMs = 0;
  if (ota::uploading()) return;
  if (gRecent.due()) {
    callRecent();
    if (ota::uploading()) return;
    if (gRecent.due()) return;  // still due: it failed; back off before trying again
  }
  const uint32_t pollStart = millis();
  PollResult r = gSpotify->pollNowPlaying(pollStart);
  gPollEndMs = millis();
  gPollElapsedMs = gPollEndMs - pollStart;
  if (ota::uploading()) return;  // the transport refused it: drop the result, change no state
  gRecent.onNowPlaying(r);
  if (!handle(r, true)) return;
  if (gRecent.due()) callRecent();
}

void applyRequests() {
  bool doLink = false, doUnlink = false, doReload = false;
  std::string clientId, refresh;
  {
    StateLock lock(*gS);
    if (gS->unlinkPending) {
      doUnlink = true;
      gS->unlinkPending = false;
    }
    if (gS->linkPending) {
      doLink = true;
      clientId = gS->pendingClientId;
      refresh = gS->pendingRefresh;
      gS->linkPending = false;
    }
    // Overwrite, then clear: the token must not linger in SharedState.
    wipeSecret(gS->pendingClientId);
    wipeSecret(gS->pendingRefresh);
    if (gS->coverReloadPending) {
      doReload = true;
      gS->coverReloadPending = false;
    }
  }

  if (doUnlink) {
    gSpotify->unlink();
    Serial.println("spotify: unlinked");
    publishLink();
  }
  if (doLink) {
    gSpotify->link(clientId, refresh);
    wipeSecret(clientId);
    wipeSecret(refresh);
    if (gSpotify->status() == LinkStatus::Linked) {
      Serial.println("spotify: link applied");
      clearError(ERR_LINK_SAVE);
      gRecent.reset();
      gErrors = 0;
      gRetryAfterS = 0;
      gPollNow = true;
    } else {
      Serial.println("spotify: link NOT saved to flash");
      setError(ERR_LINK_SAVE);
    }
    publishLink();
  }
  if (doReload) {
    gTransport.closeHeld();  // restoreSavedCover() needs its ~16 KB with no TLS session open
    bool ok = restoreSavedCover();
    Serial.printf("cover: redraw from flash %s\n", ok ? gShownId.c_str() : "- none saved");
  }
}

void waitMs(uint32_t ms) { ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ms)); }

void taskMain(void*) {
  {
    bool ok = restoreSavedCover();
    {
      StateLock lock(*gS);
      gS->bootCoverDone = true;
    }
    Serial.printf("cover: %s at boot | heap8 %u\n", ok ? ("restored " + gShownId).c_str() : "none saved",
                  (unsigned)heap8());
  }

  bool wasReady = false;
  uint32_t nextPollAt = 0;
  bool rateHold = false;  // nextPollAt honours a Retry-After: keep it even on waking

  bool otaPaused = false;
  for (;;) {
    try {
      // The held connection (HOLD_SPOTIFY_CONNECTION; no-ops otherwise) is closed 10 s after the last
      // poll, and at once while an update is received, the setup show runs or no poll is due.
      gTransport.closeHeldIfIdle(millis());
      if (showRunning()) gTransport.closeHeld();
      // An OTA upload needs the heap and CPU that TLS would take: start nothing until it ends (the
      // flag clears only if the upload fails; a successful one reboots).
      if (ota::uploading()) {
        gTransport.closeHeld();
        if (!otaPaused) {
          otaPaused = true;
          Serial.println("spotify: paused for OTA upload");
        }
        wasReady = false;
        waitMs(IDLE_CHECK_MS);
        continue;
      }
      if (otaPaused) {
        otaPaused = false;
        Serial.println("spotify: resumed after OTA error");
      }
      applyRequests();
      bool online, on;
      {
        StateLock lock(*gS);
        online = gS->online;
        on = gS->lastPower.on || setup_show_hw::forcesOn();
      }
      const bool linked = gSpotify->status() == LinkStatus::Linked;
      // Panel off -> NO_POLL (spec: no polling while the schedule has the panel off).
      const bool ready = online && linked &&
                         nextPollDelayMs({on, gLastState, 0, 0}) != NO_POLL;
      if (!ready) {
        gTransport.closeHeld();
        wasReady = false;
        waitMs(IDLE_CHECK_MS);
        continue;
      }
      const uint32_t now = millis();
      if (gPollNow) {  // a new link starts afresh
        gPollNow = false;
        rateHold = false;
        wasReady = false;
      }
      if (!wasReady) {  // panel woke, Wi-Fi came back, or a link was made: poll at once
        wasReady = true;
        if (!rateHold || (int32_t)(now - nextPollAt) >= 0) nextPollAt = now;
      }
      // The link just came back: poll at once. Taken on every pass so a stale wake is never kept;
      // a Retry-After hold is never cut.
      if (wifi_link::takeWakePoll() && wakeCutsWait(gErrors, rateHold)) nextPollAt = now;
      const int32_t remaining = (int32_t)(nextPollAt - now);
      if (remaining > 0) {
        waitMs((uint32_t)remaining < IDLE_CHECK_MS ? (uint32_t)remaining : IDLE_CHECK_MS);
        continue;
      }

      cycle();
      publishLink();
      // A show or an upload that began during this poll: do not keep the session through the wait below.
      if (showRunning() || ota::uploading()) gTransport.closeHeld();
      // Steady polls are 1 s / 2 s apart start to start: count from when the currently-playing
      // request ended, so a cover download after it does not push the next poll out (floor only).
      const uint32_t delayMs = nextPollDelayAfterMs({true, gLastState, gErrors, gRetryAfterS}, gPollElapsedMs);
      rateHold = gRetryAfterS > 0;
      const uint32_t after = millis();
      const uint32_t base = (gPollEndMs != 0 && gErrors == 0 && gRetryAfterS == 0) ? gPollEndMs : after;
      nextPollAt = base + delayMs;
      if ((int32_t)(nextPollAt - after) < (int32_t)MIN_GAP_MS) nextPollAt = after + MIN_GAP_MS;
      Serial.printf("spotify: %s, errors %u, next poll in %u ms | stack free %u B | heap8 %u\n", playName(gLastState),
                    gErrors, (unsigned)(nextPollAt - after), (unsigned)uxTaskGetStackHighWaterMark(nullptr), (unsigned)heap8());
    } catch (const std::exception& e) {
      // Allocation failure somewhere in the cycle: keep the cover, back off, carry on.
      Serial.printf("spotify: exception (%s); backing off | heap8 %u\n", e.what(), (unsigned)heap8());
      setError(ERR_NO_MEMORY);
      if (gErrors < 255) gErrors++;
      nextPollAt = millis() + nextPollDelayMs({true, gLastState, gErrors, 0});
      rateHold = false;
      waitMs(IDLE_CHECK_MS);
    }
  }
}

}  // namespace

void start(SharedState& state) {
  gS = &state;
  static SpotifyService service(gTransport, gStore);
  gSpotify = &service;
  gPublishedLink = service.status();
  {
    StateLock lock(state);
    state.link = gPublishedLink;
  }
  Serial.printf("spotify: %s at boot\n", linkName(gPublishedLink));
  TaskHandle_t handle = nullptr;
  if (xTaskCreatePinnedToCore(taskMain, "spotify", STACK_BYTES, nullptr, PRIORITY, &handle, CORE) != pdPASS) {
    Serial.println("spotify: task create FAILED");
    return;
  }
  state.worker = handle;
}

#if HOLD_SPOTIFY_CONNECTION
void setShowRunning(bool running) { gShowRunning.store(running); }
#endif

}  // namespace spotify_task
