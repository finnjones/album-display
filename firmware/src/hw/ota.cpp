#include "hw/ota.h"

#include <ArduinoOTA.h>
#include <Arduino.h>
#include <esp_ota_ops.h>

#include <atomic>

#include "config.h"
#include "core/ota_policy.h"
#include "hw/dev_log.h"
#include "hw/provisioning.h"
#include "secrets.h"

// Core hook (weak, C linkage, esp32-hal-misc.c): returning true stops initArduino() from marking a
// pending image valid at startup. The only caller of esp_ota_mark_app_valid_cancel_rollback() is
// markGoodIfReady() below.
extern "C" bool verifyRollbackLater() { return true; }

namespace ota {

namespace {

bool configured = false;
bool otaListening = false;  // ArduinoOTA.begin() has run
bool settled = false;       // nothing more to decide (valid or not pending)
std::atomic<bool> gUploading{false};  // set by onStart (main loop), read by the Spotify task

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

  ArduinoOTA.setHostname("albumdisplay");
  ArduinoOTA.setPassword(OTA_PASS);
  ArduinoOTA.setMdnsEnabled(false);  // prov owns mDNS (hostname albumdisplay)
  ArduinoOTA.onStart([]() {
    gUploading.store(true);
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

  const esp_partition_t* p = esp_ota_get_running_partition();
  esp_ota_img_states_t st;
  // A USB-flashed image has no otadata state (ESP_ERR_NOT_SUPPORTED); report that as "none".
  const char* sn = runningState(st) ? stateName(st) : "none";
  Serial.printf("album-display firmware %s, partition %s, ota state %s\n", FIRMWARE_VERSION, p ? p->label : "?", sn);
}

bool uploading() { return gUploading.load(); }

void loop() {
  if (!configured) return;
  if (!otaListening) {
    if (!prov::online()) return;
    ArduinoOTA.begin();
    otaListening = true;
    Serial.println("OTA ready (albumdisplay.local)");
  }
  ArduinoOTA.handle();
}

void markGoodIfReady(bool online) {
  if (settled) return;

  esp_ota_img_states_t st;
  if (!runningState(st) || st != ESP_OTA_IMG_PENDING_VERIFY) {
    settled = true;  // USB-flashed or already valid: nothing to do
    return;
  }

  switch (otaDecide(true, online && otaListening, millis())) {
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
