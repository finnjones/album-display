#include "hw/provisioning.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <network_provisioning/manager.h>
#include <network_provisioning/scheme_softap.h>

#include <atomic>

#include "hw/cover_store.h"
#include "core/hotspot_rule.h"
#include "core/saved_wifi_retry.h"
#include "core/setup_secrets.h"
#include "hw/nvs_store.h"

// Uses ESP-IDF's network_provisioning component (the Arduino WiFiProv wrapper uses the same one):
// the wrapper cannot register a custom endpoint, reset after a failed attempt, or stop on our timer.
//
// mDNS: this module owns it. MDNS.begin() runs once, when the station first has an IP. The caller
// must call ArduinoOTA.setMdnsEnabled(false) before ArduinoOTA.begin() so OTA never calls
// MDNS.begin()/MDNS.end() itself (espota only needs the albumdisplay.local hostname).

namespace prov {
namespace {

constexpr uint32_t STA_NUDGE_MS = 60000;      // off the network, no hotspot: start a connection attempt this often
constexpr uint32_t QUIET_WAIT_MS = 100;       // quietStation(): time for a reconnect already on its way to start
constexpr uint32_t SUCCESS_STOP_MS = 30000;   // stop provisioning this long after credentials succeed
constexpr uint32_t KEY_READ_STOP_MS = 2000;   // ...or this long after the app read device-key (when that read was after success)
constexpr uint32_t SUCCESS_AFTER_KEY_STOP_MS = 12000;  // ...or this long after success when the app read device-key before success (the phone polls status every 5 s)
constexpr uint32_t REJOIN_LEAVE_WAIT_MS = 1000;  // rejoin(): longest wait for the station to report it left
constexpr const char* KEY_ENDPOINT = "device-key";

NvsStore store("album");
std::string gKey;
std::string gName;
setup_secrets::Secrets gSecrets;  // never logged; shown only in the setup QR

// Written by event/handler tasks, read by loop().
std::atomic<bool> evEnd{false};
std::atomic<bool> evPending{false};  // credentials received, result not known yet
std::atomic<uint32_t> evPendingMs{0};
std::atomic<bool> evOk{false};       // credentials from the app connected
std::atomic<uint32_t> evOkMs{0};
std::atomic<uint32_t> keyReadMs{0};
std::atomic<bool> evRestore{false};  // the saved network is blank in memory (hotspot start, failed attempt): put it back
// One-shot latches for the setup show (read and cleared by the take...() functions below).
std::atomic<bool> evShowCreds{false};
std::atomic<bool> evShowOk{false};
std::atomic<bool> evShowFail{false};

// loop()-task state.
bool gBegun = false;
bool gHotspot = false;
bool gMdns = false;
bool gOnline = false;
bool gStopRequested = false;
HotspotRule gHotspotRule;
SavedWifiRetry gRetry;      // while the hotspot is up
uint32_t gLastNudge = 0;    // while it is not
wifi_config_t gOldCfg = {};  // saved STA config taken when the hotspot starts
bool gHaveOldCfg = false;    // ...and there was one: a fallback hotspot, not first-time setup
void (*gBeforeHotspot)() = nullptr;

std::string toHex(const uint8_t* b, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; i++) {
    s += d[b[i] >> 4];
    s += d[b[i] & 15];
  }
  return s;
}

void loadOrCreateKey() {
  std::string k;
  if (store.getString("dev_key", k) && k.size() == 64) {
    gKey = k;
    return;
  }
  uint8_t raw[32];
  esp_fill_random(raw, sizeof(raw));
  gKey = toHex(raw, sizeof(raw));
  if (!store.putString("dev_key", gKey)) Serial.println("prov: WARNING could not persist device key");
}

void fillRandom(uint8_t* out, size_t n) { esp_fill_random(out, n); }

void loadOrCreateSecrets() { gSecrets = setup_secrets::loadOrCreate(store, fillRandom); }

void makeName() {
  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char buf[24];
  snprintf(buf, sizeof(buf), "AlbumDisplay-%02X%02X", mac[4], mac[5]);
  gName = buf;
}

// Same test the provisioning manager uses: a stored STA SSID.
bool hasSavedCredentials() {
  wifi_config_t cfg = {};
  if (esp_wifi_get_config(WIFI_IF_STA, &cfg) != ESP_OK) return false;
  return cfg.sta.ssid[0] != 0;
}

bool staHasIp() { return WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0); }

// Modem sleep (the default) made pings and OTA uploads time out; the device is mains-powered.
// Re-applied after every WiFi.mode() change and when the station gets an IP, since the
// provisioning manager and mode switches can reset the power-save mode.
void noModemSleep() { WiFi.setSleep(false); }

