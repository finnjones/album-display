#include "panel.h"

#include <Arduino.h>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "config.h"
#include "core/brightness.h"
#include "core/setup_qr.h"

static_assert(PANEL_COLOR_DEPTH_BITS >= 5 && PANEL_COLOR_DEPTH_BITS <= 8, "PANEL_COLOR_DEPTH_BITS must be 5..8");
static_assert(PANEL_DOUBLE_BUFFER == 0 || PANEL_DOUBLE_BUFFER == 1, "PANEL_DOUBLE_BUFFER must be 0 or 1");

#if defined(CONFIG_IDF_TARGET_ESP32S3) != defined(BOARD_ESP32S3)
#error "BOARD_ESP32S3 must be set for the ESP32-S3 and only for it: it picks the pin map in config.h"
#endif

namespace panel {

namespace {

MatrixPanel_I2S_DMA* g_dma = nullptr;
SemaphoreHandle_t g_mutex = nullptr;  // recursive; created by begin()
Shown g_shown = Shown::Nothing;
int g_brightnessPct = -1;              // last value given to setBrightnessPct, -1 = none

// Double-buffered: show what was drawn into the back buffer; drawing then goes to the other one.
// Single-buffered: drawing already went to the live buffer, nothing to do.
void present() {
#if PANEL_DOUBLE_BUFFER
  g_dma->flipDMABuffer();
#endif
}

void fillRect(int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b) {
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++) g_dma->drawPixelRGB888(i, j, r, g, b);
}

}  // namespace

Lock::Lock() {
  if (g_mutex) xSemaphoreTakeRecursive(g_mutex, portMAX_DELAY);
}

Lock::~Lock() {
  if (g_mutex) xSemaphoreGiveRecursive(g_mutex);
}

bool begin() {
  if (!g_mutex) g_mutex = xSemaphoreCreateRecursiveMutex();
  Lock lock;
  HUB75_I2S_CFG::i2s_pins pins = {PIN_R1, PIN_G1, PIN_B1, PIN_R2, PIN_G2, PIN_B2, PIN_A,
                                  PIN_B,  PIN_C,  PIN_D,  PIN_E,  PIN_LAT, PIN_OE, PIN_CLK};
#if COLOR_SWAP_GB
  pins.g1 = PIN_B1;
  pins.b1 = PIN_G1;
  pins.g2 = PIN_B2;
  pins.b2 = PIN_G2;
#endif

  // Clock speed, latch blanking, clock phase and refresh rate come from config.h (see the notes
  // there). CIE1931 is still the library default. Colour depth and buffering are the RAM levers in
  // config.h. Pixels are always handed over as 8-bit RGB; the library's CIE1931 table maps them to
  // the configured depth.
  HUB75_I2S_CFG cfg(PANEL_W, PANEL_H, 1, pins);
  cfg.i2sspeed = static_cast<HUB75_I2S_CFG::clk_speed>(PANEL_I2S_HZ);
  cfg.clkphase = PANEL_CLKPHASE != 0;
  cfg.latch_blanking = PANEL_LATCH_BLANKING > 0 ? PANEL_LATCH_BLANKING : (PANEL_I2S_HZ > 10000000 ? 8 : 4);
  cfg.min_refresh_rate = PANEL_MIN_REFRESH_HZ;
  cfg.double_buff = PANEL_DOUBLE_BUFFER != 0;
  cfg.setPixelColorDepthBits(PANEL_COLOR_DEPTH_BITS);

  const size_t freeBefore = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  g_dma = new MatrixPanel_I2S_DMA(cfg);
  if (!g_dma->begin()) {
    Serial.println("panel: driver begin() failed");
    return false;
  }
  g_dma->setBrightness8(0);
  g_brightnessPct = 0;
  blank();

  const size_t freeAfter = heap_caps_get_free_size(MALLOC_CAP_8BIT);
#ifdef S3_LCD_DIV_NUM
  const unsigned long clockHz = 160000000UL / S3_LCD_DIV_NUM;
#else
  const unsigned long clockHz = PANEL_I2S_HZ;
#endif
  Serial.printf("panel: %d-bit colour, %s-buffered, transition bit %d, used %u B | heap8 free %u largest %u | clk %lu Hz phase %d latblk %d minrefresh %d\n",
                PANEL_COLOR_DEPTH_BITS, PANEL_DOUBLE_BUFFER ? "double" : "single", g_dma->get_lsbMsbTransitionBit(),
                (unsigned)(freeBefore - freeAfter), (unsigned)freeAfter,
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                clockHz, PANEL_CLKPHASE ? 1 : 0, cfg.latch_blanking, PANEL_MIN_REFRESH_HZ);
  return true;
}

