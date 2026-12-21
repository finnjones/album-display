#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

constexpr size_t COVER_ID_BYTES = 64;
constexpr size_t COVER_PIXELS = 64 * 64;
constexpr size_t COVER_BLOB_BYTES = COVER_ID_BYTES + COVER_PIXELS * 2;

// Largest JPEG decode scale (1, 2, 4 or 8) that keeps srcWidth / scale >= 64; 1 when srcWidth < 128.
uint8_t jpegScaleFor(uint16_t srcWidth);

// Reads width/height from a JPEG header without decoding. True only for baseline (SOF0) with both
// sides 1..4096; progressive, other SOF types, truncated or non-JPEG data give false (w, h unusable).
bool jpegBaselineSize(const uint8_t* data, size_t len, uint16_t& w, uint16_t& h);

// Resamples a w x h RGB565 image to 64x64 (out565 holds 4096 pixels). Non-square input is
// centre-cropped to its shorter side first. Downscaling area-averages in 8-bit RGB; upscaling
// is nearest-neighbour; 64x64 input is copied unchanged.
void resampleTo64(const uint16_t* src565, uint16_t w, uint16_t h, uint16_t* out565);

// Blob = 64-byte NUL-padded cover id + 4096 little-endian RGB565 pixels.
// packCover fails for an empty id or one longer than 63 bytes.
bool packCover(const std::string& coverId, const uint16_t* px, std::vector<uint8_t>& blob);
// unpackCover fails unless blob.size() == COVER_BLOB_BYTES.
bool unpackCover(const std::vector<uint8_t>& blob, std::string& coverId, uint16_t* px);
// For a blob read back from flash: unpackCover, but an empty id also counts as no cover.
bool unpackSavedCover(const std::vector<uint8_t>& blob, std::string& coverId, uint16_t* px);
