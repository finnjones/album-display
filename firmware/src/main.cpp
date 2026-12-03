#include <Arduino.h>
#include <esp_heap_caps.h>

#include "config.h"
#include "hw/panel.h"

void setup() {
  Serial.begin(115200);
  Serial.printf("album-display firmware %s\n", FIRMWARE_VERSION);

  if (!panel::begin()) return;

  // Bring-up check: placeholder for 5 s, then red/green/blue vertical bars.
  panel::setBrightnessPct(30);
  panel::showPattern(panel::Pattern::Placeholder);
  delay(5000);

  static uint16_t bars[PANEL_W * PANEL_H];
  for (int y = 0; y < PANEL_H; y++)
    for (int x = 0; x < PANEL_W; x++) {
      uint16_t c = x < 21 ? 0xF800 : (x < 42 ? 0x07E0 : 0x001F);
      bars[y * PANEL_W + x] = c;
    }
  panel::draw565(bars);
  Serial.printf("bars shown: free heap %u, largest 8-bit block %u\n", (unsigned)ESP.getFreeHeap(),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
}

void loop() {}
