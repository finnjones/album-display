#include "hw/ota.h"

#ifndef RELEASE_BUILD
#include <ArduinoOTA.h>
#endif
#include <Arduino.h>
#include <esp_ota_ops.h>

#include <atomic>

#include "config.h"
#include "core/ota_policy.h"
#include "hw/dev_log.h"
#include "hw/off_clock_hw.h"
#include "hw/provisioning.h"
#include "hw/setup_show_hw.h"
#include "hw/web_api.h"
#ifndef RELEASE_BUILD
#include "secrets.h"
#endif

// Core hook (weak, C linkage, esp32-hal-misc.c): returning true stops initArduino() from marking a
// pending image valid at startup. The only caller of esp_ota_mark_app_valid_cancel_rollback() is
// markGoodIfReady() below.
extern "C" bool verifyRollbackLater() { return true; }

namespace ota {

namespace {

bool configured = false;
#ifndef RELEASE_BUILD
bool otaListening = false;  // ArduinoOTA.begin() has run
#endif
bool settled = false;       // nothing more to decide (valid or not pending)
std::atomic<bool> gUploading{false};  // set by an update starting (main loop), read by the Spotify task

const char* stateName(esp_ota_img_states_t s) {
  switch (s) {
    case ESP_OTA_IMG_NEW: return "new";
    case ESP_OTA_IMG_PENDING_VERIFY: return "pending-verify";
    case ESP_OTA_IMG_VALID: return "valid";
    case ESP_OTA_IMG_INVALID: return "invalid";
    case ESP_OTA_IMG_ABORTED: return "aborted";
    default: return "undefined";
  }
}

bool runningState(esp_ota_img_states_t& st) {
  const esp_partition_t* p = esp_ota_get_running_partition();
  return p && esp_ota_get_state_partition(p, &st) == ESP_OK;
}

}  // namespace

void begin() {
  if (configured) return;
  configured = true;

#ifndef RELEASE_BUILD
  ArduinoOTA.setHostname("albumdisplay");
  ArduinoOTA.setPassword(OTA_PASS);
  ArduinoOTA.setMdnsEnabled(false);  // prov owns mDNS (hostname albumdisplay)
  ArduinoOTA.onStart([]() {
    gUploading.store(true);
    setup_show_hw::onUpdateStarted();  // ArduinoOTA.handle() runs in the main loop, no lock held
    off_clock_hw::onUpdateStarted();   // the clock leaves, blanked, dark while the display is off
    Serial.println("ota: upload started, Spotify polling paused");
  });
#ifdef DEV_LOG_KEY
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    static unsigned int lastTenth = 0;
    const unsigned int tenth = total ? (unsigned int)((uint64_t)done * 10 / total) : 0;
    if (tenth < lastTenth) lastTenth = 0;  // a new upload
    if (tenth > lastTenth) {
      lastTenth = tenth;
      DEV_LOGF("ota: progress %u%% (%u/%u B)\n", tenth * 10, done, total);
    }
  });
#endif
  ArduinoOTA.onError([](ota_error_t err) {
    gUploading.store(false);
    DEV_LOGF("ota: error code %d\n", (int)err);
    Serial.println("ota: upload failed, Spotify polling resumes");
  });
#endif  // !RELEASE_BUILD

  const esp_partition_t* p = esp_ota_get_running_partition();
  esp_ota_img_states_t st;
  // A USB-flashed image has no otadata state (ESP_ERR_NOT_SUPPORTED); report that as "none".
  const char* sn = runningState(st) ? stateName(st) : "none";
  Serial.printf("album-display firmware %s, partition %s, ota state %s\n", FIRMWARE_VERSION, p ? p->label : "?", sn);
}

bool uploading() { return gUploading.load(); }

void setUploading(bool on) { gUploading.store(on); }

void loop() {
#ifdef RELEASE_BUILD
  // Updates arrive by POST /update (web_api); nothing to service here.
#else
  if (!configured) return;
  if (!otaListening) {
    if (!prov::online()) return;
    ArduinoOTA.begin();
    otaListening = true;
    Serial.println("OTA ready (albumdisplay.local)");
  }
  ArduinoOTA.handle();
#endif
}

void markGoodIfReady(bool online) {
  if (settled) return;

  esp_ota_img_states_t st;
  if (!runningState(st) || st != ESP_OTA_IMG_PENDING_VERIFY) {
    settled = true;  // USB-flashed or already valid: nothing to do
    return;
  }

#ifdef RELEASE_BUILD
  const bool ready = online && web_api::listening();  // a later update can still be pushed
#else
  const bool ready = online && otaListening;
#endif
  switch (otaDecide(true, ready, millis())) {
    case OtaAction::MarkValid:
      settled = true;
      esp_ota_mark_app_valid_cancel_rollback();
      Serial.println("OTA: image online, marked valid");
      break;
    case OtaAction::Rollback:
      Serial.println("OTA: still pending and not online after 120 s, rolling back");
      Serial.flush();
      esp_ota_mark_app_invalid_rollback_and_reboot();
      break;
    case OtaAction::None: break;
  }
}

}  // namespace ota
