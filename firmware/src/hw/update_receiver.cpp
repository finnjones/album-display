#include "hw/update_receiver.h"

#include <Arduino.h>
#include <esp_ota_ops.h>
#include <string.h>
#include <mbedtls/bignum.h>
#include <mbedtls/ecdsa.h>
#include <mbedtls/ecp.h>
#include <mbedtls/sha256.h>

#include "update_pubkey.h"

namespace update_receiver {

namespace {

using update_policy::Finish;

constexpr size_t DIGEST_LEN = 32;
constexpr size_t COORD_LEN = 32;
static_assert(update_policy::SIG_LEN == 2 * COORD_LEN, "signature is r||s, 32 bytes each");
static_assert(sizeof(UPDATE_PUBKEY) == 65 && UPDATE_PUBKEY[0] == 0x04, "uncompressed P-256 point");

bool gActive = false;
bool gCommitted = false;
bool gFailed = false;
Finish gFailure = Finish::WriteFailed;
bool gHaveHandle = false;  // esp_ota_begin succeeded and esp_ota_end/abort has not run
bool gHashLive = false;    // gSha is initialised and not yet freed
esp_ota_handle_t gHandle = 0;
const esp_partition_t* gPart = nullptr;  // the slot being written
mbedtls_sha256_context gSha;
uint32_t gExpected = 0;
uint32_t gReceived = 0;
uint8_t gSig[update_policy::SIG_LEN];

void releaseResources() {
  if (gHaveHandle) {
    esp_ota_abort(gHandle);
    gHaveHandle = false;
  }
  if (gHashLive) {
    mbedtls_sha256_free(&gSha);
    gHashLive = false;
  }
}

// After a failed or abandoned update (handle already released): make the spare slot unbootable by
// erasing its first sector, so a complete but unsigned image cannot be picked up by the bootloader's
// fallback. Never the running slot, at most once per update (gPart is cleared), never after a commit.
void invalidateSlot() {
  const esp_partition_t* part = gPart;
  gPart = nullptr;
  if (!part || part == esp_ota_get_running_partition()) return;
  const esp_err_t rc = esp_partition_erase_range(part, 0, 4096);
  if (rc != ESP_OK) Serial.printf("update: could not erase the spare slot header (%d)\n", (int)rc);
}

void fail(Finish f) {
  if (!gFailed) {
    gFailed = true;
    gFailure = f;
  }
  releaseResources();
}

// Ok, BadSignature (the signature does not verify), or WriteFailed (could not even run the check,
// e.g. out of memory). All mbedTLS contexts are freed on every path.
Finish verifySignature(const uint8_t digest[DIGEST_LEN]) {
  mbedtls_ecp_group grp;
  mbedtls_ecp_point q;
  mbedtls_mpi r, s;
  mbedtls_ecp_group_init(&grp);
  mbedtls_ecp_point_init(&q);
  mbedtls_mpi_init(&r);
  mbedtls_mpi_init(&s);

  Finish result = Finish::WriteFailed;
  if (mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1) == 0 &&
      mbedtls_ecp_point_read_binary(&grp, &q, UPDATE_PUBKEY, sizeof UPDATE_PUBKEY) == 0 &&
      mbedtls_mpi_read_binary(&r, gSig, COORD_LEN) == 0 &&
      mbedtls_mpi_read_binary(&s, gSig + COORD_LEN, COORD_LEN) == 0) {
    const int rc = mbedtls_ecdsa_verify(&grp, digest, DIGEST_LEN, &q, &r, &s);
    if (rc == 0) result = Finish::Ok;
    else if (rc == MBEDTLS_ERR_ECP_VERIFY_FAILED || rc == MBEDTLS_ERR_ECP_BAD_INPUT_DATA) result = Finish::BadSignature;
    else Serial.printf("update: signature check could not run (mbedtls %d)\n", rc);
  } else {
    Serial.println("update: could not load the public key or signature");
  }

  mbedtls_mpi_free(&s);
  mbedtls_mpi_free(&r);
  mbedtls_ecp_point_free(&q);
  mbedtls_ecp_group_free(&grp);
  return result;
}

}  // namespace

bool active() { return gActive; }

uint32_t slotBytes() {
  const esp_partition_t* p = esp_ota_get_next_update_partition(nullptr);
  return p ? p->size : 0;
}

update_policy::Verdict begin(uint32_t size, const uint8_t sig[update_policy::SIG_LEN]) {
  if (gActive || gCommitted) return {409, "busy"};
  const esp_partition_t* part = esp_ota_get_next_update_partition(nullptr);
  if (!part) return {500, "write_failed"};
  if (size == 0 || size > part->size) return {413, "too_large"};

  // Sequential writes: the slot is erased as it is filled, not all up front, so the first byte is
  // accepted at once.
  esp_ota_handle_t handle = 0;
  if (esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK) return {500, "write_failed"};

  gHandle = handle;
  gPart = part;
  gHaveHandle = true;
  mbedtls_sha256_init(&gSha);
  gHashLive = true;
  if (mbedtls_sha256_starts(&gSha, 0) != 0) {
    releaseResources();
    return {500, "write_failed"};
  }
  memcpy(gSig, sig, update_policy::SIG_LEN);
  gExpected = size;
  gReceived = 0;
  gFailed = false;
  gFailure = Finish::WriteFailed;
  gActive = true;
  return {0, ""};
}

bool write(const uint8_t* data, size_t n) {
  if (!gActive || gFailed) return false;
  if (n == 0) return true;
  if (n > gExpected - gReceived) {
    fail(Finish::SizeMismatch);
    return false;
  }
  if (esp_ota_write(gHandle, data, n) != ESP_OK || mbedtls_sha256_update(&gSha, data, n) != 0) {
    fail(Finish::WriteFailed);
    return false;
  }
  gReceived += static_cast<uint32_t>(n);
  return true;
}

update_policy::Verdict finish() {
  if (!gActive) return update_policy::verdict(Finish::WriteFailed);

  Finish f = Finish::Ok;
  if (gFailed) {
    f = gFailure;
  } else if (gReceived != gExpected) {
    f = Finish::SizeMismatch;
  } else {
    uint8_t digest[DIGEST_LEN];
    const int hrc = mbedtls_sha256_finish(&gSha, digest);
    mbedtls_sha256_free(&gSha);
    gHashLive = false;
    if (hrc != 0) {
      f = Finish::WriteFailed;
    } else {
      f = verifySignature(digest);  // before the slot can become bootable
    }
    if (f == Finish::Ok) {
      const esp_err_t endRc = esp_ota_end(gHandle);  // frees the handle whether or not it succeeds
      gHaveHandle = false;
      if (endRc != ESP_OK) {
        Serial.printf("update: esp_ota_end failed (%d)\n", (int)endRc);
        f = Finish::WriteFailed;
      } else {
        const esp_err_t setRc = esp_ota_set_boot_partition(gPart);
        if (setRc != ESP_OK) {
          Serial.printf("update: set boot partition failed (%d)\n", (int)setRc);
          f = Finish::WriteFailed;
        }
      }
    }
  }

  if (f != Finish::Ok) {
    releaseResources();
    invalidateSlot();
  } else {
    gCommitted = true;
    gPart = nullptr;
  }
  gActive = false;
  return update_policy::verdict(f);
}

void abort() {
  if (!gActive) return;
  releaseResources();
  invalidateSlot();
  gActive = false;
}

}  // namespace update_receiver
