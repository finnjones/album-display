#pragma once
#include <stdint.h>
#include <vector>

namespace jpeg {

// Decodes a baseline JPEG at scale 1, 2, 4 or 8 into row-major RGB565 (native byte order).
// out565 is resized to w*h. Returns false for progressive/corrupt data, an invalid scale, or when
// the scaled image would exceed 128x128 (no PSRAM, so the decode buffer is capped).
bool decode(const std::vector<uint8_t>& data, uint8_t scale, std::vector<uint16_t>& out565, uint16_t& w,
            uint16_t& h);

}  // namespace jpeg
