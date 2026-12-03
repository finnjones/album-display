#pragma once
#include <stdint.h>
#include <vector>

namespace cover_store {

// Mounts LittleFS on first use (formatting an empty partition). Writes /cover.tmp completely,
// verifies its size, then renames it over /cover.bin, so a power cut leaves the old cover or none.
bool save(const std::vector<uint8_t>& blob);

// Reads /cover.bin. Fails unless the file is exactly COVER_BLOB_BYTES long.
bool load(std::vector<uint8_t>& blob);

// Deletes /cover.bin and /cover.tmp (factory reset). True when neither file remains.
bool erase();

}  // namespace cover_store
