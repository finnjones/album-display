#include "hw/web_api.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WebServer.h>
#include <esp_system.h>
#include <esp_timer.h>

#include <string>

#include "config.h"
#include "core/api_json.h"
#include "core/image.h"
#include "core/schedule.h"
#include "core/update_policy.h"
#include "hw/cover_store.h"
#include "hw/dev_log.h"
#include "hw/nvs_store.h"
#include "hw/ota.h"
#include "hw/panel.h"
#include "hw/provisioning.h"
#include "hw/setup_show_hw.h"
#include "hw/sys_stats.h"
#include "hw/update_receiver.h"
#include "hw/wallclock.h"
#include "hw/wifi_link.h"

namespace {

constexpr size_t MAX_BODY_BYTES = 2048;
constexpr uint32_t RESET_DELAY_MS = 500;
constexpr uint32_t RESTART_DELAY_MS = 500;  // after the 200 of a committed update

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
bool gRestartPending = false;  // an update committed; the display restarts shortly
uint32_t gRestartAtMs = 0;

// One POST /update, from the raw handler (headers, then body chunks) to the completion handler.
// Lives only inside one handleClient() call; web_api::loop() clears it afterwards.
struct UpdateRequest {
  bool seen = false;      // the raw handler ran for this request
  bool accepted = false;  // update_receiver::begin() succeeded
  update_policy::Verdict verdict{0, ""};  // why it was refused (when !accepted)
  uint32_t total = 0;     // announced size
  uint32_t received = 0;
  int lastPct = 0;
  uint32_t lastByteMs = 0;
};
UpdateRequest gUpd;

void sendError(int code, const char* reason) {
  JsonDocument doc;
  doc["error"] = reason;
  std::string out;
  serializeJson(doc, out);
  gServer.send(code, "application/json", out.c_str());
  wifi_link::noteServed();
}

void sendJson(int code, const std::string& body) {
  gServer.send(code, "application/json", body.c_str());
  wifi_link::noteServed();
}

void sendEmpty(int code) {
  gServer.send(code);
  wifi_link::noteServed();
}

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
  sendJson(200, infoToJson(prov::deviceName(), true, wifi_link::rssiForInfo()));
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
    ds.limit = gState->limit;
    ds.nextChangeMinute = -1;
    if (clock.synced && gState->settings.schedule.enabled) {
      uint16_t m = nextChangeMinute(gState->settings.schedule, clock.weekday, clock.minuteOfDay);
      if (m != NO_SCHEDULED_CHANGE) ds.nextChangeMinute = static_cast<int16_t>(m);
    }
  }
  ds.wifi = wifi_link::readout();  // its own lock, not taken under StateLock
  ds.uptimeS = static_cast<uint32_t>(esp_timer_get_time() / 1000000);  // 64-bit: millis() wraps at 49.7 days
  ds.lastReset = sys_stats::lastResetName();
  ds.heap = sys_stats::heap();
  ds.poll = sys_stats::poll();
  sendJson(200, stateToJson(ds));
}

void handleWifiHistory() {
  if (!authorized()) return;
  sendJson(200, wifi_link::historyJson());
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
  if (ok) wifi_link::noteServed();
  else sendError(404, "no cover");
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
  sendEmpty(204);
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
  setup_show_hw::onPowerCommand();  // no StateLock held here
  sendEmpty(204);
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
  sendEmpty(204);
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
  sendEmpty(204);
}

void handleReset() {
  if (!authorized()) return;
  sendEmpty(202);
  gResetPending = true;
  gResetAtMs = millis() + RESET_DELAY_MS;
}

// Ends a failed or abandoned update: frees the receiver and lets Spotify polling and the normal
// tick (which repaints the panel) carry on.
void endFailedUpdate() {
  update_receiver::abort();
  ota::setUploading(false);
}

// First call of a POST /update, with the headers in: decide, and if accepted open the spare slot.
void startUpdate() {
  gUpd = UpdateRequest();
  gUpd.seen = true;

  update_policy::Request rq;
  const String key = gServer.header("X-Device-Key");
  rq.keyOk = keyMatches(std::string_view(key.c_str(), key.length()), prov::deviceKey());
  const String len = gServer.header("Content-Length");
  rq.contentLength = 0;
  rq.hasLength = update_policy::parseContentLength(std::string(len.c_str(), len.length()), rq.contentLength);
  const String sig = gServer.header("X-Update-Signature");  // the server has already trimmed it
  rq.signatureB64.assign(sig.c_str(), sig.length());
  rq.hotspotUp = prov::hotspotUp();
  rq.updateRunning = update_receiver::active() || gRestartPending;

  update_policy::Verdict v = update_policy::admit(rq, update_receiver::slotBytes());
  uint8_t sigBytes[update_policy::SIG_LEN];
  if (v.status == 0 && !update_policy::decodeSignature(rq.signatureB64, sigBytes)) v = {400, "bad_request"};
  if (v.status == 0) v = update_receiver::begin(rq.contentLength, sigBytes);
  if (v.status != 0) {
    gUpd.verdict = v;  // the body that follows is read and dropped
    Serial.printf("update: refused (%d %s)\n", v.status, v.reason);
    return;
  }

  gUpd.accepted = true;
  gUpd.total = rq.contentLength;
  gUpd.lastByteMs = millis();
  // The body loop waits this long for each byte (Stream::setTimeout, milliseconds); handleClient()
  // sets it back to 5 s for the next request. Flash erases can stall Wi-Fi for seconds.
  gServer.client().setTimeout(update_policy::STALL_MS);
  ota::setUploading(true);
  setup_show_hw::onUpdateStarted();  // ends the show (may blank its frame) before the progress bar is drawn
  panel::showUpdateProgress(0);
  Serial.printf("update: receiving %u bytes\n", (unsigned)gUpd.total);
}

