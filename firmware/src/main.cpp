// Album display firmware: schedule, Spotify cover, panel and local API.
//
// Tasks and cores:
//  - Arduino loop task, core 1: provisioning, web API, OTA, and every 200 ms the power decision
//    and panel brightness/patterns (tick()).
//  - "spotify" task, core 0 (hw/spotify_task): all HTTPS, JPEG decode and cover drawing/saving.
// Locks: SharedState::mutex (brief, never across I/O); panel::Lock (panel calls; taken before
// SharedState::mutex when both are needed); the cover_store file mutex (LittleFS).
//
// Fail dark: panel::begin() leaves brightness 0, and brightness only rises when the power
// decision says on (or during first-time setup, for the dim setup pattern).
#include <Arduino.h>
#include <esp_heap_caps.h>

#include <string>

#include "core/display_policy.h"
#include "core/settings.h"
#include "hw/nvs_store.h"
#include "hw/off_clock_hw.h"
#include "hw/ota.h"
#include "hw/panel.h"
#include "hw/provisioning.h"
#include "hw/setup_qr_hw.h"
#include "hw/setup_show_hw.h"
#include "hw/shared_state.h"
#include "hw/spotify_task.h"
#include "hw/sys_stats.h"
#include "hw/update_receiver.h"
#include "hw/wallclock.h"
#include "hw/web_api.h"
#include "hw/wifi_link.h"

#ifdef SHOW_BENCH
#include "core/clock_render.h"
#include "core/show_render.h"
#endif

