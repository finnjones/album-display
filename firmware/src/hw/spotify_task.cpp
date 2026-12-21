#include "hw/spotify_task.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>

#include <atomic>
#include <exception>
#include <string>
#include <vector>

#include "config.h"
#include "core/cover_recency.h"
#include "core/cover_url.h"
#include "core/display_policy.h"
#include "core/image.h"
#include "core/phone_link.h"
#include "core/poll_policy.h"
#include "core/poll_schedule.h"
#include "core/spotify_limit.h"
#include "core/spotify_service.h"
#include "hw/cover_store.h"
#include "hw/dev_log.h"
#include "hw/https_transport.h"
#include "hw/jpeg.h"
#include "hw/nvs_store.h"
#include "hw/off_clock_hw.h"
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
constexpr const char* KEY_LIMIT = "sp_limit";  // SpotifyLimit::storedForm(): a Spotify hold survives restarts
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
int64_t gLastRequestMs = -1;  // when the last request to api.spotify.com went out (nowMs64); -1: none yet
LinkStatus gPublishedLink = LinkStatus::NotLinked;
bool gPollNow = false;  // a new link: poll at once even if a poll is already scheduled
PollSchedule gSchedule;  // when to check next while all is well
SpotifyLimit gLimit;     // Spotify's holds, the ramp after them, and the hourly / daily caps
uint32_t gApiCounted = 0;  // SpotifyService::apiRequests() already passed to gLimit
bool gChecked = false;     // the last cycle got a currently-playing answer
int64_t gCheckStartMs = -1;  // when the last cycle's currently-playing request went out
PhoneRecheck gPhoneRecheck;  // one re-check when the phone's check finds another album than the phone's
std::string gAnswerAlbum;    // album of the last currently-playing answer; only read when gChecked
bool gAnswerShown = false;   // that answer's cover is on the panel, or it has none

#if HOLD_SPOTIFY_CONNECTION
std::atomic<bool> gShowRunning{false};  // set by the main loop; read on every pass (each at most 1 s apart)
bool showRunning() { return gShowRunning.load(); }
#else
bool showRunning() { return false; }
#endif

uint32_t heap8() { return (uint32_t)heap_caps_get_free_size(MALLOC_CAP_8BIT); }

// Monotonic ms that do not wrap (millis() wraps after 49.7 days; holds and slow spells can last a day).
int64_t nowMs64() { return esp_timer_get_time() / 1000; }
int64_t epochS() { return wallclock::epochMs() / 1000; }  // 0 while the clock is not set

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

void saveLimit() {
  if (!gStore.putString(KEY_LIMIT, gLimit.storedForm())) Serial.println("spotify: saving the Spotify hold FAILED");
}

void publishLimit(int64_t now) {
  const LimitReadout r = gLimit.readout(now);
  StateLock lock(*gS);
  gS->limit = r;
}

