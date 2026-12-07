#include "core/setup_secrets.h"

#include <string.h>

namespace setup_secrets {

namespace {

constexpr size_t ALPHABET_LEN = sizeof(ALPHABET) - 1;  // 31
constexpr uint8_t ACCEPT_BELOW = 248;                  // 8 * 31: bytes at or above would bias the draw

std::string generate(size_t len, RandomFn random) {
  std::string out;
  while (out.size() < len) {
    uint8_t buf[16];
    random(buf, sizeof(buf));
    for (size_t i = 0; i < sizeof(buf) && out.size() < len; i++) {
      if (buf[i] < ACCEPT_BELOW) out += ALPHABET[buf[i] % ALPHABET_LEN];
    }
  }
  return out;
}

}  // namespace

bool valid(const std::string& s, size_t len) {
  if (s.size() != len) return false;
  for (char c : s) {
    if (c == '\0' || !memchr(ALPHABET, c, ALPHABET_LEN)) return false;
  }
  return true;
}

Secrets loadOrCreate(KeyValueStore& store, RandomFn random) {
  Secrets s;
  if (store.getString("setup_code", s.setupCode) && store.getString("ap_pass", s.apPassword) &&
      valid(s.setupCode, CODE_LEN) && valid(s.apPassword, AP_PASS_LEN)) {
    return s;
  }
  s.setupCode = generate(CODE_LEN, random);
  s.apPassword = generate(AP_PASS_LEN, random);
  store.putString("setup_code", s.setupCode);
  store.putString("ap_pass", s.apPassword);
  return s;
}

}  // namespace setup_secrets