namespace {

constexpr uint32_t TICK_MS = 200;
constexpr uint32_t LOOP_IDLE_MS = 5;  // web server latency stays well under 0.5 s

SharedState gState;
NvsStore gStore("album");  // web_api saves "settings" in the same namespace
bool gSetupMode = false;   // the setup code's rule as the last tick() decided it, for off_clock_hw::loop

uint32_t uptimeS() { return millis() / 1000; }  // same source as web_api's power.manualOn()

uint32_t heap8Free() { return (uint32_t)heap_caps_get_free_size(MALLOC_CAP_8BIT); }
uint32_t heap8Largest() { return (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT); }

const char* reasonName(PowerReason r) {
  switch (r) {
    case PowerReason::Schedule: return "schedule";
    case PowerReason::ManualOn: return "manual_on";
    case PowerReason::ManualOff: return "manual_off";
    case PowerReason::ClockNotSynced: return "clock_not_synced";
    default: return "schedule_disabled";
  }
}

Settings loadSettings() {
  Settings s = defaultSettings();
  std::string json, error;
  if (!gStore.getString("settings", json)) {
    Serial.println("settings: none saved, using defaults");
  } else if (!settingsFromStoredJson(json, s, error)) {
    Serial.printf("settings: saved copy invalid (%s), using defaults\n", error.c_str());
  }
  return s;
}

// Power decision and what the panel shows. Runs every TICK_MS on core 1. panelOwned: the setup show or
// the clock when off owns the panel; the power decision and the setup code's rule are still worked out
// (the clock's own inputs depend on them), but nothing is drawn and the brightness is left alone.
void tick(bool panelOwned) {
  static bool lastOn = false, lastOnline = false, firstTick = true;
  static PowerReason lastReason = PowerReason::ClockNotSynced;
  static bool lastSetup = false;
  static bool clockLogged = false;
  static uint32_t lastHeapLogMs = 0;

  sys_stats::noteHeapLow(heap8Free());
  const ClockState clock = wallclock::now();
#ifndef OTA_TEST_NO_WIFI
  const bool online = prov::online();
#else
  const bool online = false;
#endif

  panel::Lock pl;  // decision and drawing are one step against the Spotify task's cover draws
  PowerDecision pd;
  uint8_t brightness;
  bool hasCover, bootCoverDone;
  {
    StateLock lock(gState);
    pd = gState.power.tick(gState.settings.schedule, clock, uptimeS());
    gState.lastPower = pd;
    gState.online = online;
    brightness = gState.settings.brightness;
    hasCover = gState.hasCover;
    bootCoverDone = gState.bootCoverDone;
  }
  SetupCodeInputs sc;
#ifndef OTA_TEST_NO_WIFI
  sc.hotspotUp = prov::hotspotUp();
  sc.fallback = prov::fallbackHotspot();
  sc.savedWifi = sc.hotspotUp && prov::hasSavedWifi();  // asks the Wi-Fi driver
#endif
  sc.online = online;
  sc.clockSynced = clock.synced;
  sc.powerOn = pd.on;
  const bool setupMode = showSetupCode(sc);
  gSetupMode = setupMode;

  if (clock.synced && !clockLogged) {
    clockLogged = true;
    Serial.printf("clock: synced, weekday %u %02u:%02u local\n", clock.weekday, clock.minuteOfDay / 60,
                  clock.minuteOfDay % 60);
  }
  if (firstTick || pd.on != lastOn || pd.reason != lastReason) {
    Serial.printf("power: %s (%s)\n", pd.on ? "ON" : "OFF", reasonName(pd.reason));
  }
  if (setupMode != lastSetup) Serial.printf("panel: setup pattern %s\n", setupMode ? "on" : "off");
  // Wake the Spotify task when its gate opens (panel on: poll at once; back online).
  const bool woke = pd.on && !lastOn;
  if (woke || (online && !lastOnline)) wakeWorker(gState);
  lastOn = pd.on;
  lastReason = pd.reason;
  lastOnline = online;
  lastSetup = setupMode;
  firstTick = false;

  const uint32_t now = millis();
  if (now - lastHeapLogMs >= 600000 || lastHeapLogMs == 0) {  // every 10 min: for the 24 h check, clock nights included
    lastHeapLogMs = now ? now : 1;
    Serial.printf("heap: uptime %u s, heap8 free %u largest %u min-ever %u | loop stack free %u B\n",
                  (unsigned)uptimeS(), (unsigned)heap8Free(), (unsigned)heap8Largest(),
                  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT),
                  (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  }

  PanelTarget t = panelTarget(setupMode, pd.on || setup_show_hw::forcesOn(), hasCover, brightness);
  uint8_t pct = t.brightnessPct;
  if (panelOwned) return;  // the setup show or the clock draws and sets brightness itself
  if (update_receiver::active()) {  // an update owns the panel: keep its brightness following power, draw nothing else
    panel::setBrightnessPct(pct);
    return;
  }
  if (woke && !setupMode) {
    // Just on: the clock may take the panel (nothing playing), and decides at the start of the next pass. Raising the
    // brightness now would blink the old cover first.
    gState.tickNow = true;
    return;
  }
  const panel::Shown shown = panel::shown();
  switch (t.content) {
    case PanelContent::Setup:
      if (shown != panel::Shown::Setup) {
        if (setup_qr_hw::modules() > 0) panel::showSetupQr(setup_qr_hw::bits(), setup_qr_hw::modules());
        else panel::showPattern(panel::Pattern::Setup);
      }
      break;
    case PanelContent::Placeholder:
      if (!bootCoverDone) {
        pct = 0;  // the saved cover may still be on its way: show nothing yet
      } else if (shown != panel::Shown::Placeholder) {
        panel::showPattern(panel::Pattern::Placeholder);
      }
      break;
    case PanelContent::Cover:
      if (shown != panel::Shown::Cover) {
        // The cover was replaced by a pattern (e.g. after first-time setup): stay dark until the
        // Spotify task has redrawn it from flash.
        pct = 0;
        bool ask;
        {
          StateLock lock(gState);
          ask = !gState.coverReloadPending;
          gState.coverReloadPending = true;
        }
        if (ask) wakeWorker(gState);
      }
      break;
  }
  static int lastPct = -1;
  if (pct != lastPct) {
    Serial.printf("panel: brightness %u%%, showing %s\n", pct,
                  t.content == PanelContent::Setup ? "setup" : (hasCover ? "cover" : "placeholder"));
    lastPct = pct;
  }
  panel::setBrightnessPct(pct);  // no-op when unchanged
}

#ifdef SHOW_BENCH
// Frame-time benchmark for the setup show: 60 frames per scene, each timed as 64 renderRow calls plus
// drawFrame's pixel writes and the flip.
struct BenchCtx {
  const show_render::Scene* scene;
  const show_render::Source* src;
};

void benchRow(void* ctx, int y, uint8_t* rgb) {
  const BenchCtx* c = static_cast<const BenchCtx*>(ctx);
  show_render::renderRow(*c->scene, *c->src, y, rgb);
}

void benchScene(const char* name, show_render::Scene sc, const show_render::Source& src) {
  uint32_t total = 0, worst = 0;
  for (int f = 0; f < 60; f++) {
    sc.angle = (uint16_t)(f * 1093 + 311);
    sc.arcHead = (uint16_t)(f * 2087 + 977);
    BenchCtx ctx{&sc, &src};
    const uint32_t t0 = micros();
    panel::drawFrame(benchRow, &ctx);
    const uint32_t dt = micros() - t0;
    total += dt;
    if (dt > worst) worst = dt;
  }
  Serial.printf("bench: %s avg %.1f ms max %.1f ms\n", name, total / 60.0 / 1000.0, worst / 1000.0);
}

void runShowBench() {
  static uint16_t cover[64 * 64];  // synthetic cover, only exists in the benchmark build
  for (int y = 0; y < 64; y++)
    for (int x = 0; x < 64; x++) cover[y * 64 + x] = (uint16_t)((((x >> 1) & 0x1F) << 11) | (((y >> 0) & 0x3F) << 5) | (((x + y) >> 2) & 0x1F));
  panel::setBrightnessPct(10);
  const show_render::Source withQr{setup_qr_hw::bits(), setup_qr_hw::modules(), nullptr};
  const show_render::Source plain{nullptr, 0, nullptr};
  const show_render::Source withCover{nullptr, 0, cover};
  show_render::Scene sc;
  sc.swirl = 128;
  benchScene("swirl", sc, withQr);
  sc = show_render::Scene();
  sc.swirl = 256; sc.arc = 255;
  benchScene("arc", sc, plain);
  sc = show_render::Scene();
  sc.swirl = 256; sc.arm = 128; sc.tap = 180; sc.tapR4 = 40;
  benchScene("tap", sc, plain);
  sc = show_render::Scene();
  sc.swirl = 256; sc.sleeve = 32;
  benchScene("sleeve", sc, withCover);
  sc = show_render::Scene();
  sc.swirl = 256; sc.fade = 128;
  benchScene("fade", sc, plain);

  uint32_t total = 0, worst = 0;
  for (int i = 0; i < 20; i++) {
    const uint32_t t0 = micros();
    panel::setBrightnessPct(i & 1 ? 60 : 10);
    const uint32_t dt = micros() - t0;
    total += dt;
    if (dt > worst) worst = dt;
  }
  Serial.printf("bench: brightness avg %.1f ms max %.1f ms\n", total / 20.0 / 1000.0, worst / 1000.0);
  Serial.printf("bench: heap8 free %u min-ever %u | loop stack free %u B\n", (unsigned)heap8Free(),
                (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
}

// Frame-time benchmark for the clock when off: 60 frames of each face across the first second of a new
// minute (Flip's flaps dropping), each timed as 64 renderRow calls plus drawFrame's pixel writes and the flip.
void clockBenchRow(void* ctx, int y, uint8_t* rgb) {
  clock_render::renderRow(*static_cast<const clock_render::Scene*>(ctx), y, rgb);
}

void runClockBench() {
  panel::setBrightnessPct(10);
  for (int f = 0; f < CLOCK_FACE_COUNT; f++) {
    clock_render::Scene sc;
    sc.face = static_cast<ClockFace>(f);
    sc.hour = 13;
    sc.minute = 0;
    sc.weekday = 1;
    sc.day = 21;
    uint32_t total = 0, worst = 0;
    for (int i = 0; i < 60; i++) {
      sc.second = (uint8_t)(i / 30);
      sc.ms = (uint16_t)((i % 30) * 33);
      const uint32_t t0 = micros();
      panel::drawFrame(clockBenchRow, &sc);
      const uint32_t dt = micros() - t0;
      total += dt;
      if (dt > worst) worst = dt;
    }
    Serial.printf("bench: clock %s avg %.1f ms max %.1f ms\n", clockFaceName(sc.face), total / 60.0 / 1000.0,
                  worst / 1000.0);
  }

  // Mixtape's turn-over (a second float row and a per-pixel resample) runs just after 00:00 and 12:00: time
  // 12:00:00.0 to 12:00:01.2 (37 frames, 33 ms apart).
  {
    clock_render::Scene sc;
    sc.face = ClockFace::Tape;
    sc.hour = 12;
    sc.minute = 0;
    sc.weekday = 1;
    sc.day = 21;
    uint32_t total = 0, worst = 0;
    const int frames = 37;
    for (int i = 0; i < frames; i++) {
      const int t = i * 33;
      sc.second = (uint8_t)(t / 1000);
      sc.ms = (uint16_t)(t % 1000);
      const uint32_t t0 = micros();
      panel::drawFrame(clockBenchRow, &sc);
      const uint32_t dt = micros() - t0;
      total += dt;
      if (dt > worst) worst = dt;
    }
    Serial.printf("bench: clock tape-turnover avg %.1f ms max %.1f ms\n", total / (float)frames / 1000.0,
                  worst / 1000.0);
  }
}
#endif

}  // namespace

void setup() {
  Serial.begin(115200);
  sys_stats::begin();
  Serial.printf("boot: heap8 free %u largest %u (before panel)\n", (unsigned)heap8Free(), (unsigned)heap8Largest());

  gState.mutex = xSemaphoreCreateMutex();
  panel::begin();  // brightness 0: fail dark from the first moment

  gState.settings = loadSettings();

#ifndef OTA_TEST_NO_WIFI
  prov::setBeforeHotspot([] { web_api::setListening(false); });  // the hotspot's server needs port 80
  wifi_link::begin();  // before prov::begin(), so the first join is seen
  prov::begin();
  Serial.printf("device name %s\n", prov::deviceName().c_str());
  setup_qr_hw::build();
  setup_show_hw::begin(gState);
#endif
  off_clock_hw::begin(gState);
#ifdef SHOW_BENCH
  runShowBench();
  runClockBench();
#endif
  wallclock::begin(gState.settings.tz);
#ifndef OTA_TEST_NO_WIFI
  web_api::begin(gState);
#endif
  ota::begin();  // prints version, partition and OTA state; runs in the no-Wi-Fi build too
  spotify_task::start(gState);
  Serial.printf("setup done: heap8 free %u largest %u\n", (unsigned)heap8Free(), (unsigned)heap8Largest());
}

// With -DOTA_TEST_NO_WIFI (rollback test build only) Wi-Fi is never started, so the image never
// comes online and must roll back after 120 s.
void loop() {
  static uint32_t lastTick = 0;
#ifndef OTA_TEST_NO_WIFI
  prov::loop(millis());
  web_api::setListening(!prov::hotspotUp());
  web_api::loop();
#endif
  ota::loop();
  ota::markGoodIfReady(prov::online());

  const uint32_t now = millis();
  const bool showOwns = setup_show_hw::loop(now);
  const bool clockOwns = off_clock_hw::loop(now, showOwns, gSetupMode);
  spotify_task::setShowRunning(showOwns);
#ifndef OTA_TEST_NO_WIFI
  wifi_link::loop(now, prov::online(), ota::uploading() || prov::hotspotUp() || showOwns, prov::waitingForAddress());
#endif
  if (gState.tickNow.exchange(false) || now - lastTick >= TICK_MS) {
    lastTick = now;
    tick(showOwns || clockOwns);
  }
  delay(showOwns || clockOwns ? 1 : LOOP_IDLE_MS);
}
