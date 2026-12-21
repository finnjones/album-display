#pragma once
#include <stdint.h>

#include "../core/ports.h"
#include "config.h"

// HttpTransport over HTTPS. One TLS client exists at a time (each call builds and destroys
// its own), verified against the ESP-IDF certificate bundle; 10 s timeout. Status 0 means
// the request failed before an HTTP status arrived.
//
// HOLD_SPOTIFY_CONNECTION (config.h; on for the check 7 measurement): get() keeps its HTTPS connection open for the
// next get() to the same host. It is closed at the start of postForm() and download() (so there are
// never two connections), after any failure, by closeHeld(), and by closeHeldIfIdle() once
// HELD_IDLE_MS have passed since the last get(). All of these are called from the Spotify task only.
// With the switch off, closeHeld() and closeHeldIfIdle() do nothing.
class HttpsTransport : public HttpTransport {
 public:
  HttpResponse get(const std::string& url, const std::string& bearer) override;
  HttpResponse postForm(const std::string& url, const std::string& form) override;
  bool download(const std::string& url, std::vector<uint8_t>& out, size_t maxBytes) override;

#if HOLD_SPOTIFY_CONNECTION
  static constexpr uint32_t HELD_IDLE_MS = 10000;
  ~HttpsTransport() override;
  void closeHeld();
  void closeHeldIfIdle(uint32_t nowMs);

 private:
  struct Held;               // the kept TLS client and HTTPClient; null while nothing is held
  Held* held_ = nullptr;
  uint32_t lastGetMs_ = 0;   // when the last get() finished

  // An HTTPS get() on the held connection (opened if none is held). reused: the request that
  // produced the result went out on a connection that was already open.
  HttpResponse heldGet(const std::string& url, const std::string& bearer, bool& reused);
#else
  void closeHeld() {}
  void closeHeldIfIdle(uint32_t) {}
#endif
};
