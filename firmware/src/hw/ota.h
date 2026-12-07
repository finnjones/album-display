#pragma once
#include <stdint.h>

// Wi-Fi firmware updates (ArduinoOTA in dev builds, POST /update in release builds) with automatic rollback of images that never come online.
//
// Rollback model: the bootloader boots a freshly OTA-flashed image in "pending verify" state. This
// module overrides the core's verifyRollbackLater() hook so the core does NOT auto-validate it;
// markGoodIfReady() is the only place that cancels the rollback, and only once the image is online
// with the update path listening (dev: ArduinoOTA; release: the web API), so a later update can
// still be pushed. An image that is still pending
// 120 s after boot and not online is invalidated and the previous slot is booted.
// Images that are not pending (USB-flashed, already valid) are never touched.
namespace ota {

// Safe to call early (e.g. right after prov::begin()). Dev builds configure ArduinoOTA; the
// actual ArduinoOTA.begin() is deferred to the first loop() where prov::online() is true, because the
// UDP listener needs a network interface. Also prints one boot line (version, slot, OTA state).
void begin();
// Dev builds: starts ArduinoOTA once online, then services it. Release builds: does nothing.
// Call frequently.
void loop();
// Call every loop iteration with prov::online().
void markGoodIfReady(bool online);
// True from an update starting (ArduinoOTA onStart, or setUploading(true)) until it fails (or reboot). Any task may call it; the Spotify task
// starts no HTTPS request while it is true, so the OTA receive path gets the heap and CPU.
bool uploading();
// Marks an update as running (true) or finished/failed (false); the web API calls this around POST /update.
void setUploading(bool on);

}  // namespace ota
