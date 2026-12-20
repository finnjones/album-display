#pragma once
#include <stdint.h>

#include <string>

// Wi-Fi provisioning (SoftAP hotspot via ESP-IDF network_provisioning), hotspot fallback,
// device key and mDNS. Call begin() once from setup() and loop() frequently from the main loop.
namespace prov {

void begin();
void loop(uint32_t nowMs);

// Station has an IP address.
bool online();
// On the Wi-Fi without an address after rejoin() (core/hotspot_rule.h).
bool waitingForAddress();
// The provisioning hotspot is up (or being torn down).
bool hotspotUp();
// The hotspot is up because the saved network could not be reached (core/hotspot_rule.h), not for first-time setup.
bool fallbackHotspot();
// Station credentials are stored (false on a fresh device: first-time setup).
bool hasSavedWifi();

// Called on the main task right before the provisioning hotspot starts, so the owner of port 80
// can release it. Set it before begin(). Null (the default) means no call.
void setBeforeHotspot(void (*fn)());

// 64 lowercase hex chars; created on first boot and kept in NVS ("album"/"dev_key").
const std::string& deviceKey();
// "AlbumDisplay-XXXX" from the last two bytes of the STA MAC (uppercase hex).
const std::string& deviceName();
// Per-display setup code (8 chars) and hotspot password (10 chars), made on first boot and kept in
// NVS ("album"/"setup_code", "ap_pass"). Valid after begin(); shown only in the setup QR.
const std::string& setupCode();
const std::string& apPassword();

// Events for the setup show, each true once per event (and cleared when it is read); all three are
// cleared when the hotspot starts. Credentials received from the app / the join worked / the join failed.
bool takeCredsReceived();
bool takeJoinOk();
bool takeJoinFailed();

// Leaves the saved network and joins it again (the saved network is kept, the radio stays on); false
// (and nothing done) when the hotspot is up or no network is saved. Main loop task only.
bool rejoin();

// Erases Wi-Fi credentials, the "album" NVS namespace and the cached cover, then restarts.
void factoryReset();

}  // namespace prov
