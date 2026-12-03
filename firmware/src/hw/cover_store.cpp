#include "hw/cover_store.h"

#include <Arduino.h>
#include <LittleFS.h>

#include "core/image.h"

namespace {

constexpr const char* TMP_PATH = "/cover.tmp";
constexpr const char* BIN_PATH = "/cover.bin";

bool mount() {
  static bool mounted = false;
  if (!mounted) mounted = LittleFS.begin(true);
  return mounted;
}

}  // namespace

namespace cover_store {

bool save(const std::vector<uint8_t>& blob) {
  if (blob.size() != COVER_BLOB_BYTES || !mount()) return false;

  File f = LittleFS.open(TMP_PATH, "w");
  if (!f) return false;
  size_t written = f.write(blob.data(), blob.size());
  f.flush();
  f.close();

  File check = LittleFS.open(TMP_PATH, "r");
  size_t onDisk = check ? check.size() : 0;
  if (check) check.close();
  if (written != blob.size() || onDisk != blob.size()) {
    LittleFS.remove(TMP_PATH);
    return false;
  }
  if (!LittleFS.rename(TMP_PATH, BIN_PATH)) {
    LittleFS.remove(TMP_PATH);
    return false;
  }
  return true;
}

bool load(std::vector<uint8_t>& blob) {
  blob.clear();
  if (!mount()) return false;
  File f = LittleFS.open(BIN_PATH, "r");
  if (!f) return false;
  if (f.size() != COVER_BLOB_BYTES) {
    f.close();
    return false;
  }
  blob.resize(COVER_BLOB_BYTES);
  size_t n = f.read(blob.data(), blob.size());
  f.close();
  if (n != COVER_BLOB_BYTES) {
    blob.clear();
    return false;
  }
  return true;
}

bool streamPixels(const std::function<void()>& onReady,
                  const std::function<bool(const uint8_t*, size_t)>& onChunk) {
  if (!mount()) return false;
  File f = LittleFS.open(BIN_PATH, "r");
  if (!f) return false;
  if (f.size() != COVER_BLOB_BYTES || !f.seek(COVER_ID_BYTES)) {
    f.close();
    return false;
  }
  onReady();
  uint8_t buf[1024];
  size_t remaining = COVER_BLOB_BYTES - COVER_ID_BYTES;
  while (remaining > 0) {
    size_t n = f.read(buf, remaining < sizeof buf ? remaining : sizeof buf);
    if (n == 0 || !onChunk(buf, n)) break;
    remaining -= n;
  }
  f.close();
  return true;
}

bool erase() {
  if (!mount()) return false;
  if (LittleFS.exists(BIN_PATH)) LittleFS.remove(BIN_PATH);
  if (LittleFS.exists(TMP_PATH)) LittleFS.remove(TMP_PATH);
  return !LittleFS.exists(BIN_PATH) && !LittleFS.exists(TMP_PATH);
}

}  // namespace cover_store
