#include "https_transport.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <esp_heap_caps.h>

#include <memory>
#include <utility>
#include "hw/dev_log.h"
#include "hw/ota.h"
#include "hw/sys_stats.h"
#include "hw/wifi_link.h"

#include "core/cover_url.h"
#include "core/http_body.h"
#include "core/wifi_signal.h"

// Memory rules (no PSRAM; the TLS session alone takes ~45 KB of 8-bit heap while open):
// - no large allocation while TLS is open: the body is read in BODY_CHUNK_BYTES pieces from a
//   stack buffer into one buffer reserved once to Content-Length (never HTTPClient::getString);
// - the TLS session is closed before the body is returned (so before it is parsed or copied),
//   and the body is moved, not copied, into the result;
// - any failure to get the whole body is a transport failure (status 0 / false), never "".
// One summary line per request logs 8-bit heap before, while open and after close. It never
// logs the URL query, headers (Authorization) or any body.

namespace {

constexpr size_t kMaxBodyBytes = 16384;  // API replies are ~2.6 KB; refuse anything absurd

struct Heap8 {
  uint32_t free, largest;
};

Heap8 heap8() {
  return {(uint32_t)heap_caps_get_free_size(MALLOC_CAP_8BIT),
          (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)};
}

// The URL path without scheme, host or query: enough to tell requests apart in the log.
String logPath(const std::string& url) {
  size_t start = url.find("://");
  start = url.find('/', start == std::string::npos ? 0 : start + 3);
  if (start == std::string::npos) return "/";
  size_t end = url.find('?', start);
  std::string p = url.substr(start, (end == std::string::npos ? url.size() : end) - start);
  if (p.size() > 48) p = p.substr(0, 45) + "...";
  return p.c_str();
}

class TlsBodySource : public BodySource {
 public:
  explicit TlsBodySource(NetworkClient& c) : c_(c) {}
  int read(uint8_t* buf, size_t n) override {
    int avail = c_.available();
    if (avail > 0) {
      int got = c_.read(buf, n < (size_t)avail ? n : (size_t)avail);
      return got > 0 ? got : 0;  // a failed read closes the client; the next call reports -1
    }
    return c_.connected() ? 0 : -1;
  }
  uint32_t nowMs() override { return millis(); }
  void idle() override { delay(1); }

