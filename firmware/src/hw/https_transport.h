#pragma once
#include "../core/ports.h"

// HttpTransport over HTTPS. One TLS client exists at a time (each call builds and destroys
// its own), verified against the ESP-IDF certificate bundle; 10 s timeout. Status 0 means
// the request failed before an HTTP status arrived.
class HttpsTransport : public HttpTransport {
 public:
  HttpResponse get(const std::string& url, const std::string& bearer) override;
  HttpResponse postForm(const std::string& url, const std::string& form) override;
  bool download(const std::string& url, std::vector<uint8_t>& out, size_t maxBytes) override;
};
