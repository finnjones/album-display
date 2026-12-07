#include "core/update_policy.h"

namespace update_policy {

namespace {

int b64Value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

}  // namespace

bool decodeSignature(const std::string& b64, uint8_t out[SIG_LEN]) {
  // 64 bytes = 21 full groups (84 chars) plus one byte as 2 chars and "==".
  constexpr size_t kGroups = SIG_LEN / 3;  // 21
  constexpr size_t kLen = (kGroups + 1) * 4;  // 88
  if (b64.size() != kLen) return false;
  if (b64[kLen - 1] != '=' || b64[kLen - 2] != '=') return false;

  size_t o = 0;
  for (size_t g = 0; g < kGroups; g++) {
    int v[4];
    for (int k = 0; k < 4; k++) {
      v[k] = b64Value(b64[g * 4 + k]);
      if (v[k] < 0) return false;
    }
    out[o++] = static_cast<uint8_t>((v[0] << 2) | (v[1] >> 4));
    out[o++] = static_cast<uint8_t>(((v[1] & 0x0F) << 4) | (v[2] >> 2));
    out[o++] = static_cast<uint8_t>(((v[2] & 0x03) << 6) | v[3]);
  }
  int a = b64Value(b64[kGroups * 4]);
  int b = b64Value(b64[kGroups * 4 + 1]);
  if (a < 0 || b < 0) return false;
  if ((b & 0x0F) != 0) return false;  // non-canonical trailing bits
  out[o++] = static_cast<uint8_t>((a << 2) | (b >> 4));
  return o == SIG_LEN;
}

Verdict admit(const Request& r, uint32_t slotBytes) {
  if (!r.keyOk) return {401, "unauthorized"};
  if (r.hotspotUp || r.updateRunning) return {409, "busy"};
  uint8_t sig[SIG_LEN];
  if (!r.hasLength || !decodeSignature(r.signatureB64, sig)) return {400, "bad_request"};
  if (r.contentLength == 0 || r.contentLength > slotBytes) return {413, "too_large"};
  return {0, ""};
}

Verdict verdict(Finish f) {
  switch (f) {
    case Finish::Ok: return {200, ""};
    case Finish::SizeMismatch: return {400, "size_mismatch"};
    case Finish::BadSignature: return {422, "bad_signature"};
    case Finish::WriteFailed: return {500, "write_failed"};
    case Finish::Timeout: return {408, "timeout"};
  }
  return {500, "write_failed"};
}

bool stalled(uint32_t lastByteMs, uint32_t nowMs) {
  return static_cast<uint32_t>(nowMs - lastByteMs) >= STALL_MS;
}

bool parseContentLength(const std::string& value, uint32_t& out) {
  if (value.empty()) return false;
  uint64_t n = 0;
  for (char c : value) {
    if (c < '0' || c > '9') return false;
    n = n * 10 + static_cast<uint64_t>(c - '0');
    if (n > 0xFFFFFFFFull) return false;
  }
  out = static_cast<uint32_t>(n);
  return true;
}

int percent(uint32_t done, uint32_t total) {
  if (total == 0) return 0;
  if (done >= total) return 100;
  return static_cast<int>((static_cast<uint64_t>(done) * 100) / total);
}

}  // namespace update_policy
