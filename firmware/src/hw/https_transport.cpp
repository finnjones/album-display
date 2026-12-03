#include "https_transport.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <NetworkClientSecure.h>

namespace {

constexpr uint32_t kTimeoutMs = 10000;

// Opens the request on `http` over `tls`. The bundle check is what makes the connection
// verified: useBuiltinCACertBundle() attaches esp_crt_bundle_attach, so mbedTLS validates the
// server chain against the ESP-IDF root store (and the hostname). No setInsecure anywhere.
bool openRequest(HTTPClient& http, NetworkClientSecure& tls, const std::string& url) {
  tls.useBuiltinCACertBundle();
  tls.setTimeout(kTimeoutMs / 1000);  // seconds
  http.setTimeout(kTimeoutMs);
  http.setConnectTimeout(kTimeoutMs);
  http.useHTTP10(true);  // no chunked encoding: body is plain bytes until close
  http.setReuse(false);
  const char* headers[] = {"Retry-After"};
  http.collectHeaders(headers, 1);
  return http.begin(tls, url.c_str());
}

HttpResponse finish(HTTPClient& http, int code) {
  HttpResponse r{0, "", 0};
  if (code <= 0) return r;  // negative HTTPClient codes are transport errors
  r.status = code;
  if (http.hasHeader("Retry-After")) r.retryAfterS = (uint32_t)http.header("Retry-After").toInt();
  r.body = http.getString().c_str();
  return r;
}

}  // namespace

HttpResponse HttpsTransport::get(const std::string& url, const std::string& bearer) {
  NetworkClientSecure tls;
  HTTPClient http;
  if (!openRequest(http, tls, url)) return {0, "", 0};
  if (!bearer.empty()) http.addHeader("Authorization", (String("Bearer ") + bearer.c_str()));
  HttpResponse r = finish(http, http.GET());
  http.end();
  return r;
}

HttpResponse HttpsTransport::postForm(const std::string& url, const std::string& form) {
  NetworkClientSecure tls;
  HTTPClient http;
  if (!openRequest(http, tls, url)) return {0, "", 0};
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  HttpResponse r = finish(http, http.POST((uint8_t*)form.data(), form.size()));
  http.end();
  return r;
}

bool HttpsTransport::download(const std::string& url, std::vector<uint8_t>& out, size_t maxBytes) {
  out.clear();
  NetworkClientSecure tls;
  HTTPClient http;
  if (!openRequest(http, tls, url)) return false;
  int code = http.GET();
  if (code != 200) {
    http.end();
    return false;
  }
  int len = http.getSize();  // -1 when unknown
  if (len > 0 && (size_t)len > maxBytes) {
    http.end();
    return false;
  }
  if (len > 0) out.reserve((size_t)len);

  WiFiClient* stream = http.getStreamPtr();
  uint8_t buf[1024];
  uint32_t lastData = millis();
  bool ok = true;
  while (http.connected() || stream->available()) {
    int avail = stream->available();
    if (avail > 0) {
      int n = stream->readBytes(buf, avail < (int)sizeof(buf) ? avail : (int)sizeof(buf));
      if (n <= 0) continue;
      if (out.size() + (size_t)n > maxBytes) {
        ok = false;
        break;
      }
      out.insert(out.end(), buf, buf + n);
      lastData = millis();
    } else {
      if (millis() - lastData > kTimeoutMs) {
        ok = false;
        break;
      }
      delay(1);
    }
  }
  http.end();
  if (ok && len > 0 && out.size() != (size_t)len) ok = false;  // truncated
  if (!ok) out.clear();
  return ok;
}