void onUpdateChunk(const uint8_t* data, size_t n) {
  gUpd.lastByteMs = millis();
  gUpd.received += static_cast<uint32_t>(n);
  update_receiver::write(data, n);  // a failure is remembered by the receiver; finish() reports it
  const int pct = update_policy::percent(gUpd.received, gUpd.total);
  if (pct != gUpd.lastPct) {
    gUpd.lastPct = pct;
    panel::showUpdateProgress(pct);
  }
}

// Called by the server for the body of POST /update, in pieces (see WebServer Parsing.cpp).
void handleUpdateRaw() {
  if (!gServer.hasRaw()) return;  // a multipart body arrives as an upload instead: not ours
  const HTTPRaw& raw = gServer.raw();
  switch (raw.status) {
    case RAW_START: startUpdate(); break;
    case RAW_WRITE:
      if (gUpd.accepted) onUpdateChunk(raw.buf, raw.currentSize);
      break;
    case RAW_END: break;
    case RAW_ABORTED:  // the client stopped sending for 5 s or went away; no response is possible
      if (gUpd.accepted) {
        Serial.println("update: body cut short, aborted");
        endFailedUpdate();
      }
      gUpd = UpdateRequest();
      break;
  }
}

// After the whole body has been read.
void handleUpdate() {
  const UpdateRequest req = gUpd;
  gUpd = UpdateRequest();
  if (!req.seen) {  // no raw body reached us (e.g. a multipart request)
    if (!authorized()) return;
    sendError(400, "bad_request");
    return;
  }
  if (!req.accepted) {
    sendError(req.verdict.status, req.verdict.reason);
    return;
  }
  const update_policy::Verdict v = update_receiver::finish();
  if (v.status == 200) {  // committed: Spotify stays paused until the restart
    sendJson(200, "{\"ok\":true,\"build\":" + std::to_string(FIRMWARE_BUILD) + "}");
    gRestartPending = true;
    gRestartAtMs = millis() + RESTART_DELAY_MS;
    Serial.println("update: committed, restarting");
    return;
  }
  Serial.printf("update: failed (%d %s)\n", v.status, v.reason);
  endFailedUpdate();
  sendError(v.status, v.reason);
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
  wifi_link::noteServed();
  if (clearAfter) devlog::clear();
}

// Dev builds only. Plays the setup show with scripted events on a display that is already set up.
// ?fail=1 plays the failed-join run. 204 started, 409 busy.
void handleDevShow() {
  if (!authorized()) return;
  if (!setup_show_hw::startReplay(gServer.arg("fail") == "1")) {
    sendError(409, "busy");
    return;
  }
  sendEmpty(204);
}
#endif

void handleNotFound() { sendError(404, "not found"); }

}  // namespace

namespace web_api {

void begin(SharedState& state) {
  gState = &state;
  const char* keys[] = {"X-Device-Key", "X-Update-Signature", "Content-Length"};
  gServer.collectHeaders(keys, 3);
  gServer.on("/info", HTTP_GET, handleInfo);
  gServer.on("/state", HTTP_GET, handleState);
  gServer.on("/wifi/history", HTTP_GET, handleWifiHistory);
  gServer.on("/cover.raw", HTTP_GET, handleCover);
  gServer.on("/settings", HTTP_GET, handleGetSettings);
  gServer.on("/settings", HTTP_PUT, handlePutSettings);
  gServer.on("/power", HTTP_POST, handlePower);
  gServer.on("/spotify", HTTP_POST, handleLinkSpotify);
  gServer.on("/spotify", HTTP_DELETE, handleUnlinkSpotify);
  gServer.on("/reset", HTTP_POST, handleReset);
  gServer.on("/update", HTTP_POST, handleUpdate, handleUpdateRaw);
#ifdef DEV_LOG_KEY
  gServer.on("/log", HTTP_GET, handleLog);
  gServer.on("/dev/show", HTTP_POST, handleDevShow);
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
  if (gListening) {
    gServer.handleClient();
    // handleClient() reads a whole request, body included, before it returns, so an update still
    // open here was abandoned (it never reached finish()): close it, whatever the reason.
    if (update_receiver::active()) {
      Serial.println(update_policy::stalled(gUpd.lastByteMs, millis()) ? "update: stalled, aborted"
                                                                       : "update: abandoned, aborted");
      endFailedUpdate();
    }
    gUpd = UpdateRequest();
  }
  if (gResetPending && static_cast<int32_t>(millis() - gResetAtMs) >= 0) {
    gResetPending = false;
    prov::factoryReset();
  }
  if (gRestartPending && static_cast<int32_t>(millis() - gRestartAtMs) >= 0) {
    gRestartPending = false;
    Serial.println("update: restarting into the new image");
    Serial.flush();
    esp_restart();
  }
}

}  // namespace web_api