void setBrightnessPct(uint8_t pct) {
  Lock lock;
  if (!g_dma || pct == g_brightnessPct) return;
  g_dma->setBrightness8(panelBrightness8(pct));
  g_brightnessPct = pct;
}

void blank() {
  Lock lock;
  g_shown = Shown::Nothing;  // recorded even without a driver, so callers never retry forever
  if (!g_dma) return;
  g_dma->clearScreen();
#if PANEL_DOUBLE_BUFFER
  g_dma->flipDMABuffer();
  g_dma->clearScreen();  // the other buffer too
#endif
}

void draw565(const uint16_t* px) {
  Lock lock;
  if (!px) return;
  g_shown = Shown::Cover;
  if (!g_dma) return;
  for (int y = 0; y < PANEL_H; y++) {
    for (int x = 0; x < PANEL_W; x++) {
      uint8_t r, g, b;
      MatrixPanel_I2S_DMA::color565to888(px[y * PANEL_W + x], r, g, b);
      g_dma->drawPixelRGB888(x, y, r, g, b);
    }
  }
  present();
}

void drawFrame(RowFn fn, void* ctx) {
  Lock lock;
  g_shown = Shown::Show;
  if (!g_dma || !fn) return;
  uint8_t row[PANEL_W * 3];
  for (int y = 0; y < PANEL_H; y++) {
    fn(ctx, y, row);
    for (int x = 0; x < PANEL_W; x++) g_dma->drawPixelRGB888(x, y, row[x * 3], row[x * 3 + 1], row[x * 3 + 2]);
  }
  present();
}

void showPattern(Pattern p) {
  Lock lock;
  g_shown = p == Pattern::Placeholder ? Shown::Placeholder : Shown::Setup;
  if (!g_dma) return;
  g_dma->clearScreen();
  if (p == Pattern::Placeholder) {
    for (int by = 0; by < PANEL_H / 8; by++)
      for (int bx = 0; bx < PANEL_W / 8; bx++) {
        // 40 and 96 stay lit and distinct at every depth 5..8 after the library's CIE1931 table
        // (5-bit: levels 1 and 3 of 31; 8-bit: 5 and 25 of 255). The old 16 is 0 below 7 bits.
        uint8_t v = ((bx + by) & 1) ? 96 : 40;
        fillRect(bx * 8, by * 8, 8, 8, v, v, v);
      }
  } else {
    const uint8_t b = 96;
    fillRect(0, 0, PANEL_W, 2, 0, 0, b);
    fillRect(0, PANEL_H - 2, PANEL_W, 2, 0, 0, b);
    fillRect(0, 2, 2, PANEL_H - 4, 0, 0, b);
    fillRect(PANEL_W - 2, 2, 2, PANEL_H - 4, 0, 0, b);
  }
  present();
}

void showSetupQr(const uint8_t* bits, int modules) {
  Lock lock;
  g_shown = Shown::Setup;
  if (!g_dma) return;
  g_dma->clearScreen();
  const setup_qr::Layout l = setup_qr::layout(modules);
  for (int y = 0; y < PANEL_H; y++)
    for (int x = 0; x < PANEL_W; x++) {
      const uint8_t v = setup_qr::lit(l, bits, modules, x, y) ? 255 : 0;
      g_dma->drawPixelRGB888(x, y, v, v, v);
    }
  present();
}

void showUpdateProgress(int pct) {
  Lock lock;
  if (!g_dma || g_brightnessPct <= 0) return;
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  constexpr int W = 48, H = 6;
  constexpr int X = (PANEL_W - W) / 2, Y = 29;
  g_shown = Shown::Nothing;
  g_dma->clearScreen();
  const uint8_t edge = 96;  // the frame stays distinct from the white fill at every colour depth
  fillRect(X, Y, W, 1, edge, edge, edge);
  fillRect(X, Y + H - 1, W, 1, edge, edge, edge);
  fillRect(X, Y + 1, 1, H - 2, edge, edge, edge);
  fillRect(X + W - 1, Y + 1, 1, H - 2, edge, edge, edge);
  fillRect(X + 1, Y + 1, (W - 2) * pct / 100, H - 2, 255, 255, 255);
  present();
}

Shown shown() {
  Lock lock;
  return g_shown;
}

}  // namespace panel
