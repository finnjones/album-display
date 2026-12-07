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
#include "hw/ota.h"
#include "hw/panel.h"
#include "hw/provisioning.h"
#include "hw/setup_qr_hw.h"
#include "hw/shared_state.h"
#include "hw/spotify_task.h"
#include "hw/update_receiver.h"
#include "hw/wallclock.h"
#include "hw/web_api.h"

namespace {

constexpr uint32_t TICK_MS = 200;
constexpr uint32_t LOOP_IDLE_MS = 5;  // web server latency stays well under 0.5 s

SharedState gState;
NvsStore gStore("album");  // web_api saves "settings" in the same namespace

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
  } else if (!settingsFromJson(json, s, error)) {
    Serial.printf("settings: saved copy invalid (%s), using defaults\n", error.c_str());
  }
  return s;
}

// Power decision and what the panel shows. Runs every TICK_MS on core 1.
void tick() {
  static bool lastOn = false, lastOnline = false, firstTick = true;
  static PowerReason lastReason = PowerReason::ClockNotSynced;
  static bool lastSetup = false;
  static bool clockLogged = false;
  static uint32_t lastHeapLogMs = 0;

  const ClockState clock = wallclock::now();
#ifndef OTA_TEST_NO_WIFI
  const bool online = prov::online();
  const bool setupMode = prov::hotspotUp() && !prov::hasSavedWifi();
#else
  const bool online = false;
  const bool setupMode = false;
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
  if ((pd.on && !lastOn) || (online && !lastOnline)) wakeWorker(gState);
  lastOn = pd.on;
  lastReason = pd.reason;
  lastOnline = online;
  lastSetup = setupMode;
  firstTick = false;

  PanelTarget t = panelTarget(setupMode, pd.on, hasCover, brightness);
  uint8_t pct = t.brightnessPct;
  if (update_receiver::active()) {  // an update owns the panel: keep its brightness following power, draw nothing else
    panel::setBrightnessPct(pct);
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

  const uint32_t now = millis();
  if (now - lastHeapLogMs >= 600000 || lastHeapLogMs == 0) {  // every 10 min: for the 24 h check
    lastHeapLogMs = now ? now : 1;
    Serial.printf("heap: uptime %u s, heap8 free %u largest %u min-ever %u | loop stack free %u B\n",
                  (unsigned)uptimeS(), (unsigned)heap8Free(), (unsigned)heap8Largest(),
                  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT),
                  (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.printf("boot: heap8 free %u largest %u (before panel)\n", (unsigned)heap8Free(), (unsigned)heap8Largest());

  gState.mutex = xSemaphoreCreateMutex();
  panel::begin();  // brightness 0: fail dark from the first moment

  gState.settings = loadSettings();

#ifndef OTA_TEST_NO_WIFI
  prov::setBeforeHotspot([] { web_api::setListening(false); });  // the hotspot's server needs port 80
  prov::begin();
  Serial.printf("device name %s\n", prov::deviceName().c_str());
  setup_qr_hw::build();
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
  if (now - lastTick >= TICK_MS) {
    lastTick = now;
    tick();
  }
  delay(LOOP_IDLE_MS);
}
