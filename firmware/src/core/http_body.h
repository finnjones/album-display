#pragma once
#include <stddef.h>
#include <stdint.h>

// Reads an HTTP response body in small fixed pieces into one buffer. Pure logic, no Arduino:
// the ESP32 transport adapts its TLS client to BodySource; native tests use a scripted fake.
//
// Why: with the panel's DMA buffers and an open TLS session there is little RAM left on this
// board, so the body must not need a second large temporary buffer (HTTPClient::getString does,
// and silently returns "" when that malloc fails).

class BodySource {
 public:
  // Copies up to n bytes into buf. Returns the count (> 0), 0 when nothing is available yet,
  // or -1 once the connection is closed and nothing is left to read.
  virtual int read(uint8_t* buf, size_t n) = 0;
  virtual uint32_t nowMs() = 0;
  // Called when nothing is available: wait briefly (delay(1) on the device).
  virtual void idle() = 0;
  virtual ~BodySource() = default;
};

enum class BodyStatus {
  Ok,
  TooLarge,   // Content-Length, or the bytes received so far, exceed the cap
  Truncated,  // the connection closed before Content-Length bytes arrived
  Timeout,    // no data for timeoutMs
  NoMemory,   // the buffer could not be allocated or grown
};

constexpr size_t BODY_CHUNK_BYTES = 512;

const char* bodyStatusName(BodyStatus s);

// Content length to read for a response: 0 for statuses that never carry a body (1xx, 204, 304),
// so the reader does not wait for a close that may never come; otherwise contentLength as given
// (-1 when the header was absent).
int32_t expectedBodyLength(int status, int32_t contentLength);

// Reads the body into out (cleared first).
// contentLength >= 0: exactly that many bytes; the buffer is reserved once, before reading, and
// a body larger than cap is refused before anything is allocated. contentLength < 0 (no
// Content-Length header): reads until the source closes, refusing to grow past cap.
// On any status other than Ok, out is emptied and its memory released.
//
// Out is std::string or std::vector<uint8_t> (anything with reserve, size, end, insert, swap).
template <class Out>
BodyStatus readBody(BodySource& src, int32_t contentLength, size_t cap, uint32_t timeoutMs, Out& out) {
  Out().swap(out);
  BodyStatus st = BodyStatus::Ok;
  try {
    if (contentLength >= 0) {
      if ((size_t)contentLength > cap) return BodyStatus::TooLarge;
      out.reserve((size_t)contentLength);
    }
    uint8_t chunk[BODY_CHUNK_BYTES];
    uint32_t lastData = src.nowMs();
    while (contentLength < 0 || out.size() < (size_t)contentLength) {
      size_t want = sizeof(chunk);
      if (contentLength >= 0 && (size_t)contentLength - out.size() < want) want = (size_t)contentLength - out.size();
      int n = src.read(chunk, want);
      if (n > 0) {
        if ((size_t)n > want) n = (int)want;  // defensive: never trust a source to honour n
        if (out.size() + (size_t)n > cap) {
          st = BodyStatus::TooLarge;
          break;
        }
        out.insert(out.end(), chunk, chunk + n);
        lastData = src.nowMs();
      } else if (n < 0) {
        if (contentLength >= 0) st = BodyStatus::Truncated;
        break;  // unknown length: closing ends the body
      } else if (src.nowMs() - lastData >= timeoutMs) {
        st = BodyStatus::Timeout;
        break;
      } else {
        src.idle();
      }
    }
  } catch (...) {  // only allocation can throw here (bad_alloc / length_error)
    st = BodyStatus::NoMemory;
  }
  if (st != BodyStatus::Ok) Out().swap(out);
  return st;
}
