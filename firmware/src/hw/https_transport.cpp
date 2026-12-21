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
#if HOLD_SPOTIFY_CONNECTION
#include "core/http_framing.h"
#endif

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

// Retry-After in seconds; 0 for a date, a negative number or anything else unusable (the caller's default
// applies then).
uint32_t retryAfterSeconds(const String& v) {
  const long s = v.toInt();
  return s > 0 ? (uint32_t)s : 0;
}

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
  bool keep429 = false;  // a 429 whose body could not be read whole: still a 429 (its Retry-After counts)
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
        if (http.hasHeader("Retry-After")) ex.retryAfterS = retryAfterSeconds(http.header("Retry-After"));
        TlsBodySource src(tls);
        BodyStatus bs = readBody(src, clen, cap, limitMs, body);
        full = heap8();  // body held, TLS still open: the low point of the request
        if (bs != BodyStatus::Ok) {
          failure = bodyStatusName(bs);
          keep429 = code == 429;
        }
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
  if (!failure || keep429) ex.status = code;  // a cut-short 429 arrives with an empty body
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

#if HOLD_SPOTIFY_CONNECTION
// The held connection (HOLD_SPOTIFY_CONNECTION). HTTP/1.1 with keep-alive, so a reply may be
// chunked: the body is framed by core/http_framing and read from the raw stream with readBody, under
// the same cap and limits as above. Unlike the rule above, the TLS session stays open while the body
// is parsed and until the connection is closed: that held heap is what this switch costs, and the
// "heap8" figures below are what it is measured by. The objects exist only while a connection is
// held: closing it frees them, so a closed connection costs no heap.

struct HttpsTransport::Held {
  NetworkClientSecure tls;  // declared before http: http's destructor stops it, so it must outlive http
  HTTPClient http;
  std::string origin;       // "https://host[:port]" the connection is open to
};

namespace {

std::string originOf(const std::string& url) {
  size_t start = url.find("://");
  return url.substr(0, url.find('/', start == std::string::npos ? 0 : start + 3));
}

}  // namespace

HttpsTransport::~HttpsTransport() { closeHeld(); }

void HttpsTransport::closeHeld() {
  if (!held_) return;
  held_->tls.stop();  // frees the mbedTLS session
  delete held_;
  held_ = nullptr;
  const Heap8 h = heap8();
  Serial.printf("https: held connection closed | heap8 free/largest %u/%u\n", (unsigned)h.free, (unsigned)h.largest);
}

void HttpsTransport::closeHeldIfIdle(uint32_t nowMs) {
  if (held_ && nowMs - lastGetMs_ >= HELD_IDLE_MS) closeHeld();
}

