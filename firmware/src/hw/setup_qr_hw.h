#pragma once
#include <stdint.h>

// First-time setup QR, encoded once at boot (after prov::begin()) into a module bit array.
namespace setup_qr_hw {

// Returns false, and modules() returns 0, when the payload is empty or encoding fails.
bool build();
int modules();            // side length in modules, 0 when unavailable
const uint8_t* bits();    // row-major bit array for setup_qr::lit

}  // namespace setup_qr_hw
