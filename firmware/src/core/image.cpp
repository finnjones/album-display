#include "core/image.h"

#include <string.h>

uint8_t jpegScaleFor(uint16_t srcWidth) {
  uint8_t scale = 1;
  while (scale < 8 && srcWidth / (scale * 2) >= 64) scale *= 2;
  return scale;
}

bool jpegBaselineSize(const uint8_t* data, size_t len, uint16_t& w, uint16_t& h) {
  if (data == nullptr || len < 2 || data[0] != 0xFF || data[1] != 0xD8) return false;
  size_t i = 2;
  while (true) {
    while (i < len && data[i] == 0xFF) i++;  // fill bytes before a marker
    if (i == 0 || i >= len || data[i - 1] != 0xFF) return false;  // no marker prefix, or data ended
    const uint8_t marker = data[i++];
    if (marker == 0x00) return false;                         // stuffed zero is not a marker
    if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue;  // no length
    if (marker == 0xD9 || marker == 0xDA) return false;       // EOI / SOS before any SOF
    if (i + 2 > len) return false;
    const size_t segLen = ((size_t)data[i] << 8) | data[i + 1];
    if (segLen < 2 || i + segLen > len) return false;
    const bool isSof = marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
    if (isSof) {
      if (marker != 0xC0 || segLen < 7) return false;  // payload: precision, height, width
      const uint16_t height = (uint16_t)((data[i + 3] << 8) | data[i + 4]);
      const uint16_t width = (uint16_t)((data[i + 5] << 8) | data[i + 6]);
      if (width < 1 || width > 4096 || height < 1 || height > 4096) return false;
      w = width;
      h = height;
      return true;
    }
    i += segLen;
  }
}

static void expand565(uint16_t c, uint32_t& r, uint32_t& g, uint32_t& b) {
  uint32_t r5 = (c >> 11) & 31, g6 = (c >> 5) & 63, b5 = c & 31;
  r = (r5 << 3) | (r5 >> 2);
  g = (g6 << 2) | (g6 >> 4);
  b = (b5 << 3) | (b5 >> 2);
}

static uint16_t pack565(uint32_t r, uint32_t g, uint32_t b) {
  return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

void resampleTo64(const uint16_t* src565, uint16_t w, uint16_t h, uint16_t* out565) {
  if (w == 0 || h == 0) {
    memset(out565, 0, COVER_PIXELS * 2);
    return;
  }
  const uint32_t side = w < h ? w : h;
  const uint32_t x0 = (w - side) / 2, y0 = (h - side) / 2;

  for (uint32_t oy = 0; oy < 64; oy++) {
    for (uint32_t ox = 0; ox < 64; ox++) {
      if (side <= 64) {
        // 64 -> identity, smaller -> nearest neighbour
        uint32_t sx = x0 + ox * side / 64, sy = y0 + oy * side / 64;
        out565[oy * 64 + ox] = src565[sy * w + sx];
        continue;
      }
      uint32_t sxa = ox * side / 64, sxb = ((ox + 1) * side + 63) / 64;
      uint32_t sya = oy * side / 64, syb = ((oy + 1) * side + 63) / 64;
      uint32_t sr = 0, sg = 0, sb = 0, n = 0;
      for (uint32_t sy = sya; sy < syb; sy++)
        for (uint32_t sx = sxa; sx < sxb; sx++) {
          uint32_t r, g, b;
          expand565(src565[(y0 + sy) * w + x0 + sx], r, g, b);
          sr += r;
          sg += g;
          sb += b;
          n++;
        }
      out565[oy * 64 + ox] = pack565((sr + n / 2) / n, (sg + n / 2) / n, (sb + n / 2) / n);
    }
  }
}

bool packCover(const std::string& coverId, const uint16_t* px, std::vector<uint8_t>& blob) {
  if (coverId.empty() || coverId.size() >= COVER_ID_BYTES) return false;
  blob.assign(COVER_BLOB_BYTES, 0);
  memcpy(blob.data(), coverId.data(), coverId.size());
  for (size_t i = 0; i < COVER_PIXELS; i++) {
    blob[COVER_ID_BYTES + i * 2] = (uint8_t)(px[i] & 0xFF);
    blob[COVER_ID_BYTES + i * 2 + 1] = (uint8_t)(px[i] >> 8);
  }
  return true;
}

bool unpackCover(const std::vector<uint8_t>& blob, std::string& coverId, uint16_t* px) {
  if (blob.size() != COVER_BLOB_BYTES) return false;
  size_t len = 0;
  while (len < COVER_ID_BYTES && blob[len] != 0) len++;
  coverId.assign((const char*)blob.data(), len);
  for (size_t i = 0; i < COVER_PIXELS; i++)
    px[i] = (uint16_t)(blob[COVER_ID_BYTES + i * 2] | (blob[COVER_ID_BYTES + i * 2 + 1] << 8));
  return true;
}

bool unpackSavedCover(const std::vector<uint8_t>& blob, std::string& coverId, uint16_t* px) {
  if (!unpackCover(blob, coverId, px)) return false;
  return !coverId.empty();
}
