// TEMPORARY smoke test for Tasks 7-8 (panel check, Wi-Fi, OTA, clock, NVS, Spotify, HTTPS, cover pipeline).
// Task 12 deletes this file. Never prints secrets.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <string.h>

#include "config.h"
#include "core/image.h"
#include "core/spotify_service.h"
#include "hw/cover_store.h"
#include "hw/jpeg.h"
#include "hw/https_transport.h"
#include "hw/nvs_store.h"
#include "hw/ota.h"
#include "hw/panel.h"
#include "hw/provisioning.h"
#include "hw/wallclock.h"
#include "secrets.h"

static NvsStore store("album");
static HttpsTransport transport;
static SpotifyService spotify(transport, store);

static bool smokeDone = false;

// 8-bit heap (what malloc can use); ESP.getFreeHeap() also counts ~36 KB of IRAM-only memory.
static uint32_t heap8Free() { return (uint32_t)heap_caps_get_free_size(MALLOC_CAP_8BIT); }
static uint32_t heap8Largest() { return (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT); }

// One service tick: provisioning, OTA, rollback decision. With -DOTA_TEST_NO_WIFI (rollback test build
// only) Wi-Fi is never started, so the image never comes online and must roll back after 120 s.
static void service() {
#ifndef OTA_TEST_NO_WIFI
  prov::loop(millis());
#endif
  ota::loop();
  ota::markGoodIfReady(prov::online());
}

static void waitMs(uint32_t ms) {
  uint32_t start = millis();
  while (millis() - start < ms) {
    service();
    delay(10);
  }
}

static void panelCheck() {
  if (!panel::begin()) return;
  panel::setBrightnessPct(30);
  panel::showPattern(panel::Pattern::Placeholder);
  delay(5000);

  // Heap, not static: smoke buffers must not hold DRAM for the rest of the run.
  std::vector<uint16_t> bars(PANEL_W * PANEL_H);
  for (int y = 0; y < PANEL_H; y++)
    for (int x = 0; x < PANEL_W; x++) {
      uint16_t c = x < 21 ? 0xF800 : (x < 42 ? 0x07E0 : 0x001F);
      bars[y * PANEL_W + x] = c;
    }
  panel::draw565(bars.data());
  Serial.printf("bars shown: heap8 free %u largest %u\n", (unsigned)heap8Free(), (unsigned)heap8Largest());
  delay(5000);  // let the owner look at the bars

  panel::blank();
  panel::setBrightnessPct(0);
}

static const char* playName(PlayState s) {
  switch (s) {
    case PlayState::Playing: return "Playing";
    case PlayState::Paused: return "Paused";
    default: return "Nothing";
  }
}

static const char* linkName(LinkStatus s) {
  switch (s) {
    case LinkStatus::Linked: return "Linked";
    case LinkStatus::NeedsRelink: return "NeedsRelink";
    default: return "NotLinked";
  }
}

// Task 8: decode -> resample -> panel, then save/load round-trip through LittleFS.
static void coverCheck(const std::vector<uint8_t>& img, uint16_t srcWidth, const std::string& coverId) {
  uint8_t scale = jpegScaleFor(srcWidth);
  std::vector<uint16_t> dec;
  uint16_t dw = 0, dh = 0;
  uint32_t t0 = millis();
  bool ok = jpeg::decode(img, scale, dec, dw, dh);
  Serial.printf("cover: decode scale %u -> %s %ux%u in %u ms, heap8 free %u largest %u\n", scale,
                ok ? "ok" : "FAILED", dw, dh, (unsigned)(millis() - t0), (unsigned)heap8Free(),
                (unsigned)heap8Largest());
  if (!ok) return;

  std::vector<uint16_t> px(COVER_PIXELS);
  resampleTo64(dec.data(), dw, dh, px.data());
  std::vector<uint16_t>().swap(dec);
  panel::setBrightnessPct(30);
  panel::draw565(px.data());
  Serial.println("cover: shown at 30% for 10 s");
  waitMs(10000);

  std::vector<uint8_t> blob, back;
  std::string backId;
  std::vector<uint16_t> pxBack(COVER_PIXELS);
  bool packed = packCover(coverId, px.data(), blob);
  bool saved = packed && cover_store::save(blob);
  bool loaded = saved && cover_store::load(back) && unpackCover(back, backId, pxBack.data());
  bool same = loaded && backId == coverId && memcmp(px.data(), pxBack.data(), COVER_PIXELS * sizeof(uint16_t)) == 0;
  Serial.printf("cover: pack %d save %d load %d round-trip identical %d (id %s)\n", packed, saved, loaded, same,
                backId.c_str());

  panel::blank();
  panel::setBrightnessPct(0);
}

