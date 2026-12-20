#include "http_framing.h"

namespace {

char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

bool isSpace(char c) { return c == ' ' || c == '\t'; }

int hexValue(uint8_t c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

}  // namespace

bool transferIsChunked(const std::string& v) {
  size_t start = v.rfind(',');
  start = (start == std::string::npos) ? 0 : start + 1;
  size_t end = v.find(';', start);  // a transfer coding may carry parameters
  if (end == std::string::npos) end = v.size();
  while (start < end && isSpace(v[start])) start++;
  while (end > start && isSpace(v[end - 1])) end--;
  static const char kChunked[] = "chunked";
  if (end - start != sizeof(kChunked) - 1) return false;
  for (size_t i = 0; i < sizeof(kChunked) - 1; i++) {
    if (lower(v[start + i]) != kChunked[i]) return false;
  }
  return true;
}

Framing framingFor(int status, int32_t contentLength, bool chunked) {
  if (expectedBodyLength(status, -1) == 0) return Framing::None;  // 1xx, 204, 304 never carry a body
  if (chunked) return Framing::Chunked;
  if (contentLength == 0) return Framing::None;
  if (contentLength > 0) return Framing::Length;
  return Framing::ToClose;
}

ChunkedSource::ChunkedSource(BodySource& inner) : inner_(inner) {}

uint32_t ChunkedSource::nowMs() { return inner_.nowMs(); }

void ChunkedSource::idle() { inner_.idle(); }

bool ChunkedSource::complete() const { return state_ == State::Done; }

bool ChunkedSource::malformed() const { return state_ == State::Bad; }

bool ChunkedSource::step(uint8_t c) {
  switch (state_) {
    case State::Size: {
      int v = hexValue(c);
      if (v >= 0) {
        if (++lineBytes_ > kMaxLineBytes) return false;
        if (remaining_ > 0x0FFFFFFFu) return false;  // one more digit would overflow 32 bits
        remaining_ = remaining_ * 16 + (uint32_t)v;
        sawDigit_ = true;
        return true;
      }
      if (!sawDigit_) return false;
      if (c == '\r') {
        state_ = State::SizeLf;
        return true;
      }
      if (c == ';' || isSpace((char)c)) {
        if (++lineBytes_ > kMaxLineBytes) return false;
        state_ = State::SizeExt;
        return true;
      }
      return false;
    }
    case State::SizeExt:
      if (c == '\r') {
        state_ = State::SizeLf;
        return true;
      }
      return c != '\n' && ++lineBytes_ <= kMaxLineBytes;
    case State::SizeLf:
      if (c != '\n') return false;
      lineBytes_ = 0;
      sawDigit_ = false;
      state_ = remaining_ == 0 ? State::Trailer : State::Data;
      return true;
    case State::DataCr:
      if (c != '\r') return false;
      state_ = State::DataLf;
      return true;
    case State::DataLf:
      if (c != '\n') return false;
      state_ = State::Size;
      return true;
    case State::Trailer:
      if (c == '\r') {
        state_ = State::FinalLf;
        return true;
      }
      if (c == '\n') return false;
      lineBytes_ = 1;
      state_ = State::TrailerLine;
      return true;
    case State::TrailerLine:
      if (c == '\n') {
        state_ = State::Trailer;
        return true;
      }
      return ++lineBytes_ <= kMaxLineBytes + 1;  // the field and its CR
    case State::FinalLf:
      if (c != '\n') return false;
      state_ = State::Done;
      return true;
    case State::Data:
    case State::Done:
    case State::Bad:
      break;
  }
  return false;
}

int ChunkedSource::read(uint8_t* buf, size_t n) {
  if (state_ == State::Done || state_ == State::Bad || closed_) return -1;
  if (n == 0) return 0;
  for (size_t framing = 0;; framing++) {
    if (state_ == State::Data) {
      size_t want = n < remaining_ ? n : (size_t)remaining_;
      int got = inner_.read(buf, want);
      if (got < 0) {
        closed_ = true;
        return -1;
      }
      if (got == 0) return 0;
      if ((size_t)got > want) got = (int)want;  // never trust a source to honour n
      remaining_ -= (uint32_t)got;
      if (remaining_ == 0) state_ = State::DataCr;
      return got;
    }
    // Let the caller check its clock: framing bytes alone must not hold this call.
    if (framing >= kFramingBytesPerRead) return 0;
    // Framing bytes are read one at a time so nothing past the body is ever taken from inner.
    uint8_t c;
    int got = inner_.read(&c, 1);
    if (got < 0) {
      closed_ = true;
      return -1;
    }
    if (got == 0) return 0;
    if (!step(c)) {
      state_ = State::Bad;
      return -1;
    }
    if (state_ == State::Done) return -1;
  }
}
