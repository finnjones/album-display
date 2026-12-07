#pragma once
#include <stddef.h>
#include <stdint.h>

#include <string>

#include "core/ports.h"

// Per-display setup code (the provisioning proof of possession) and hotspot password. Each display
// makes its own on first boot and keeps them in NVS; both are shown only in the setup QR.
namespace setup_secrets {

constexpr size_t CODE_LEN = 8;
constexpr size_t AP_PASS_LEN = 10;
constexpr char ALPHABET[] = "abcdefghjkmnpqrstuvwxyz23456789";  // 31 symbols: no i l o 0 1, no ';'
constexpr size_t QR_V2_L_BYTES = 32;                              // byte-mode capacity, version 2, ECC L

using RandomFn = void (*)(uint8_t* out, size_t n);

struct Secrets {
  std::string setupCode;
  std::string apPassword;
};

// Exact length, alphabet characters only.
bool valid(const std::string& s, size_t len);

// Reads NVS keys "setup_code" and "ap_pass". If either is missing or invalid, makes both anew and
// stores them. A failed store write still returns the generated pair (same policy as the device key).
Secrets loadOrCreate(KeyValueStore& store, RandomFn random);

}  // namespace setup_secrets