// Passes the Web API requests made since the last call to the hourly / daily counts.
void countApi() {
  const uint32_t n = gSpotify->apiRequests();
  gLimit.count(nowMs64(), n - gApiCounted);
  gApiCounted = n;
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

// Draws px and publishes it as the current cover, as one step against the main loop's drawing. While the
// clock when off shows because the display is off, the cover is only published: the panel is repainted from
// flash when the clock leaves. A cover during a preview ends the preview and is drawn at the cover brightness.
void showCover(const uint16_t* px, const std::string& id, const std::string& title) {
  if (setup_show_hw::presentCover(px, id, title)) return;  // the setup show slid it in and published it
  panel::Lock pl;
  const CoverGate gate = off_clock_hw::beforeCover();
  if (gate != CoverGate::Hidden) panel::draw565(px);
  if (gate == CoverGate::EndsPreview) off_clock_hw::coverDrawn();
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

// Decode, resample, show, save: the part shared by Spotify's covers and the phone's pictures. jpeg is released once
// the decode is over, whatever its outcome. width: the image's width (picks the decode scale). historyAtMs: when a
// recently-played answer was played, else 0. False when it does not decode: the old cover stays and nothing is
// reported here (the caller decides whether the owner sees an error).
bool showJpeg(std::vector<uint8_t>& jpeg, uint16_t width, const std::string& id, const std::string& title,
              int64_t historyAtMs) {
  const uint32_t t0 = millis();
  const uint8_t scale = jpegScaleFor(width);
  std::vector<uint16_t> px;
  uint16_t w = 0, h = 0;
  {
    std::vector<uint16_t> dec;
    const bool decoded = jpeg::decode(jpeg, scale, dec, w, h);
    DEV_LOGF("cover: %s decode %s in %u ms\n", id.c_str(), decoded ? "done" : "FAILED", (unsigned)(millis() - t0));
    std::vector<uint8_t>().swap(jpeg);
    if (!decoded) return false;
    if (w == PANEL_W && h == PANEL_H) {
      px.swap(dec);
    } else {
      px.resize(COVER_PIXELS);
      resampleTo64(dec.data(), w, h, px.data());
    }
  }

  showCover(px.data(), id, title);
  DEV_LOGF("cover: draw done at %u ms\n", (unsigned)(millis() - t0));
  gShownId = id;
  gShownTitle = title;
  gRecency.shown(id, historyAtMs);

  std::vector<uint8_t> blob;
  const bool packed = packCover(id, px.data(), blob);
  std::vector<uint16_t>().swap(px);
  const bool saved = packed && cover_store::save(blob);
  if (saved) clearError(ERR_SAVE);
  else setError(ERR_SAVE);
  Serial.printf("cover: %s \"%s\" shown (%ux%u at scale %u, %u ms), %s | heap8 %u\n", id.c_str(), title.c_str(), w,
                h, scale, (unsigned)(millis() - t0), saved ? "saved" : "SAVE FAILED", (unsigned)heap8());
  return true;
}

// Download, decode, resample, show, save. Any failure keeps the old cover. fromHistory: np is a recently-played
// answer, and its time is when it was played.
void fetchCover(const NowPlaying& np, bool fromHistory) {
  const uint32_t t0 = millis();
  std::vector<uint8_t> img;
  // Plain HTTP from i.scdn.co first (no TLS handshake); if that does not give a 200 with an
  // image the decoder accepts, the original HTTPS URL once. Never two connections at once.
  const std::string plainUrl = plainCoverUrl(np.imageUrl);
  bool downloaded = false, shown = false;
  size_t bytes = 0;
  for (int attempt = plainUrl.empty() ? 1 : 0; attempt < 2 && !shown; ++attempt) {
    if (attempt == 1 && !plainUrl.empty()) Serial.println("cover: plain fetch failed, trying https");
    std::vector<uint8_t>().swap(img);
    DEV_LOGF("cover: %s download start\n", np.coverId.c_str());
    downloaded = gTransport.download(attempt == 0 ? plainUrl : np.imageUrl, img, MAX_JPEG_BYTES);
    DEV_LOGF("cover: %s download %s, %u B, %u ms\n", np.coverId.c_str(), downloaded ? "done" : "FAILED",
             (unsigned)img.size(), (unsigned)(millis() - t0));
    if (!downloaded) {  // the connection is closed on return
      if (ota::uploading()) return;  // refused or cut short by an OTA upload: not a failure
      continue;
    }
    bytes = img.size();
    shown = showJpeg(img, np.imageWidth, np.coverId, np.title, fromHistory ? np.spotifyAtMs : 0);
  }
  if (!downloaded) {
    Serial.printf("cover: %s download failed; keeping the old cover\n", np.coverId.c_str());
    gFailedFetchId = np.coverId;
    gFailedFetchAtMs = millis();
    gHeldLoggedId.clear();
    setError(ERR_DOWNLOAD);
    return;
  }
  if (!shown) {
    Serial.printf("cover: %s decode failed (%u B, scale %u; progressive?); keeping the old cover\n",
                  np.coverId.c_str(), (unsigned)bytes, jpegScaleFor(np.imageWidth));
    gUndecodableId = np.coverId;
    setError(ERR_DECODE);
    return;
  }
  gUndecodableId.clear();
  gFailedFetchId.clear();
  clearError(ERR_DOWNLOAD);
  clearError(ERR_DECODE);
  clearError(ERR_NO_MEMORY);
}

// A picture from the phone, taken by the web task while the display could not ask Spotify. Shown through the same
// path as Spotify's covers; its id ("phone:...") differs from any Spotify id, so the next Spotify answer replaces it.
// Failures keep the old cover, are logged, and the phone is asked again at its next message: the owner sees no error for the phone's picture, and the Spotify
// cover bookkeeping (undecodable / failed download ids, their errors) is left alone.
void applyPhonePicture() {
  std::vector<uint8_t> jpeg;
  std::string id, album;
  {
    StateLock lock(*gS);
    if (gS->phoneJpeg.empty()) return;
    jpeg.swap(gS->phoneJpeg);
    id.swap(gS->phoneJpegId);
    album.swap(gS->phoneJpegAlbum);
  }
  const size_t bytes = jpeg.size();
  try {
    if (id == gShownId) {
      Serial.printf("phone: picture %s is already on the panel\n", id.c_str());
    } else {
      gTransport.closeHeld();  // the decode needs the heap a held TLS session would take
      uint16_t w = 0, h = 0;
      if (!jpegBaselineSize(jpeg.data(), jpeg.size(), w, h) || !showJpeg(jpeg, w, id, album, 0)) {
        Serial.printf("phone: picture %s (%u B) did not decode; keeping the old cover\n", id.c_str(),
                      (unsigned)bytes);
        StateLock lock(*gS);
        gS->phone.pictureFailed(id);
        return;
      }
    }
    gRecency.seenPlaying(wallclock::epochMs(), 0);
    storeRecency();
  } catch (const std::exception& e) {
    Serial.printf("phone: picture %s (%u B) failed (%s); keeping the old cover | heap8 %u\n", id.c_str(),
                  (unsigned)bytes, e.what(), (unsigned)heap8());
    StateLock lock(*gS);
    if (id != gShownId) gS->phone.pictureFailed(id);
  }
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

// Handles one poll result. Returns false when the cycle should stop here (failure, a Spotify hold or no link).
bool handle(const PollResult& r, bool nowPlaying) {
  publishLink();
  if (r.link != LinkStatus::Linked) return false;
  if (r.rateLimited) {
    const uint32_t holdS = gLimit.on429(nowMs64(), epochS(), r.quotaExceeded, r.retryAfterS);
    saveLimit();
    Serial.printf("spotify: 429 on %s, reason %s, Retry-After %u s -> no requests to Spotify for %u s | %u last hour, "
                  "%u last day\n",
                  nowPlaying ? "currently-playing" : "recently-played", r.quotaExceeded ? "QUOTA_EXCEEDED" : "none",
                  (unsigned)r.retryAfterS, (unsigned)holdS, (unsigned)gLimit.lastHour(nowMs64()),
                  (unsigned)gLimit.lastDay(nowMs64()));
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
  bool late = false;
  if (nowPlaying && r.np.hasCover) {
    StateLock lock(*gS);
    late = gS->phone.lateAnswer(nowMs64(), r.np.title);
  }
  if (late) Serial.printf("cover: %s is from before the phone's last skip; not shown\n", r.np.coverId.c_str());
  else applyCover(r.np, !nowPlaying);
  if (nowPlaying && r.np.hasCover && r.np.coverId == gShownId) {
    gRecency.seenPlaying(wallclock::epochMs(), r.np.spotifyAtMs);
  }
  storeRecency();
  return true;
}

void callRecent() {
  if (ota::uploading()) return;
  gLastRequestMs = nowMs64();
  PollResult rr = gSpotify->pollRecentlyPlayed(millis());
  countApi();
  if (ota::uploading()) return;  // the transport refused it: drop the result, change no state
  gRecent.onRecent(rr);
  Serial.printf("spotify: recently-played -> %s%s%s\n", rr.np.hasCover ? rr.np.coverId.c_str() : "no cover",
                rr.networkError ? " (network error)" : "", rr.rateLimited ? " (rate limited)" : "");
  handle(rr, false);
}

// One poll cycle: recently-played if due (boot / new link), currently-playing, then
// recently-played again if currently-playing just went to Nothing.
void cycle() {
  gChecked = false;
  if (ota::uploading()) return;
  if (gRecent.due()) {
    callRecent();
    if (ota::uploading()) return;
    if (gRecent.due()) return;  // still due: it failed (or Spotify asked for a wait); back off first
  }
  const int64_t start = nowMs64();
  gLastRequestMs = start;
  gCheckStartMs = start;
  PollResult r = gSpotify->pollNowPlaying(millis());
  const int64_t end = nowMs64();
  countApi();
  if (ota::uploading()) return;  // the transport refused it: drop the result, change no state
  gRecent.onNowPlaying(r);
  if (!handle(r, true)) return;
  gSchedule.onReply(start, end, r.np);
  gAnswerAlbum = r.np.title;
  gAnswerShown = !r.np.hasCover || r.np.coverId == gShownId;
  gChecked = true;
  if (gRecent.due()) callRecent();
}

void applyRequests() {
  bool doLink = false, doUnlink = false, doReload = false;
  std::string clientId, refresh;
#ifdef DEV_LOG_KEY
  uint32_t devHoldS = 0;
#endif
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
#ifdef DEV_LOG_KEY
    devHoldS = gS->devHoldS;
    gS->devHoldS = 0;
#endif
  }

#ifdef DEV_LOG_KEY
  if (devHoldS > 0) {  // development builds: act as if Spotify had answered 429 with this Retry-After
    gLimit.devHold(nowMs64(), epochS(), devHoldS);
    saveLimit();
    Serial.printf("spotify: dev hold %u s\n", (unsigned)devHoldS);
  }
#endif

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
      gPollNow = true;  // at once, unless Spotify asked for a wait: that belongs to the developer account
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

// When a Spotify check could go out at the earliest, for the answer to the phone's messages and for a check the
// phone asks for (which never shortens an error backoff or the limit keeper's floor). ready: the task may poll
// (online, linked, panel on, no hold, no OTA upload). heldMs: while not ready only, the hold left (0: not held, or
// not ready for another reason: never). backoff: nextPollAt is an error backoff. During a hold the floor is read at
// the hold's end (the ramp's one a minute), counted from the last request.
int64_t spotifyFreeAt(int64_t now, bool ready, uint32_t heldMs, bool backoff, int64_t nextPollAt) {
  if (!ready) {
    if (heldMs == 0) return INT64_MAX;
    const int64_t end = now + (int64_t)heldMs;
    return notBeforeFloor(end, gLastRequestMs, gLimit.floorMs(end));
  }
  if (backoff) return nextPollAt;
  return notBeforeFloor(now, gLastRequestMs, gLimit.floorMs(now));
}

void publishFreeAt(int64_t at) {
  StateLock lock(*gS);
  gS->spotifyFreeAtMs = at;
}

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

  {
    std::string saved;
    if (!gStore.getString(KEY_LIMIT, saved)) saved.clear();
    gLimit.restore(saved, nowMs64());
    const uint32_t heldMs = gLimit.holdRemainingMs(nowMs64());
    if (heldMs > 0) {
      Serial.printf("spotify: a saved Spotify hold has up to %u s left; no requests until then\n",
                    (unsigned)((heldMs + 999) / 1000));
    }
  }

  bool wasReady = false;
  int64_t nextPollAt = 0;
  bool inBackoff = false;     // nextPollAt came from errorBackoffMs
  bool phoneWasLive = false;  // the phone link was live on the last pass
  bool recheckDue = false;    // the next check is the re-check after the phone's check (for the log)

  bool otaPaused = false;
  for (;;) {
    try {
      {
        const int64_t t = nowMs64();
        if (gLimit.update(t, epochS())) saveLimit();
        publishLimit(t);
      }
      // The held connection (HOLD_SPOTIFY_CONNECTION; no-ops otherwise) is closed 10 s after the last
      // poll, and at once while an update is received, the setup show runs or no poll is due.
      gTransport.closeHeldIfIdle(millis());
      if (showRunning()) gTransport.closeHeld();
      // An OTA upload needs the heap and CPU that TLS would take: start nothing until it ends (the
      // flag clears only if the upload fails; a successful one reboots).
      if (ota::uploading()) {
        gTransport.closeHeld();
        {
          // The upload needs the heap: drop a waiting phone picture (freed below, outside the lock) and any check
          // the phone asked for (the end of the upload, if it fails, checks at once anyway).
          std::vector<uint8_t> drop;
          {
            StateLock lock(*gS);
            gS->spotifyFreeAtMs = INT64_MAX;
            gS->phoneCheckPending = false;
            drop.swap(gS->phoneJpeg);
          }
        }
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
      applyPhonePicture();  // also while Spotify cannot be asked: that is when the phone sends pictures
      bool online, on, phoneLive, phoneCheck;
      int64_t skipCheckAt;
      {
        StateLock lock(*gS);
        online = gS->online;
        on = gS->lastPower.on || setup_show_hw::forcesOn();
        phoneLive = gS->phone.live(nowMs64());
        // Taken on every pass. While the task cannot poll it is simply dropped: becoming ready checks at once.
        phoneCheck = gS->phoneCheckPending;
        skipCheckAt = gS->phone.skipCheckAtMs();
        gS->phoneCheckPending = false;
      }
      const bool linked = gSpotify->status() == LinkStatus::Linked;
      // While Spotify has asked for a wait nothing at all goes to it: no check, no recently-played, no token
      // refresh. Not even a new link cuts the wait (the limit belongs to the developer account).
      const uint32_t heldMs = gLimit.holdRemainingMs(nowMs64());
      if (heldMs > 0 && linked) {
        StateLock lock(*gS);
        if (gS->lastError != ERR_RATE_LIMITED) gS->lastError = ERR_RATE_LIMITED;
      }
      // Panel off: no polling (spec: no polling while the schedule has the panel off).
      const bool ready = online && linked && on && heldMs == 0;
      if (!ready) {
        publishFreeAt(spotifyFreeAt(nowMs64(), false, online && linked && on ? heldMs : 0, false, 0));
        gPhoneRecheck = PhoneRecheck();  // like a pending phone check: becoming ready checks at once anyway
        phoneWasLive = phoneLive;
        gTransport.closeHeld();
        wasReady = false;
        waitMs(IDLE_CHECK_MS);
        continue;
      }
      const int64_t now = nowMs64();
      if (gPollNow) {  // a new link starts afresh
        gPollNow = false;
        wasReady = false;
      }
      // "At once" below still keeps one check a minute while Spotify's limits ask for it (slow, capped, or the
      // first 10 min after a hold), counted from the last request, so flapping Wi-Fi cannot add checks.
      if (!wasReady) {  // panel woke, Wi-Fi came back, a wait ended or a link was made: poll at once
        wasReady = true;
        gSchedule.restart(now);
        nextPollAt = notBeforeFloor(now, gLastRequestMs, gLimit.floorMs(now));
        inBackoff = false;
      }
      // The link just came back: poll at once if the wait is an error backoff. Taken on every pass so a stale
      // wake is never kept.
      if (wifi_link::takeWakePoll() && wakeCutsWait(gErrors)) {
        nextPollAt = notBeforeFloor(now, gLastRequestMs, gLimit.floorMs(now));
        inBackoff = false;
      }
      // The phone: a new album checks as soon as the limits allow, and the end of the link (stopped, gone or
      // 10 quiet minutes) brings release 10's schedule back at once. Neither shortens a backoff or the floor.
      const int64_t freeAt = spotifyFreeAt(now, true, 0, inBackoff, nextPollAt);
      if (phoneWasLive && !phoneLive) {
        Serial.println("spotify: phone link no longer live; back to the usual checks");
        if (freeAt < nextPollAt) nextPollAt = freeAt;
      }
      phoneWasLive = phoneLive;
      if (phoneCheck) {
        if (freeAt < nextPollAt) nextPollAt = freeAt;
        gPhoneRecheck.asked();
        Serial.printf("spotify: the phone has a new album; next check in %u ms\n",
                      (unsigned)(nextPollAt > now ? nextPollAt - now : 0));
      }
      // The phone's covers while skipping: one check once it is over, for Spotify's original.
      if (skipCheckAt >= 0 && !inBackoff) {
        skipCheckAt = notBeforeFloor(skipCheckAt, gLastRequestMs, gLimit.floorMs(now));
        if (skipCheckAt < nextPollAt) nextPollAt = skipCheckAt;
      }
      publishFreeAt(freeAt);
      const int64_t remaining = nextPollAt - now;
      if (remaining > 0) {
        waitMs(remaining < (int64_t)IDLE_CHECK_MS ? (uint32_t)remaining : IDLE_CHECK_MS);
        continue;
      }

      // While the cycle runs, the phone is answered as if its request had already gone out (the floor counts from
      // it); the next pass publishes the real value.
      publishFreeAt(notBeforeFloor(now, now, gLimit.floorMs(now)));
      uint32_t ask;
      {
        StateLock lock(*gS);
        ask = gS->phone.ask();
        if (gS->phone.checkStarted(now)) gPhoneRecheck.asked();  // Spotify may still be behind
      }
      cycle();
      publishLink();
      // A show or an upload that began during this poll: do not keep the session through the wait below.
      if (showRunning() || ota::uploading()) gTransport.closeHeld();
      const int64_t after = nowMs64();
      uint32_t backupMs;
      bool current;  // Spotify's answer was for the phone's latest album
      bool fromPhone;  // that album's cover comes from the phone: no re-check for it
      {
        StateLock lock(*gS);
        backupMs = gS->phone.backupMs(after);
        current = gChecked && gS->phone.albumIs(gAnswerAlbum);
        fromPhone = gS->phone.fromPhone(after);
        if (current && gAnswerShown) gS->phone.albumShown(gAnswerAlbum);
        if (current && !gAnswerShown) gS->phone.spotifyCoverFailed(gAnswerAlbum);
      }
      const char* why;
      inBackoff = false;
      if (gChecked && backupMs > 0) {
        // The phone link is live: it reports album changes, so release 10's checks are only a backup (no song-end
        // checks, re-checks or follow-ups). Counted from the last request, a check the phone asked for included.
        nextPollAt = gLastRequestMs + backupMs;
        why = "phone backup";
      } else if (gChecked) {
        // Currently-playing answered this cycle; a recently-played after it may have failed (gErrors > 0). Keep
        // the schedule (a song-end check stays); the next cycle tries recently-played first.
        // Start to start, from when the currently-playing request went out: a cover download after it does not
        // push the next check out.
        nextPollAt = gSchedule.plan(gLimit.floorMs(after), gLimit.extrasAllowed(after));
        switch (gSchedule.plannedKind()) {
          case PollSchedule::Kind::SongEnd: why = "song end"; break;
          case PollSchedule::Kind::Recheck: why = "re-check"; break;
          case PollSchedule::Kind::FollowUp: why = "follow-up"; break;
          default: why = "rhythm"; break;
        }
      } else if (gErrors > 0) {
        nextPollAt = after + errorBackoffMs(gErrors);
        inBackoff = true;
        why = "backoff";
      } else {
        nextPollAt = after + PollSchedule::PLAYING_MS;  // no answer and no error: an update began, or a hold
        why = "none";
      }
      // The phone's check found another album (Spotify had not caught up): one re-check 3 s after it went out.
      const bool phoneAsked = gPhoneRecheck.pending();
      const int64_t recheckAt = gPhoneRecheck.afterCheck(gCheckStartMs, gChecked, current || fromPhone,
                                                         gLimit.holdRemainingMs(after), gLastRequestMs,
                                                         gLimit.floorMs(after));
      if (recheckAt >= 0 && recheckAt < nextPollAt) {
        nextPollAt = recheckAt;
        why = "phone re-check";
      }
      if (recheckDue && gChecked) {
        Serial.printf("spotify: the phone's re-check found %s %s\n",
                      current ? "the new cover" : "another album again", gShownId.c_str());
        // At most one more check for this album: the names may simply differ. The backup checks go on.
        if (!phoneAsked) {
          StateLock lock(*gS);
          gS->phone.checkAnswered(ask);
        }
      }
      recheckDue = false;
      if (phoneAsked && gChecked) {
        if (current) {
          Serial.printf("spotify: the phone's check found the new cover %s\n", gShownId.c_str());
        } else {
          Serial.printf("spotify: the phone's check found another album, cover %s; %s\n", gShownId.c_str(),
                        recheckAt >= 0 ? "one re-check" : "no re-check (a hold, or the phone sends the cover)");
        }
      }
      if (recheckAt >= 0 && nextPollAt == recheckAt) recheckDue = true;
      nextPollAt = notBeforeFloor(nextPollAt, gLastRequestMs, gLimit.floorMs(after));
      if (nextPollAt < after + (int64_t)MIN_GAP_MS) nextPollAt = after + MIN_GAP_MS;
      Serial.printf("spotify: %s, errors %u, next check in %u ms (%s) | %s, %u last hour, %u last day | stack free "
                    "%u B | heap8 %u\n",
                    playName(gLastState), gErrors, (unsigned)(nextPollAt - after), why,
                    limitModeName(gLimit.mode(after)), (unsigned)gLimit.lastHour(after),
                    (unsigned)gLimit.lastDay(after), (unsigned)uxTaskGetStackHighWaterMark(nullptr), (unsigned)heap8());
    } catch (const std::exception& e) {
      // Allocation failure somewhere in the cycle: keep the cover, back off, carry on.
      Serial.printf("spotify: exception (%s); backing off | heap8 %u\n", e.what(), (unsigned)heap8());
      setError(ERR_NO_MEMORY);
      if (gErrors < 255) gErrors++;
      const int64_t t = nowMs64();
      nextPollAt = notBeforeFloor(t + errorBackoffMs(gErrors), gLastRequestMs, gLimit.floorMs(t));
      inBackoff = true;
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
