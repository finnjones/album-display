#include "setup_qr_hw.h"

#include <Arduino.h>
#include <qrcode.h>

#include <string.h>

#include "core/setup_qr.h"
#include "hw/provisioning.h"
#include "secrets.h"

namespace setup_qr_hw {

namespace {

uint8_t g_bits[setup_qr::BITS_BYTES];
int g_modules = 0;
int g_pending = 0;  // set by the callback; the encoder's display function has no user-data pointer

void copyModules(esp_qrcode_handle_t qr) {
  const int n = esp_qrcode_get_size(qr);
  if (n <= 0 || n > setup_qr::MAX_MODULES) return;  // g_pending stays 0: treated as failure
  memset(g_bits, 0, sizeof(g_bits));
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++)
      if (esp_qrcode_get_module(qr, x, y)) setup_qr::setDark(g_bits, n, x, y);
  g_pending = n;
}

}  // namespace

bool build() {
  g_modules = 0;
  g_pending = 0;
  const std::string text = setup_qr::payload(prov::deviceName(), PROV_POP, PROV_AP_PASS);
  bool ok = false;
  if (!text.empty()) {
    esp_qrcode_config_t cfg = {&copyModules, 10, ESP_QRCODE_ECC_LOW};
    // NOTE: the upstream qrcode component logs the encoded text with ESP_LOGI. That is suppressed only because
    // the prebuilt framework has CONFIG_LOG_MAXIMUM_LEVEL at ERROR. If the framework is ever rebuilt with INFO
    // logging, this payload (the setup codes) would be logged.
    ok = esp_qrcode_generate(&cfg, text.c_str()) == ESP_OK && g_pending > 0;
  }
  if (!ok) {
    Serial.println("panel: setup QR unavailable");
    return false;
  }
  g_modules = g_pending;
  Serial.printf("panel: setup QR version %d scale %d\n", (g_modules - 17) / 4, setup_qr::layout(g_modules).scale);
  return true;
}

int modules() { return g_modules; }
const uint8_t* bits() { return g_bits; }

}  // namespace setup_qr_hw