HttpResponse HttpsTransport::heldGet(const std::string& url, const std::string& bearer, bool& reused) {
  const std::string origin = originOf(url);
  // A connection to another host, or one the server has visibly closed, is not reused.
  if (held_ && (held_->origin != origin || !held_->tls.connected())) closeHeld();
  // Read once: a signal change mid-request must not mix two limits.
  const uint32_t limitMs = transportLimitMs(wifi_link::band());
  std::string body;
  uint32_t retryAfterS = 0;
  int status = 0;

  // A held connection the server dropped silently looks open until the request fails on it: then
  // the request is repeated once on a new connection, and the first failure is not reported.
  for (int attempt = 0; attempt < 2; ++attempt) {
    reused = held_ != nullptr;
    if (!held_) {
      held_ = new Held();
      held_->origin = origin;
      held_->tls.useBuiltinCACertBundle();
      held_->http.setReuse(true);  // HTTP/1.1 keep-alive (useHTTP10 is left false)
      const char* headers[] = {"Retry-After", "Transfer-Encoding"};
      held_->http.collectHeaders(headers, 2);
    }
    NetworkClientSecure& tls = held_->tls;
    HTTPClient& http = held_->http;
    tls.setHandshakeTimeout(limitMs / 1000);  // seconds; framework default is 120 s
    tls.setTimeout(limitMs);                  // milliseconds (Stream::setTimeout)
    http.setTimeout(limitMs);
    http.setConnectTimeout(limitMs);

    const uint32_t t0 = millis();
    const Heap8 pre = heap8();
    const bool watching = heap_caps_monitor_local_minimum_free_size_start() == ESP_OK;
    Heap8 open = {0, 0}, full = {0, 0};
    int code = 0;
    Framing framing = Framing::None;
    const char* failure = nullptr;
    bool keep429 = false;  // a 429 whose body could not be read whole: still a 429 (its Retry-After counts)
    String errText;
    bool ran = false;  // the request was sent (begin() worked)
    retryAfterS = 0;

    if (!http.begin(tls, url.c_str())) {
      failure = "bad url";
    } else {
      ran = true;
      if (!bearer.empty()) http.addHeader("Authorization", String("Bearer ") + bearer.c_str());
      code = http.GET();
      open = heap8();
      if (code <= 0) {  // negative HTTPClient codes are transport errors
        errText = HTTPClient::errorToString(code);
        failure = errText.c_str();
      } else {
        if (http.hasHeader("Retry-After")) retryAfterS = retryAfterSeconds(http.header("Retry-After"));
        const int32_t clen = http.getSize();  // -1: no Content-Length
        framing = framingFor(code, clen, transferIsChunked(http.header("Transfer-Encoding").c_str()));
        TlsBodySource src(tls);
        BodyStatus bs = BodyStatus::Ok;
        if (framing == Framing::Length) {
          bs = readBody(src, clen, kMaxBodyBytes, limitMs, body);
        } else if (framing == Framing::Chunked) {
          ChunkedSource chunked(src);
          bs = readBody(chunked, -1, kMaxBodyBytes, limitMs, body);
          if (bs == BodyStatus::Ok && !chunked.complete()) failure = chunked.malformed() ? "bad chunking" : "chunks cut short";
        } else if (framing == Framing::ToClose) {
          bs = readBody(src, -1, kMaxBodyBytes, limitMs, body);
        }
        full = heap8();
        if (bs != BodyStatus::Ok) failure = bodyStatusName(bs);
        if (failure && code == 429) keep429 = true;
      }
    }
    http.end();  // leaves the connection open only if both sides kept it alive
    // Kept only after a whole reply whose end was framed; a ToClose body ends with the connection.
    if (failure || framing == Framing::ToClose || !tls.connected()) closeHeld();

    long minFree = -1;
    if (watching) {
      minFree = (long)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
      heap_caps_monitor_local_minimum_free_size_stop();
      sys_stats::noteHeapLow((uint32_t)minFree);
    }
    if (ran && code <= 0 && reused && attempt == 0) {
      Serial.printf("https: GET %s on the held connection -> %d %s; once more on a new one\n", logPath(url).c_str(),
                    code, failure);
      continue;  // not reported, not counted, not passed to wifi_link
    }
    if (ran) wifi_link::noteOutbound(code > 0);
    if (!failure || keep429) status = code;  // a cut-short 429 arrives with an empty body
    const Heap8 after = heap8();
    Serial.printf("https: GET %s -> %d%s%s, %d B, %u ms, %s connection%s | heap8 free/largest pre %u/%u open %u/%u "
                  "body %u/%u after %u/%u min %ld | stack %u\n",
                  logPath(url).c_str(), code, failure ? " FAIL " : "", failure ? failure : "", (int)body.size(),
                  (unsigned)(millis() - t0), reused ? "reused" : "new", held_ ? ", held" : "", (unsigned)pre.free,
                  (unsigned)pre.largest, (unsigned)open.free, (unsigned)open.largest, (unsigned)full.free,
                  (unsigned)full.largest, (unsigned)after.free, (unsigned)after.largest, minFree,
                  (unsigned)uxTaskGetStackHighWaterMark(nullptr));
    if (failure) std::string().swap(body);
    break;
  }
  lastGetMs_ = millis();
  return HttpResponse{status, std::move(body), status ? retryAfterS : 0};
}
#endif  // HOLD_SPOTIFY_CONNECTION

HttpResponse HttpsTransport::get(const std::string& url, const std::string& bearer) {
  if (ota::uploading()) return HttpResponse{0, std::string(), 0};  // OTA upload: open no TLS
#if HOLD_SPOTIFY_CONNECTION
  if (!isPlainHttp(url)) {
    bool reused = false;
    HttpResponse r = heldGet(url, bearer, reused);
    sys_stats::countPoll(r.status != 0, reused);
    return r;
  }
  closeHeld();  // a plain-HTTP request opens its own connection: never two at once
#endif
  std::string body;
  Exchange ex = exchange(Method::Get, url, bearer, kMaxBodyBytes, false, body);
  sys_stats::countPoll(ex.status != 0, false);
  return HttpResponse{ex.status, std::move(body), ex.status ? ex.retryAfterS : 0};
}

HttpResponse HttpsTransport::postForm(const std::string& url, const std::string& form) {
#if HOLD_SPOTIFY_CONNECTION
  closeHeld();  // never two connections at once
#endif
  if (ota::uploading()) return HttpResponse{0, std::string(), 0};
  std::string body;
  Exchange ex = exchange(Method::PostForm, url, form, kMaxBodyBytes, false, body);
  return HttpResponse{ex.status, std::move(body), ex.status ? ex.retryAfterS : 0};
}

bool HttpsTransport::download(const std::string& url, std::vector<uint8_t>& out, size_t maxBytes) {
#if HOLD_SPOTIFY_CONNECTION
  closeHeld();  // never two connections at once
#endif
  if (ota::uploading()) return false;
  Exchange ex = exchange(Method::Get, url, std::string(), maxBytes, true, out);
  return ex.status == 200;
}
