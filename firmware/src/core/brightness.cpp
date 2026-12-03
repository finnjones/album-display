#include "brightness.h"

#include <algorithm>

#include "config.h"

uint8_t panelBrightness8(uint8_t pct) {
  const uint32_t clamped = std::min<uint32_t>(pct, 100);
  return static_cast<uint8_t>(clamped * 255 * BRIGHTNESS_CEILING_PCT / 10000);
}