// 20 MHz channels only. The display needs a few KB/s, and a 20 MHz channel takes in half the noise of a 40 MHz one
// (about 3 dB), which counts on a weak link. Changes nothing when the access point uses 20 MHz anyway. Set once at
// start, before the first join, and again when the setup hotspot closes (resumeStation). esp_wifi_restore() (factory
// reset, which then restarts) clears it; logChannel() prints the width in use each time the display comes online.
void narrowChannel() {
  const esp_err_t err = esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);
  if (err != ESP_OK) Serial.printf("prov: 20 MHz refused (%s)\n", esp_err_to_name(err));
}

// The width in use, and whether the access point offers 40 MHz at all (if not, narrowChannel() changes nothing).
void logChannel() {
  wifi_bandwidth_t bw = WIFI_BW_HT20;
  wifi_ap_record_t ap = {};
  const bool haveBw = esp_wifi_get_bandwidth(WIFI_IF_STA, &bw) == ESP_OK;
  const bool haveAp = esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
  Serial.printf("prov: channel %u, width %s, access point %s\n", haveAp ? (unsigned)ap.primary : 0u,
                !haveBw ? "?" : bw == WIFI_BW_HT40 ? "40 MHz" : "20 MHz",
                !haveAp ? "?" : ap.second == WIFI_SECOND_CHAN_NONE ? "20 MHz" : "20/40 MHz");
}

// Provisioning events (event-loop task): keep short, only flip flags.
void onProvEvent(void*, network_prov_cb_event_t event, void*) {
  switch (event) {
    case NETWORK_PROV_WIFI_CRED_RECV:
      evPendingMs = millis();
      evPending = true;
      evShowCreds = true;
      break;
    case NETWORK_PROV_WIFI_CRED_FAIL:
      // The library also reports this when a network that worked drops before the hotspot closes. Keep those details:
      // the reset below erases them, and the display joins that network again by itself.
      if (evOk) break;
      evShowFail = true;
      network_prov_mgr_reset_wifi_sm_state_on_failure();  // let the app resend; hotspot stays up
      evRestore = true;   // loop() puts the old saved network back (the reset clears credentials)
      evPending = false;  // last: loop() acts on the saved network from here on
      break;
    case NETWORK_PROV_WIFI_CRED_SUCCESS:
      evOkMs = millis();
      evOk = true;
      evPending = false;
      evShowOk = true;
      break;
    case NETWORK_PROV_END:
      evEnd = true;
      break;
    default:
      break;
  }
}

// device-key endpoint (protocomm task). Only reachable inside the encrypted security-1 session.
esp_err_t keyHandler(uint32_t, const uint8_t*, ssize_t, uint8_t** outbuf, ssize_t* outlen, void*) {
  uint8_t* out = (uint8_t*)malloc(gKey.size());
  if (!out) return ESP_ERR_NO_MEM;
  memcpy(out, gKey.data(), gKey.size());
  *outbuf = out;
  *outlen = (ssize_t)gKey.size();
  uint32_t t = millis();
  keyReadMs = t ? t : 1;
  return ESP_OK;
}

// Ends any connection attempt and keeps the framework from starting another. While one runs the Wi-Fi driver refuses
// changed settings and scans (ESP_ERR_WIFI_STATE), and with the saved network out of reach one nearly always runs:
// the framework starts the next as soon as the last has failed.
void quietStation() {
  WiFi.setAutoReconnect(false);
  esp_wifi_disconnect();
  delay(QUIET_WAIT_MS);
  esp_wifi_disconnect();
}

// Back to plain station mode, with the framework reconnecting by itself again.
void resumeStation() {
  if (WiFi.getMode() != WIFI_STA) WiFi.mode(WIFI_STA);
  noModemSleep();
  narrowChannel();  // again, in case the hotspot's mode changes reset it
  WiFi.setAutoReconnect(true);
  if (!staHasIp() && hasSavedCredentials()) WiFi.begin();
}

esp_err_t startProvisioning() {
  return network_prov_mgr_start_provisioning(NETWORK_PROV_SECURITY_1, gSecrets.setupCode.c_str(), gName.c_str(),
                                             gSecrets.apPassword.c_str());
}

bool phoneOnHotspot() {
  wifi_sta_list_t list = {};
  return esp_wifi_ap_get_sta_list(&list) == ESP_OK && list.num > 0;
}

// Puts the saved network back in memory (and in flash, if details from the app replaced it there).
void putBackSavedNetwork(uint32_t now) {
  if (esp_wifi_set_config(WIFI_IF_STA, &gOldCfg) != ESP_OK) {  // refused while an attempt runs: end it, then again
    esp_wifi_disconnect();
    return;
  }
  evRestore = false;
  gRetry.restart(now);
  Serial.println("prov: saved network put back");
}

