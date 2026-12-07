#include "hw/web_api.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WebServer.h>

#include <string>

#include "core/api_json.h"
#include "core/image.h"
#include "core/schedule.h"
#include "hw/cover_store.h"
#include "hw/dev_log.h"
#include "hw/nvs_store.h"
#include "hw/provisioning.h"
#include "hw/wallclock.h"

namespace {

constexpr size_t MAX_BODY_BYTES = 2048;
constexpr uint32_t RESET_DELAY_MS = 500;

// WebServer::begin() returns silently when bind/listen fails (e.g. the provisioning hotspot's
// server holds port 80), so read the listening flag of the protected NetworkServer member.
class ApiServer : public WebServer {
 public:
  using WebServer::WebServer;
  bool listening() { return static_cast<bool>(_server); }
};

ApiServer gServer(80);
bool gListening = false;
bool gBusyLogged = false;
SharedState* gState = nullptr;
NvsStore gStore("album");
bool gResetPending = false;
uint32_t gResetAtMs = 0;

void sendError(int code, const char* reason) {
  JsonDocument doc;
  doc["error"] = reason;
  std::string out;
  serializeJson(doc, out);
  gServer.send(code, "application/json", out.c_str());
}

void sendJson(int code, const std::string& body) { gServer.send(code, "application/json", body.c_str()); }

bool authorized() {
  String given = gServer.header("X-Device-Key");
  if (keyMatches(std::string_view(given.c_str(), given.length()), prov::deviceKey())) return true;
  sendError(401, "unauthorized");
  return false;
}

// Request body, or false after sending a 400.
bool readBody(std::string& out) {
  const String& plain = gServer.arg("plain");
  if (plain.length() == 0 || plain.length() > MAX_BODY_BYTES) {
    sendError(400, "invalid body");
    return false;
  }
  out.assign(plain.c_str(), plain.length());
  return true;
}

void handleInfo() {
  sendJson(200, infoToJson(prov::deviceName(), true));
}

void handleState() {
  if (!authorized()) return;
  ClockState clock = wallclock::now();  // no lock needed
  DisplayState ds{};
  {
    StateLock lock(*gState);
    ds.power = gState->lastPower;
    ds.brightness = gState->settings.brightness;
    ds.hasCover = gState->hasCover;
    ds.coverId = gState->coverId;
    ds.title = gState->title;
    ds.link = gState->link;
    ds.clockSynced = clock.synced;
    ds.lastError = gState->lastError;
    ds.nextChangeMinute = -1;
    if (clock.synced && gState->settings.schedule.enabled) {
      uint16_t m = nextChangeMinute(gState->settings.schedule, clock.weekday, clock.minuteOfDay);
      if (m != NO_SCHEDULED_CHANGE) ds.nextChangeMinute = static_cast<int16_t>(m);
    }
  }
  sendJson(200, stateToJson(ds));
}

void handleCover() {
  if (!authorized()) return;
  bool ok = cover_store::streamPixels(
      [] {
        gServer.setContentLength(COVER_PIXELS * 2);
        gServer.send(200, "application/octet-stream", "");
      },
      [](const uint8_t* data, size_t n) {
        gServer.sendContent(reinterpret_cast<const char*>(data), n);
        return true;
      });
  if (!ok) sendError(404, "no cover");
}

void handleGetSettings() {
  if (!authorized()) return;
  Settings copy;
  {
    StateLock lock(*gState);
    copy = gState->settings;
  }
  sendJson(200, settingsToJson(copy));
}

void handlePutSettings() {
  if (!authorized()) return;
  std::string body;
  if (!readBody(body)) return;

  Settings next;
  {
    StateLock lock(*gState);
    next = gState->settings;
  }
  std::string error;
  if (!settingsFromJson(body, next, error)) {
    sendError(400, error.c_str());
    return;
  }
  bool tzChanged;
  {
    StateLock lock(*gState);
    tzChanged = next.tz != gState->settings.tz;
    gState->settings = next;
  }
  gStore.putString("settings", settingsToJson(next));
  if (tzChanged) wallclock::setTz(next.tz);
  gServer.send(204);
}

void handlePower() {
  if (!authorized()) return;
  std::string body;
  if (!readBody(body)) return;
  JsonDocument doc;
  if (deserializeJson(doc, body) != DeserializationError::Ok || !doc["mode"].is<const char*>()) {
    sendError(400, "invalid body");
    return;
  }
  std::string mode = doc["mode"].as<const char*>();
  {
    StateLock lock(*gState);
    if (mode == "on") gState->power.manualOn(millis() / 1000);
    else if (mode == "off") gState->power.manualOff();
    else if (mode == "auto") gState->power.cancelOverride();
    else mode.clear();
  }
  if (mode.empty()) {
    sendError(400, "mode must be on, off or auto");
    return;
  }
  gServer.send(204);
}

// Only records the request; the Spotify task applies it (SpotifyService is not thread-safe).
void handleLinkSpotify() {
  if (!authorized()) return;
  std::string body;
  if (!readBody(body)) return;
  JsonDocument doc;
  if (deserializeJson(doc, body) != DeserializationError::Ok || !doc["clientId"].is<const char*>() ||
      !doc["refreshToken"].is<const char*>()) {
    sendError(400, "clientId and refreshToken required");
    return;
  }
  std::string clientId = doc["clientId"].as<const char*>();
  std::string refresh = doc["refreshToken"].as<const char*>();
  if (clientId.empty() || refresh.empty()) {
    sendError(400, "clientId and refreshToken required");
    return;
  }
  {
    StateLock lock(*gState);
    gState->pendingClientId = clientId;
    gState->pendingRefresh = refresh;
    gState->linkPending = true;
    gState->unlinkPending = false;
  }
  wipeSecret(refresh);
  wakeWorker(*gState);
  gServer.send(204);
}

void handleUnlinkSpotify() {
  if (!authorized()) return;
  {
    StateLock lock(*gState);
    gState->linkPending = false;
    wipeSecret(gState->pendingClientId);
    wipeSecret(gState->pendingRefresh);
    gState->unlinkPending = true;
  }
  wakeWorker(*gState);
  gServer.send(204);
}

void handleReset() {
  if (!authorized()) return;
  gServer.send(202);
  gResetPending = true;
  gResetAtMs = millis() + RESET_DELAY_MS;
}

#ifdef DEV_LOG_KEY
// Dev builds only. Streams the log ring in 512-byte chunks (chunked encoding, no heap copy);
// ?clear=1 empties the ring afterwards.
void handleLog() {
  if (!authorized()) return;
  const bool clearAfter = gServer.arg("clear") == "1";
  char chunk[512];
  uint32_t pos = devlog::oldestPos();
  gServer.setContentLength(CONTENT_LENGTH_UNKNOWN);
  gServer.send(200, "text/plain", "");
  for (int i = 0; i < 24; i++) {  // bounded: a chatty log cannot keep the loop here forever
    size_t n = devlog::read(pos, chunk, sizeof chunk);
    if (n == 0) break;
    gServer.sendContent(chunk, n);
  }
  gServer.sendContent("");  // end of the chunked body
  if (clearAfter) devlog::clear();
}
#endif

void handleNotFound() { sendError(404, "not found"); }

}  // namespace