static void smokePolls() {
  uint32_t minHeap = UINT32_MAX, maxHeap = 0, firstHeap = 0, lastHeap = 0;
  bool downloaded = false;
  for (int i = 1; i <= 20; i++) {
    if (!prov::online()) {
      Serial.printf("poll %d: offline, skipped\n", i);
      waitMs(15000);
      continue;
    }
    uint32_t before = heap8Free();
    PollResult r = spotify.pollNowPlaying(millis());
    uint32_t after = heap8Free();
    Serial.printf("poll %d: %s | \"%s\" | width %u | link %s | rateLimited %d (retry %us) netErr %d | heap8 %u -> %u\n", i,
                  playName(r.np.state), r.np.title.c_str(), (unsigned)r.np.imageWidth, linkName(r.link),
                  r.rateLimited, (unsigned)r.retryAfterS, r.networkError, (unsigned)before, (unsigned)after);
    if (i % 5 == 1) {  // recently-played too (the integration loop uses it when nothing is playing)
      PollResult rp = spotify.pollRecentlyPlayed(millis());
      Serial.printf("recent %d: %s | \"%s\" | width %u | link %s | rateLimited %d netErr %d | heap8 %u\n", i,
                    playName(rp.np.state), rp.np.title.c_str(), (unsigned)rp.np.imageWidth, linkName(rp.link),
                    rp.rateLimited, rp.networkError, (unsigned)heap8Free());
    }
    if (i == 1) firstHeap = after;
    lastHeap = after;
    if (after < minHeap) minHeap = after;
    if (after > maxHeap) maxHeap = after;

    if (!downloaded && r.np.hasCover) {
      downloaded = true;
      std::vector<uint8_t> img;
      uint32_t hb = heap8Free();
      bool ok = transport.download(r.np.imageUrl, img, 32768);
      Serial.printf("download: %s, %u bytes, heap8 %u -> %u\n", ok ? "ok" : "FAILED", (unsigned)img.size(), (unsigned)hb,
                    (unsigned)heap8Free());
      // Only one image URL is exposed by PollResult, so the 300 px path is not exercised here.
      if (ok) coverCheck(img, r.np.imageWidth, r.np.coverId);
    }
    waitMs(15000);
  }
  Serial.printf("heap after polls: min %u, max %u, first-vs-last %d\n", (unsigned)minHeap, (unsigned)maxHeap,
                (int)lastHeap - (int)firstHeap);
}

void setup() {
  Serial.begin(115200);
  Serial.printf("boot: heap8 free %u largest %u (before panel)\n", (unsigned)heap8Free(), (unsigned)heap8Largest());

  panelCheck();
#ifndef OTA_TEST_NO_WIFI
  prov::begin();
  Serial.printf("device name %s\n", prov::deviceName().c_str());
#endif
  ota::begin();  // prints version, partition label and OTA state; runs in the no-Wi-Fi build too
}

// Network-dependent smoke steps; run once, the first time the station is online.
static void onlineSmoke() {
  Serial.printf("wifi connected, ip %s\n", WiFi.localIP().toString().c_str());

  wallclock::begin("AEST-10AEDT,M10.1.0,M4.1.0/3");
  uint32_t c0 = millis();
  while (!wallclock::now().synced && millis() - c0 < 30000) waitMs(250);
  ClockState cs = wallclock::now();
  if (cs.synced)
    Serial.printf("clock synced in %u ms: weekday %u, %02u:%02u local\n", (unsigned)(millis() - c0), cs.weekday,
                  cs.minuteOfDay / 60, cs.minuteOfDay % 60);
  else
    Serial.println("clock NOT synced after 30 s");

  // Only seed NVS once: a stale secrets.h token must not overwrite a rotated one.
  if (spotify.status() == LinkStatus::NotLinked) {
    spotify.link(DEV_SPOTIFY_CLIENT, DEV_SPOTIFY_REFRESH);
    Serial.println("spotify linked from secrets.h");
  }
  Serial.printf("spotify link status: %s\n", linkName(spotify.status()));

  smokePolls();
  Serial.println("smoke test done; idling (OTA still active)");
}

void loop() {
  service();
  if (prov::online() && !smokeDone) {
    smokeDone = true;
    onlineSmoke();
  }
  delay(10);
}
