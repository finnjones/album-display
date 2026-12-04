#pragma once
#include <stddef.h>
#include <stdint.h>

#include <string>

// First-time setup QR: what it encodes and where it sits on the 64x64 panel. Pure logic, no
// Arduino. The QR encoding itself happens on the device; this only builds the payload and maps
// panel pixels to module bits.
namespace setup_qr {

constexpr int MAX_MODULES = 57;  // QR version 10
constexpr size_t BITS_BYTES = (MAX_MODULES * MAX_MODULES + 7) / 8;

// "AD1;<4-char suffix>;<setupCode>;<apPassword>", or "" when deviceName is not "AlbumDisplay-"
// plus exactly 4 characters, a field is empty, or a field contains ';'.
std::string payload(const std::string& deviceName, const std::string& setupCode, const std::string& apPassword);

// Panel placement of an n-module code: integer scale, top-left pixel of the code, and the square
// (quietStart, quietSide) that includes the quiet zone, clipped to the panel.
struct Layout {
  int scale;
  int origin;
  int quietStart;
  int quietSide;
};
Layout layout(int modules);

// Marks module (x, y) dark in a row-major bit array (index y * modules + x).
void setDark(uint8_t* bits, int modules, int x, int y);

// Whether panel pixel (px, py), 0..63, is lit: the quiet zone is lit, dark modules are not.
bool lit(const Layout& l, const uint8_t* bits, int modules, int px, int py);

}  // namespace setup_qr
