#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

// Interfaces core logic uses to reach the outside world. Task 7 implements them over
// HTTPS and NVS on the ESP32; native tests use fakes.

struct HttpResponse {
  int status;            // 0 when the request failed before an HTTP status arrived
  std::string body;
  uint32_t retryAfterS;  // Retry-After header, 0 if absent
};

class HttpTransport {
 public:
  virtual HttpResponse get(const std::string& url, const std::string& bearer) = 0;
  virtual HttpResponse postForm(const std::string& url, const std::string& form) = 0;
  virtual bool download(const std::string& url, std::vector<uint8_t>& out, size_t maxBytes) = 0;
  virtual ~HttpTransport() = default;
};

class KeyValueStore {
 public:
  virtual bool getString(const char* key, std::string& out) = 0;
  virtual bool putString(const char* key, const std::string& v) = 0;
  virtual bool remove(const char* key) = 0;
  virtual ~KeyValueStore() = default;
};