 private:
  NetworkClient& c_;
};

enum class Method { Get, PostForm };

struct Exchange {
  int status = 0;          // HTTP status, or 0 for any transport failure
  uint32_t retryAfterS = 0;
};

// Only "http://" URLs get the plain client; everything else (https://, anything unexpected) goes
// through TLS, so a malformed URL can never fall into the unverified path by accident.
bool isPlainHttp(const std::string& url) { return url.compare(0, 7, "http://") == 0; }

// One HTTPS request on its own TLS client (or, for an "http://" URL, a plain client). The bundle check is what makes the connection
// verified: useBuiltinCACertBundle() attaches esp_crt_bundle_attach, so mbedTLS validates the
// server chain against the ESP-IDF root store (and the hostname). No setInsecure anywhere.
//
// requireOk: only a 200 body is read (download); other statuses fail without reading.
template <class Out>
Exchange exchange(Method method, const std::string& url, const std::string& extra, size_t cap, bool requireOk,
                  Out& body) {
  Exchange ex;
  // Plain HTTP is for the one URL the cover path derives from an i.scdn.co https URL, and only as
  // a bare GET: any other http:// URL, and any request carrying a body or Authorization header,
  // fails here without a connection being opened.
  if (isPlainHttp(url) && !(method == Method::Get && extra.empty() && plainFetchAllowed(url))) {
    Serial.printf("http: refused %s (plain HTTP is only for i.scdn.co covers)\n", logPath(url).c_str());
    return ex;
  }
  // Read once: a signal change mid-request must not mix two limits.
  const uint32_t limitMs = transportLimitMs(wifi_link::band());
  const uint32_t t0 = millis();
#ifdef DEV_LOG_KEY
  uint32_t tOpen = t0;
#endif
  const bool plain = isPlainHttp(url);
  const char* scheme = plain ? "http" : "https";
  DEV_LOGF("%s: %s %s start\n", scheme, method == Method::Get ? "GET" : "POST", logPath(url).c_str());
  const Heap8 pre = heap8();
  // Low-water mark of 8-bit free heap over this request, handshake included (the handshake peak
  // is not visible in the point samples below). Sum of per-region minimums, so approximate.
  const bool watching = heap_caps_monitor_local_minimum_free_size_start() == ESP_OK;
  Heap8 open = {0, 0}, full = {0, 0};
  int code = 0;
  int32_t clen = -1;
  const char* failure = nullptr;
  String errText;
  bool ran = false;  // the request was sent (not refused, begin() worked)

  {
    // One client only, never both: the plain one holds no TLS state.
    std::unique_ptr<NetworkClient> client;
    if (plain) {
      client.reset(new NetworkClient());
    } else {
      NetworkClientSecure* secure = new NetworkClientSecure();
      client.reset(secure);
      secure->useBuiltinCACertBundle();
      secure->setHandshakeTimeout(limitMs / 1000);  // seconds; framework default is 120 s
    }
    NetworkClient& tls = *client;
    HTTPClient http;
    tls.setTimeout(limitMs);                    // milliseconds (Stream::setTimeout)
    http.setTimeout(limitMs);
    http.setConnectTimeout(limitMs);
    http.useHTTP10(true);  // no chunked encoding: the body is plain bytes
    http.setReuse(false);
    const char* headers[] = {"Retry-After"};
    http.collectHeaders(headers, 1);

    if (!http.begin(tls, url.c_str())) {
      failure = "bad url";
    } else {
      ran = true;
      if (method == Method::Get) {
        if (!extra.empty()) http.addHeader("Authorization", String("Bearer ") + extra.c_str());
        code = http.GET();
      } else {
        http.addHeader("Content-Type", "application/x-www-form-urlencoded");
        code = http.POST((uint8_t*)extra.data(), extra.size());
      }
      open = heap8();  // response headers parsed, TLS session open
#ifdef DEV_LOG_KEY
      tOpen = millis();
#endif

      if (code <= 0) {  // negative HTTPClient codes are transport errors
        errText = HTTPClient::errorToString(code);
        failure = errText.c_str();
      } else if (requireOk && code != 200) {
        failure = "not 200";
      } else {
        clen = expectedBodyLength(code, http.getSize());  // -1: no Content-Length, read to close
        if (http.hasHeader("Retry-After")) ex.retryAfterS = (uint32_t)http.header("Retry-After").toInt();
        TlsBodySource src(tls);
        BodyStatus bs = readBody(src, clen, cap, limitMs, body);
        full = heap8();  // body held, TLS still open: the low point of the request
        if (bs != BodyStatus::Ok) failure = bodyStatusName(bs);
      }
    }
    http.end();
    tls.stop();  // frees the mbedTLS session even if the peer already closed
  }

  const Heap8 closed = heap8();
  long minFree = -1;
  if (watching) {
    minFree = (long)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
    heap_caps_monitor_local_minimum_free_size_stop();
    sys_stats::noteHeapLow((uint32_t)minFree);
  }
  if (ran) wifi_link::noteOutbound(code > 0);
  if (!failure) ex.status = code;
  DEV_LOGF("%s: connect%s+headers %u ms, status %d, body %u ms\n", scheme, plain ? "" : "+TLS", (unsigned)(tOpen - t0), code,
           (unsigned)(millis() - tOpen));
  // stack = this task's lowest free stack so far, in bytes (sizing aid for a separate Spotify task).
  Serial.printf("%s: %s %s -> %d%s%s, %d B, %u ms | heap8 free/largest pre %u/%u open %u/%u body %u/%u "
                "closed %u/%u min %ld | stack %u\n",
                scheme, method == Method::Get ? "GET" : "POST", logPath(url).c_str(), code, failure ? " FAIL " : "",
                failure ? failure : "", (int)body.size(), (unsigned)(millis() - t0), (unsigned)pre.free,
                (unsigned)pre.largest, (unsigned)open.free, (unsigned)open.largest, (unsigned)full.free,
                (unsigned)full.largest, (unsigned)closed.free, (unsigned)closed.largest, minFree,
                (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  if (failure) Out().swap(body);
  return ex;
}

}  // namespace

HttpResponse HttpsTransport::get(const std::string& url, const std::string& bearer) {
  if (ota::uploading()) return HttpResponse{0, std::string(), 0};  // OTA upload: open no TLS
  std::string body;
  Exchange ex = exchange(Method::Get, url, bearer, kMaxBodyBytes, false, body);
  sys_stats::countPoll(ex.status != 0, false);
  return HttpResponse{ex.status, std::move(body), ex.status ? ex.retryAfterS : 0};
}

HttpResponse HttpsTransport::postForm(const std::string& url, const std::string& form) {
  if (ota::uploading()) return HttpResponse{0, std::string(), 0};
  std::string body;
  Exchange ex = exchange(Method::PostForm, url, form, kMaxBodyBytes, false, body);
  return HttpResponse{ex.status, std::move(body), ex.status ? ex.retryAfterS : 0};
}

bool HttpsTransport::download(const std::string& url, std::vector<uint8_t>& out, size_t maxBytes) {
  if (ota::uploading()) return false;
  Exchange ex = exchange(Method::Get, url, std::string(), maxBytes, true, out);
  return ex.status == 200;
}