// Gives up on details from the app that neither worked nor failed, so that the library takes new ones.
void dropDetails() {
  if (evOk) return;  // they worked after all, just now
  // On the network without an address the reset goes through, and leaves the network itself. While connecting it is
  // refused: end the attempt and reset at once, before the library's event handler starts the next one.
  if (network_prov_mgr_reset_wifi_sm_state_for_reprovision() != ESP_OK) {
    esp_wifi_disconnect();
    if (network_prov_mgr_reset_wifi_sm_state_for_reprovision() != ESP_OK) return;  // again on the next pass
  }
  Serial.println("prov: no result for the new network, dropped");
  evOk = false;
  evShowFail = true;
  evRestore = true;
  evPending = false;
}

void startHotspot(uint32_t now) {
  if (gHotspot) return;
  if (gBeforeHotspot) gBeforeHotspot();
  gHaveOldCfg = hasSavedCredentials() && esp_wifi_get_config(WIFI_IF_STA, &gOldCfg) == ESP_OK;
  network_prov_mgr_config_t cfg = {};
  cfg.scheme = network_prov_scheme_softap;
  network_prov_event_handler_t none = NETWORK_PROV_EVENT_HANDLER_NONE;
  memcpy(&cfg.scheme_event_handler, &none, sizeof(none));
  cfg.app_event_handler.event_cb = onProvEvent;
  cfg.app_event_handler.user_data = nullptr;

  if (network_prov_mgr_init(cfg) != ESP_OK) {
    Serial.println("prov: manager init failed");
    return;
  }
  evEnd = false;
  evRestore = false;
  evPending = false;
  evOk = false;
  evShowCreds = false;
  evShowOk = false;
  evShowFail = false;
  keyReadMs = 0;
  gStopRequested = false;

  bool ok = network_prov_mgr_disable_auto_stop(1000) == ESP_OK &&
            network_prov_mgr_endpoint_create(KEY_ENDPOINT) == ESP_OK;
  if (ok && gHaveOldCfg) {
    quietStation();
    ok = startProvisioning() == ESP_OK;
    if (!ok) {  // an attempt slipped in: once more
      quietStation();
      ok = startProvisioning() == ESP_OK;
    }
  } else if (ok) {
    ok = startProvisioning() == ESP_OK;
  }
  ok = ok && network_prov_mgr_endpoint_register(KEY_ENDPOINT, keyHandler, nullptr) == ESP_OK;
  if (!ok) {
    Serial.println("prov: hotspot start failed");
    network_prov_mgr_deinit();
    if (gHaveOldCfg) {  // go on trying the saved network
      if (!hasSavedCredentials()) esp_wifi_set_config(WIFI_IF_STA, &gOldCfg);
      resumeStation();
    }
    return;
  }
  gHotspot = true;
  if (gHaveOldCfg) {
    evRestore = true;  // the manager blanked the saved network in memory
    gRetry.restart(now);
  }
  Serial.printf("prov: hotspot up, SSID %s\n", gName.c_str());
}

void startMdns() {
  if (gMdns) return;
  if (!MDNS.begin("albumdisplay")) {
    Serial.println("prov: mDNS start failed");
    return;
  }
  MDNS.addService("albumdisplay", "tcp", 80);
  MDNS.addServiceTxt("albumdisplay", "tcp", "name", gName.c_str());
  MDNS.addServiceTxt("albumdisplay", "tcp", "api", "1");
  gMdns = true;
  Serial.println("prov: mDNS albumdisplay.local");
}

}  // namespace

const std::string& deviceKey() { return gKey; }
const std::string& deviceName() { return gName; }
const std::string& setupCode() { return gSecrets.setupCode; }
const std::string& apPassword() { return gSecrets.apPassword; }
bool online() { return gOnline; }
bool waitingForAddress() { return gHotspotRule.waitingForAddress(); }
bool hotspotUp() { return gHotspot; }
bool fallbackHotspot() { return gHotspot && gHaveOldCfg; }
bool hasSavedWifi() { return hasSavedCredentials(); }
bool takeCredsReceived() { return evShowCreds.exchange(false); }
bool takeJoinOk() { return evShowOk.exchange(false); }
bool takeJoinFailed() { return evShowFail.exchange(false); }
void setBeforeHotspot(void (*fn)()) { gBeforeHotspot = fn; }

void begin() {
  if (gBegun) return;
  gBegun = true;
  loadOrCreateKey();
  loadOrCreateSecrets();
  makeName();
#ifdef DEV_LOG_KEY
  devLogHw().printf("prov: device key %s\n", gKey.c_str());  // hardware UART only, never the Wi-Fi log
#endif
  WiFi.mode(WIFI_STA);
  noModemSleep();
  Serial.println("prov: Wi-Fi modem sleep off");
  narrowChannel();
  gHotspotRule.restart(millis());
  if (hasSavedCredentials()) {
    Serial.println("prov: saved credentials, connecting");
    WiFi.begin();
  } else {
    Serial.println("prov: no saved credentials");
    startHotspot(millis());
  }
}

