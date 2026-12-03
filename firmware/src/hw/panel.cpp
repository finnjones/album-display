#include "panel.h"

#include <Arduino.h>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <esp_heap_caps.h>

#include "config.h"
#include "core/brightness.h"

namespace panel {

namespace {

MatrixPanel_I2S_DMA* g_dma = nullptr;

void fillRect(int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b) {
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++) g_dma->drawPixelRGB888(i, j, r, g, b);
}

}  // namespace

bool begin() {
  HUB75_I2S_CFG::i2s_pins pins = {PIN_R1, PIN_G1, PIN_B1, PIN_R2, PIN_G2, PIN_B2, PIN_A,
                                  PIN_B,  PIN_C,  PIN_D,  PIN_E,  PIN_LAT, PIN_OE, PIN_CLK};
#if COLOR_SWAP_RB
  pins.r1 = PIN_B1;
  pins.b1 = PIN_R1;
  pins.r2 = PIN_B2;
  pins.b2 = PIN_R2;
#endif

  // Library defaults for clock speed, latch blanking, clock phase, colour depth and CIE1931.
  HUB75_I2S_CFG cfg(PANEL_W, PANEL_H, 1, pins);
  cfg.double_buff = true;

  g_dma = new MatrixPanel_I2S_DMA(cfg);
  if (!g_dma->begin()) {
    Serial.println("panel: driver begin() failed");
    return false;
  }
  g_dma->setBrightness8(0);
  blank();

  Serial.printf("panel: free heap %u, largest 8-bit block %u\n", (unsigned)ESP.getFreeHeap(),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  return true;
}

void setBrightnessPct(uint8_t pct) {
  if (g_dma) g_dma->setBrightness8(panelBrightness8(pct));
}

void blank() {
  if (!g_dma) return;
  g_dma->clearScreen();
  g_dma->flipDMABuffer();
  g_dma->clearScreen();
}

void draw565(const uint16_t* px) {
  if (!g_dma || !px) return;
  for (int y = 0; y < PANEL_H; y++) {
    for (int x = 0; x < PANEL_W; x++) {
      uint8_t r, g, b;
      MatrixPanel_I2S_DMA::color565to888(px[y * PANEL_W + x], r, g, b);
      g_dma->drawPixelRGB888(x, y, r, g, b);
    }
  }
  g_dma->flipDMABuffer();
}

void showPattern(Pattern p) {
  if (!g_dma) return;
  g_dma->clearScreen();
  if (p == Pattern::Placeholder) {
    for (int by = 0; by < PANEL_H / 8; by++)
      for (int bx = 0; bx < PANEL_W / 8; bx++) {
        uint8_t v = ((bx + by) & 1) ? 48 : 16;
        fillRect(bx * 8, by * 8, 8, 8, v, v, v);
      }
  } else {
    const uint8_t b = 96;
    fillRect(0, 0, PANEL_W, 2, 0, 0, b);
    fillRect(0, PANEL_H - 2, PANEL_W, 2, 0, 0, b);
    fillRect(0, 2, 2, PANEL_H - 4, 0, 0, b);
    fillRect(PANEL_W - 2, 2, 2, PANEL_H - 4, 0, 0, b);
  }
  g_dma->flipDMABuffer();
}

}  // namespace panel
