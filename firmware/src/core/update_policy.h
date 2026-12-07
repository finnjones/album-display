#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>

// Rules for POST /update (pure logic; the web handler and flash writer act on it).
namespace update_policy {

constexpr size_t SIG_LEN = 64;       // raw ECDSA P-256 signature, r||s
constexpr uint32_t STALL_MS = 15000; // no body bytes for this long ends the update

struct Request {
  bool keyOk;
  bool hasLength;
  uint32_t contentLength;
  std::string signatureB64;
  bool hotspotUp;
  bool updateRunning;
};

// status 0 = accept (reason ""); otherwise an HTTP status and a machine-readable reason.
struct Verdict {
  int status;
  const char* reason;
};

// First failing check wins: key, busy, request shape, size.
Verdict admit(const Request& r, uint32_t slotBytes);

// Standard base64 with padding of exactly SIG_LEN bytes. False on anything else.
bool decodeSignature(const std::string& b64, uint8_t out[SIG_LEN]);

enum class Finish { Ok, SizeMismatch, BadSignature, WriteFailed, Timeout };
Verdict verdict(Finish f);

// True once STALL_MS have passed since lastByteMs; safe across the 32-bit wrap.
bool stalled(uint32_t lastByteMs, uint32_t nowMs);

// A Content-Length header value: digits only, fits in uint32_t. False on anything else (out is
// then unspecified). The web server's own parser reads a signed int and accepts junk, so the
// display parses the header itself.
bool parseContentLength(const std::string& value, uint32_t& out);

// 0..100, clamped; total 0 gives 0.
int percent(uint32_t done, uint32_t total);

}  // namespace update_policy
