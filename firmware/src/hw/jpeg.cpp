#include "hw/jpeg.h"

#include <Arduino.h>
#include <TJpg_Decoder.h>

namespace {

constexpr uint32_t MAX_DECODED_SIDE = 128;

// TJpgDec takes a plain function pointer, so the target buffer lives in file-static state that
// decode() sets up and clears on every call.
struct Target {
  uint16_t* px = nullptr;
  uint16_t w = 0;
  uint16_t h = 0;
};
Target g_target;

bool blockToBuffer(int16_t x, int16_t y, uint16_t bw, uint16_t bh, uint16_t* bitmap) {
  if (!g_target.px) return false;
  for (int32_t row = 0; row < bh; row++) {
    int32_t dy = y + row;
    if (dy < 0 || dy >= g_target.h) continue;
    for (int32_t col = 0; col < bw; col++) {
      int32_t dx = x + col;
      if (dx < 0 || dx >= g_target.w) continue;
      g_target.px[dy * g_target.w + dx] = bitmap[row * bw + col];
    }
  }
  return true;
}

}  // namespace

namespace jpeg {

bool decode(const std::vector<uint8_t>& data, uint8_t scale, std::vector<uint16_t>& out565, uint16_t& w,
            uint16_t& h) {
  out565.clear();
  w = h = 0;
  if (data.empty() || (scale != 1 && scale != 2 && scale != 4 && scale != 8)) return false;

  uint16_t srcW = 0, srcH = 0;
  if (TJpgDec.getJpgSize(&srcW, &srcH, data.data(), (uint32_t)data.size()) != JDR_OK) return false;
  if (srcW == 0 || srcH == 0) return false;

  uint32_t dw = (srcW + scale - 1) / scale, dh = (srcH + scale - 1) / scale;
  if (dw > MAX_DECODED_SIDE || dh > MAX_DECODED_SIDE) return false;

  out565.assign((size_t)dw * dh, 0);
  g_target.px = out565.data();
  g_target.w = (uint16_t)dw;
  g_target.h = (uint16_t)dh;

  TJpgDec.setSwapBytes(false);
  TJpgDec.setJpgScale(scale);
  TJpgDec.setCallback(blockToBuffer);
  JRESULT r = TJpgDec.drawJpg(0, 0, data.data(), (uint32_t)data.size());

  g_target = Target();
  if (r != JDR_OK) {
    out565.clear();
    return false;
  }
  w = (uint16_t)dw;
  h = (uint16_t)dh;
  return true;
}

}  // namespace jpeg
