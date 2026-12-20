#pragma once
#include <stddef.h>
#include <stdint.h>

#include <string>

#include "core/http_body.h"

// How an HTTP/1.1 reply on a kept-open connection marks the end of its body, and a decoder for the
// chunked form. Pure logic, no Arduino. Used only when the Spotify connection is held between polls
// (HOLD_SPOTIFY_CONNECTION); the one-request-per-connection path asks for HTTP/1.0 and never sees
// a chunked body.

enum class Framing : uint8_t {
  None,     // no body: 1xx, 204, 304, or Content-Length 0
  Length,   // exactly Content-Length bytes
  Chunked,  // Transfer-Encoding: chunked (wins over a Content-Length)
  ToClose,  // neither given: the body runs until the server closes
};

// True when the last transfer coding in a Transfer-Encoding value is "chunked" (any case).
bool transferIsChunked(const std::string& transferEncodingValue);

// contentLength: -1 when the header was absent.
Framing framingFor(int status, int32_t contentLength, bool chunked);

// Decodes a chunked body read from inner (RFC 9112 section 7.1): sizes in hex of any case, chunk
// extensions and trailer fields are skipped. Bytes after the final CRLF are never read, so the
// connection stays aligned on the next reply.
// Bounded against a broken or hostile server: one read() handles at most kFramingBytesPerRead
// framing bytes before it returns, so the caller's time limit is checked, and a size line
// (digits and extension) or trailer line longer than kMaxLineBytes makes the body malformed.
class ChunkedSource : public BodySource {
 public:
  static constexpr size_t kFramingBytesPerRead = 64;
  static constexpr uint16_t kMaxLineBytes = 256;  // before the line's CR

  explicit ChunkedSource(BodySource& inner);
  // Decoded bytes (> 0); 0 when nothing is available yet, or after kFramingBytesPerRead framing
  // bytes with no data; -1 once the body has ended, the framing is malformed or inner has closed.
  // -1 alone does not mean success: check complete().
  int read(uint8_t* buf, size_t n) override;
  uint32_t nowMs() override;
  void idle() override;
  bool complete() const;  // last chunk, trailers and final CRLF all consumed
  bool malformed() const;

 private:
  enum class State : uint8_t {
    Size,       // hex digits of a chunk size
    SizeExt,    // after the digits: whitespace or an extension, up to CR
    SizeLf,     // the LF ending the size line
    Data,       // chunk data, remaining_ bytes left
    DataCr,     // the CRLF after chunk data
    DataLf,
    Trailer,    // start of a trailer line (CR here means the final CRLF)
    TrailerLine,  // inside a trailer field, up to LF
    FinalLf,    // the LF of the final CRLF
    Done,
    Bad,
  };
  BodySource& inner_;
  State state_ = State::Size;
  uint32_t remaining_ = 0;
  uint16_t lineBytes_ = 0;  // bytes of the current size or trailer line so far
  bool sawDigit_ = false;   // the current size line has at least one hex digit
  bool closed_ = false;

  bool step(uint8_t c);  // one framing byte; false when it is malformed
};
