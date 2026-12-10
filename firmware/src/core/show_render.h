#pragma once
#include <stdint.h>

// The setup show's picture: a record player that the first-time setup code swirls into, and later a
// sleeve that slides the album cover in. Pure drawing, no time, no Arduino; a state machine decides the
// numbers in Scene and calls renderRow for each of the 64 rows of a frame. Port of the look approved
// in docs/superpowers/specs/2026-12-10-setup-show-reference.html.
namespace show_render {

constexpr int W = 64, H = 64;

// Everything the renderer needs to draw one frame. Plain numbers, no time.
// Angles: 65536 per full turn, y pointing down (the sense of atan2(dy, dx)).
struct Scene {
  uint16_t swirl = 0;    // 0 = exactly the setup code; 256 = the record with no code left   (reference: p1)
  uint16_t angle = 0;    // record rotation, 65536 per turn                                  (th)
  uint16_t arcHead = 0;  // joining arc head position, 65536 per turn                        (t * 5.2 rad)
  uint8_t arc = 0;       // joining arc strength, 0 = none                                   (smooth((u-1)/0.8))
  uint8_t ring = 0;      // gold status ring strength                                        (1 - onl/1.1)
  uint8_t pulse = 0;     // online pulse strength                                            (1 - onl/0.9)
  uint8_t pulseR4 = 0;   // online pulse radius from the centre, quarter pixels              (10 + onl*26)
  uint8_t arm = 0;       // tonearm: 0 = parked, 255 = on the record                         (armP)
  uint8_t flash = 0;     // label flash                                                      (1 - lnk/0.5)
  uint8_t tap = 0;       // needle pulse strength                                            (1 - lnk/0.8)
  uint8_t tapR4 = 0;     // needle pulse radius from the needle tip, quarter pixels          (lnk*26)
  uint8_t sleeve = 0;    // cover's leading edge: 0 = no cover, 65 = cover fills the panel   (edge)
  uint8_t fade = 255;    // 255 = full, 0 = black (multiplies every pixel)
};

struct Source {
  const uint8_t* qrBits;     // setup_qr bit array; may be null when swirl == 256
  int qrModules;
  const uint16_t* cover565;  // 64x64 row-major; may be null when sleeve == 0
};

// Writes row y (0..63) as 64 RGB triples into rgb[192].
void renderRow(const Scene& s, const Source& src, int y, uint8_t* rgb);

// RGB565 -> 8-bit RGB exactly as the panel driver's MatrixPanel_I2S_DMA::color565to888 does
// (checked against ESP32-HUB75-MatrixPanel-DMA 3.1.3).
void rgb565to888(uint16_t c, uint8_t& r, uint8_t& g, uint8_t& b);

}  // namespace show_render
