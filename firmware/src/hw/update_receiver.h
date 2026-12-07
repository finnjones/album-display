#pragma once
#include <stddef.h>
#include <stdint.h>

#include "core/update_policy.h"

// Writes a firmware image into the spare OTA slot as it streams in, hashes it, and makes it the boot
// slot only after its ECDSA P-256 signature checks out against UPDATE_PUBKEY (include/update_pubkey.h).
// Everything runs on the main loop task. No buffer is allocated for the image; the only RAM used is
// a SHA-256 context, the signature and, during finish(), the mbedTLS curve working set.
//
// Lifecycle: begin() -> write()* -> finish(), or abort() at any point. Any failure releases the
// esp_ota handle and hash context at once; active() stays true until finish() or abort() ends it, so
// the caller always gets the reason from finish(). Once an update has committed, begin() refuses
// (the new slot is the boot slot; the device is about to restart).
namespace update_receiver {

// True from a successful begin() until finish() or abort().
bool active();

// Size of the spare slot: the largest image begin() accepts.
uint32_t slotBytes();

// status 0 = started, otherwise the HTTP status and reason to answer with.
update_policy::Verdict begin(uint32_t size, const uint8_t sig[update_policy::SIG_LEN]);

// False after any failure (flash write, hash, more bytes than announced); later calls are ignored.
bool write(const uint8_t* data, size_t n);

// Checks the byte count, then the signature, then commits the boot slot. status 200 = committed.
// Every other outcome has released everything and left the running image untouched.
update_policy::Verdict finish();

// Safe at any time, any number of times. Does nothing after a commit.
void abort();

}  // namespace update_receiver
