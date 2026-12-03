#pragma once
#include <stdint.h>
#include <functional>
#include <vector>

// Thread safety: the Spotify task (core 0) saves and loads while the web server (core 1) streams
// /cover.raw. Every function here holds one file mutex for its whole run, so a reader never sees
// the rename half-done. streamPixels holds it while sending to the client; keep onChunk short and
// never take another lock inside it.
namespace cover_store {

// Mounts LittleFS on first use (formatting an empty partition). Writes /cover.tmp completely,
// verifies its size, then renames it over /cover.bin, so a power cut leaves the old cover or none.
bool save(const std::vector<uint8_t>& blob);

// Reads /cover.bin. Fails unless the file is exactly COVER_BLOB_BYTES long.
bool load(std::vector<uint8_t>& blob);

// Streams the 8192 pixel bytes of /cover.bin (skipping the 64-byte id) in chunks of at most 1 KB.
// Returns false, calling nothing, when the file is missing or not exactly COVER_BLOB_BYTES long.
// onReady runs once before the first chunk; false from onChunk stops the stream early.
bool streamPixels(const std::function<void()>& onReady,
                  const std::function<bool(const uint8_t*, size_t)>& onChunk);

// Deletes /cover.bin and /cover.tmp (factory reset). True when neither file remains.
bool erase();

}  // namespace cover_store