namespace web_api {

void begin(SharedState& state) {
  gState = &state;
  const char* keys[] = {"X-Device-Key"};
  gServer.collectHeaders(keys, 1);
  gServer.on("/info", HTTP_GET, handleInfo);
  gServer.on("/state", HTTP_GET, handleState);
  gServer.on("/cover.raw", HTTP_GET, handleCover);
  gServer.on("/settings", HTTP_GET, handleGetSettings);
  gServer.on("/settings", HTTP_PUT, handlePutSettings);
  gServer.on("/power", HTTP_POST, handlePower);
  gServer.on("/spotify", HTTP_POST, handleLinkSpotify);
  gServer.on("/spotify", HTTP_DELETE, handleUnlinkSpotify);
  gServer.on("/reset", HTTP_POST, handleReset);
#ifdef DEV_LOG_KEY
  gServer.on("/log", HTTP_GET, handleLog);
#endif
  gServer.onNotFound(handleNotFound);
}

void setListening(bool on) {
  if (on && !gListening) {
    gServer.begin();
    if (gServer.listening()) {
      gListening = true;
      gBusyLogged = false;
      Serial.println("api: listening on port 80");
    } else if (!gBusyLogged) {
      gBusyLogged = true;
      Serial.println("api: port 80 busy, will retry");
    }
  } else if (!on) {
    if (gListening) {
      gServer.stop();
      gListening = false;
      Serial.println("api: stopped (setup hotspot has port 80)");
    } else if (gBusyLogged) {
      gServer.stop();  // release the socket of the failed begin()
    }
    gBusyLogged = false;
  }
}

bool listening() { return gListening; }

void loop() {
  if (gListening) gServer.handleClient();
  if (gResetPending && static_cast<int32_t>(millis() - gResetAtMs) >= 0) {
    gResetPending = false;
    prov::factoryReset();
  }
}

}  // namespace web_api