void loop(uint32_t now) {
  if (!gBegun) return;

  bool nowOnline = staHasIp();
  if (nowOnline && !gOnline) {
    Serial.printf("prov: online, ip %s\n", WiFi.localIP().toString().c_str());
    logChannel();
    startMdns();
    noModemSleep();
  }
  if (!nowOnline && gOnline) gLastNudge = now;  // the framework reconnects by itself first
  gOnline = nowOnline;
  const bool savedWifi = nowOnline || gHotspot || hasSavedCredentials();
  const bool hotspotDue = gHotspotRule.step(now, nowOnline, WiFi.STA.connected(), savedWifi);

  // Hotspot torn down (event END): release the manager and return to plain STA.
  if (gHotspot && evEnd) {
    network_prov_mgr_deinit();
    resumeStation();
    gHotspot = false;
    gStopRequested = false;
    gLastNudge = now;
    if (!gOnline) gHotspotRule.restart(now);
    Serial.println("prov: hotspot closed");
    return;
  }

  if (gHotspot) {
    bool credsInFlight = evPending || evOk;
    if (!gStopRequested) {
      bool stop = false;
      if (gOnline && !credsInFlight) {
        stop = true;  // the saved network came back: it wins
      } else if (evOk) {
        uint32_t okAt = evOkMs, kr = keyReadMs;
        // Signed: the result can have come after `now` was read.
        if ((int32_t)(now - okAt) >= (int32_t)SUCCESS_STOP_MS) stop = true;
        if (kr && (int32_t)(kr - okAt) >= 0 && (int32_t)(now - kr) >= (int32_t)KEY_READ_STOP_MS) stop = true;  // key read after success: app has its key and is leaving
        if (kr && (int32_t)(kr - okAt) < 0 && (int32_t)(now - okAt) >= (int32_t)SUCCESS_AFTER_KEY_STOP_MS) stop = true;  // key read before success: linger for the status poll
      }
      if (stop) {
        gStopRequested = true;
        network_prov_mgr_stop_provisioning();
      } else if (gHaveOldCfg) {
        HotspotNow in;
        // evPending is read first: the event handler clears it last.
        in.detailsPending = evPending;
        in.detailsAt = evPendingMs;
        in.detailsOk = evOk;
        in.savedBlank = evRestore;
        in.online = gOnline;
        in.phoneJoined = phoneOnHotspot();
        switch (gRetry.step(now, in)) {
          case RetryAction::PutBack: putBackSavedNetwork(now); break;
          case RetryAction::DropDetails: dropDetails(); break;
          case RetryAction::Join: WiFi.begin(); break;
          case RetryAction::Leave: esp_wifi_disconnect(); break;
          case RetryAction::None: break;
        }
      }
    }
  } else if (hotspotDue) {
    startHotspot(now);
    if (!gHotspot) gHotspotRule.startFailed(now);
  } else if (!gOnline && now - gLastNudge >= STA_NUDGE_MS) {
    // The framework reconnects by itself after most losses, but gives up after some (a refused password, for one).
    gLastNudge = now;
    if (!WiFi.STA.connected() && hasSavedCredentials()) WiFi.begin();
  }
}

// WiFi.disconnect() reports reason ASSOC_LEAVE, after which Arduino's station code does not reconnect by
// itself, hence the explicit join. WiFi.begin() does nothing while the station still reads as connected,
// so first wait (bounded) for the "disconnected" event to clear that; if the wait fails, reconnect()
// issues the connect regardless. online() falls to false until the station has an address again.
bool rejoin() {
  if (!gBegun || gHotspot || !hasSavedCredentials()) return false;
  gHotspotRule.onOwnRejoin(millis());
  // Keep the saved network, keep the radio on.
  if (WiFi.disconnect(false, false, REJOIN_LEAVE_WAIT_MS)) WiFi.begin();
  else WiFi.reconnect();
  return true;
}

// Clears the "album" namespace, which holds the setup code and hotspot password, so the display
// makes new ones on the next boot (the QR then shows the new pair).
void factoryReset() {
  Serial.println("prov: factory reset");
  if (gHotspot) network_prov_mgr_stop_provisioning();
  esp_wifi_restore();
  Preferences p;
  if (p.begin("album", false)) {
    p.clear();
    p.end();
  }
  cover_store::erase();
  delay(200);
  esp_restart();
}

}  // namespace prov
