#include "core/show_render.h"

#include <math.h>
#include <stdlib.h>

#include "core/setup_qr.h"
#include "core/show_tables.h"

namespace show_render {

namespace {

// ---- Levels and shapes. Colours are 8-bit RGB as handed to the panel driver. Every number that the
// look depends on is here, so tuning on the panel (which reads dim greys darker than a monitor) touches
// only this block. Radii are in pixels from the panel centre (31.5, 31.5).
struct Rgb {
  uint8_t r, g, b;
};
constexpr Rgb ORANGE = {217, 98, 43};   // label, joining arc
constexpr Rgb MUSTARD = {224, 165, 38}; // label bar, status ring, online pulse
constexpr Rgb MARK = {70, 30, 12};      // small dark mark on the label
constexpr Rgb RIM = {78, 72, 64};       // lighter rim, radius 27..28
constexpr Rgb PIVOT = {120, 120, 120};  // tonearm pivot
constexpr Rgb HEADSHELL = {240, 232, 214};
constexpr Rgb ARM = {185, 180, 172};
constexpr Rgb CREAM = {255, 244, 226};  // sleeve's leading edge
constexpr Rgb TAP = {255, 220, 150};    // needle-drop pulse

constexpr int GROOVE_DIM = 16;     // every third ring
constexpr int GROOVE_BRIGHT = 40;  // the other rings
constexpr int GLINT_LEVEL = 95;    // fixed highlight, added to the grooves
constexpr int SHEEN_LEVEL = 26;    // faint turning highlight
constexpr int GROOVE_G = 238;      // groove tint: g = v * 238/256 (0.93)
constexpr int GROOVE_B = 215;      // b = v * 215/256 (0.84)
constexpr int FLASH_GAIN = 128;    // label flash: up to 1 + 128/256 times brighter

// Radius thresholds in quarter pixels (4 x the radius in pixels).
constexpr int R4_SPINDLE = 8;     // 2
constexpr int R4_LABEL = 36;      // 9
constexpr int R4_LABEL_EDGE = 40; // 10: dark gap between label and grooves
constexpr int R4_GROOVE = 108;    // 27
constexpr int R4_RIM = 112;       // 28
constexpr int R4_RING_IN = 116;   // 29
constexpr int R4_RING_OUT = 125;  // 31.2

constexpr float ARM_PIVOT_X = 60.f, ARM_PIVOT_Y = 3.f, ARM_LENGTH = 27.5f;
constexpr float ARM_PARKED_ANGLE = 1.6007963f;   // pi/2 + 0.03: straight down the right edge
constexpr float ARM_PLAYING_ANGLE = 2.1486983f;  // atan2(23, -15): needle on the grooves near (45, 26)
constexpr float PIVOT_R2 = 2.6f * 2.6f;
constexpr float HEAD_R2 = 2.1f * 2.1f;
constexpr float ARM_R2 = 0.85f * 0.85f;

constexpr int ARC_LEN = 69;  // joining arc length, 1.7 rad in 256-per-turn units

constexpr float SWIRL_TWIST = 5.5f;  // radians of twist at the centre at full progress
constexpr float SWIRL_ZOOM = 1.6f;
constexpr float SWIRL_REACH = 45.f;  // twist fades to nothing at this radius, pixels
constexpr float SWIRL_FADE_POW = 1.3f;

constexpr int PULSE_BAND = 24;  // pulse profiles are zero beyond this many quarter pixels

// ---- helpers
constexpr float TAU_F = 6.2831853f;

inline int mul255(int a, int b) { return (a * b + 127) / 255; }
inline int imin(int a, int b) { return a < b ? a : b; }
inline int imax(int a, int b) { return a > b ? a : b; }
// floor(sqrt(v)) by integer bit-by-bit root: used only for pixels inside the needle pulse's band.
inline uint32_t isqrt(uint32_t v) {
  uint32_t root = 0, bit = 1u << 30;
  while (bit > v) bit >>= 2;
  while (bit != 0) {
    if (v >= root + bit) {
      v -= root + bit;
      root = (root >> 1) + bit;
    } else {
      root >>= 1;
    }
    bit >>= 2;
  }
  return root;
}
inline float clamp01(float v) { return v < 0.f ? 0.f : v > 1.f ? 1.f : v; }

inline void put(uint8_t* o, int r, int g, int b, int fade) {
  r = imin(r, 255);
  g = imin(g, 255);
  b = imin(b, 255);
  if (fade != 255) {
    r = (r * (fade + 1)) >> 8;
    g = (g * (fade + 1)) >> 8;
    b = (b * (fade + 1)) >> 8;
  }
  o[0] = static_cast<uint8_t>(r);
  o[1] = static_cast<uint8_t>(g);
  o[2] = static_cast<uint8_t>(b);
}

}  // namespace

void rgb565to888(uint16_t c, uint8_t& r, uint8_t& g, uint8_t& b) {
  r = (c >> 8) & 0xf8;
  g = (c >> 3) & 0xfc;
  b = static_cast<uint8_t>(c << 3);
  r |= r >> 5;
  g |= g >> 6;
  b |= b >> 5;
}

void renderRow(const Scene& s, const Source& src, int y, uint8_t* rgb) {
  if (y < 0 || y >= H) return;
  const int fade = s.fade;
  const bool haveQr = src.qrBits != nullptr && src.qrModules > 0;
  const setup_qr::Layout ql = haveQr ? setup_qr::layout(src.qrModules) : setup_qr::Layout{1, 0, 0, 0};

  // Swirl at 0 is exactly the setup code, nothing else.
  if (s.swirl == 0) {
    for (int x = 0; x < W; x++) {
      int v = haveQr && setup_qr::lit(ql, src.qrBits, src.qrModules, x, y) ? 255 : 0;
      put(rgb + x * 3, v, v, v, fade);
    }
    return;
  }

  // ---- per-row set-up (once per call)
  const bool coverOk = s.sleeve > 0 && src.cover565 != nullptr;
  const int edge = coverOk ? s.sleeve : 0;
  const int coverShift = imax(0, W - edge);

  const float cy = static_cast<float>(y) - 31.5f;
  const float th = static_cast<float>(s.angle) * (TAU_F / 65536.f);
  const bool labelRow = cy > -9.5f && cy < 9.5f;
  float cosT = 1.f, sinT = 0.f;  // label turns with the record: rotate by -th
  if (labelRow) {
    cosT = cosf(th);
    sinT = -sinf(th);
  }
  const int th8 = s.angle;  // sheen index = ((a8 << 8) - angle) >> 8

  const float armP = static_cast<float>(s.arm) * (1.f / 255.f);
  const float armA = ARM_PARKED_ANGLE + (ARM_PLAYING_ANGLE - ARM_PARKED_ANGLE) * armP;
  const float tipX = ARM_PIVOT_X + ARM_LENGTH * cosf(armA);
  const float tipY = ARM_PIVOT_Y + ARM_LENGTH * sinf(armA);
  const float armVx = tipX - ARM_PIVOT_X, armVy = tipY - ARM_PIVOT_Y;
  const float armInvVv = 1.f / (armVx * armVx + armVy * armVy);
  const float armX0 = (tipX < ARM_PIVOT_X ? tipX : ARM_PIVOT_X) - 3.f;
  const float armX1 = (tipX > ARM_PIVOT_X ? tipX : ARM_PIVOT_X) + 3.f;
  const float armY0 = (tipY < ARM_PIVOT_Y ? tipY : ARM_PIVOT_Y) - 3.f;
  const float armY1 = (tipY > ARM_PIVOT_Y ? tipY : ARM_PIVOT_Y) + 3.f;
  const bool armRow = static_cast<float>(y) >= armY0 && static_cast<float>(y) <= armY1;
  const float fy = static_cast<float>(y);

  // needle-drop pulse: a ring about the needle tip
  const bool tapOn = s.tap > 0;
  const float tapR = static_cast<float>(s.tapR4) * 0.25f;
  const float tapLo = tapR > 6.f ? (tapR - 6.f) * (tapR - 6.f) : 0.f;
  const float tapHi = (tapR + 6.f) * (tapR + 6.f);
  const float tapDy2 = (fy - tipY) * (fy - tipY);

  const int head8 = ((s.arcHead + 128) >> 8) & 255;

  // swirl
  const bool swirling = s.swirl < 256;
  const float p1 = static_cast<float>(s.swirl) * (1.f / 256.f);
  const int reach4 = static_cast<int>(4.f * SWIRL_REACH);
  // twist in 1024-per-turn units, per quarter pixel short of the reach
  const float swirlK = p1 * p1 * SWIRL_TWIST * (1024.f / TAU_F) / static_cast<float>(reach4);
  const float swirlZoom = 1.f + p1 * SWIRL_ZOOM;
  const int swirlQ = swirling ? static_cast<int>(255.f * powf(1.f - p1, SWIRL_FADE_POW) + 0.5f) : 0;

  for (int x = 0; x < W; x++) {
    uint8_t* out = rgb + x * 3;

    // Sleeve: the cover slides in from the left behind a 1 px cream leading edge.
    if (x < edge - 1) {
      uint8_t cr, cg, cb;
      rgb565to888(src.cover565[y * W + imin(W - 1, x + coverShift)], cr, cg, cb);
      put(out, cr, cg, cb, fade);
      continue;
    }
    if (x < edge) {
      put(out, CREAM.r, CREAM.g, CREAM.b, fade);
      continue;
    }

    const int idx = y * W + x;
    const int r4 = show_tables::RADIUS4[idx];
    const int a8 = show_tables::ANGLE[idx];
    const float cx = static_cast<float>(x) - 31.5f;
    int r = 0, g = 0, b = 0;

    if (r4 < R4_SPINDLE) {
      // spindle hole
    } else if (r4 < R4_LABEL) {  // label, turning with the record
      const float lx = cx * cosT - cy * sinT;
      const float ly = cx * sinT + cy * cosT;
      r = ORANGE.r; g = ORANGE.g; b = ORANGE.b;
      if (fabsf(ly) < 1.3f && lx > 3.f && lx < 8.f) { r = MUSTARD.r; g = MUSTARD.g; b = MUSTARD.b; }
      if (fabsf(lx + 5.f) < 1.f && fabsf(ly) < 3.f) { r = MARK.r; g = MARK.g; b = MARK.b; }
      if (s.flash > 0) {
        const int mult = 256 + mul255(FLASH_GAIN, s.flash);
        r = imin(255, (r * mult) >> 8);
        g = imin(255, (g * mult) >> 8);
        b = imin(255, (b * mult) >> 8);
      }
    } else if (r4 < R4_LABEL_EDGE) {
      // dark gap
    } else if (r4 < R4_GROOVE) {  // grooves: rings, a fixed glint, a faint turning sheen
      int v = ((r4 >> 2) % 3 == 0) ? GROOVE_DIM : GROOVE_BRIGHT;
      v += mul255(show_tables::GLINT[a8], GLINT_LEVEL);
      v += mul255(show_tables::SHEEN[(((a8 << 8) - th8) >> 8) & 255], SHEEN_LEVEL);
      r = v;
      g = (v * GROOVE_G) >> 8;
      b = (v * GROOVE_B) >> 8;
    } else if (r4 < R4_RIM) {
      r = RIM.r; g = RIM.g; b = RIM.b;
    } else if (r4 >= R4_RING_IN && r4 < R4_RING_OUT) {  // status ring
      if (s.arc > 0) {  // joining: orange arc circling
        const int da = (a8 - head8) & 255;
        if (da < ARC_LEN) {
          const int k = mul255((ARC_LEN - da) * 255 / ARC_LEN, s.arc);
          r = mul255(ORANGE.r, k); g = mul255(ORANGE.g, k); b = mul255(ORANGE.b, k);
        }
      }
      if (s.ring > 0) {  // online: full gold ring, fading
        r += mul255(MUSTARD.r, s.ring); g += mul255(MUSTARD.g, s.ring); b += mul255(MUSTARD.b, s.ring);
      }
    }

    if (s.pulse > 0 && r4 > R4_LABEL) {  // online: gold pulse running outward from the label
      const int delta = abs(r4 - static_cast<int>(s.pulseR4));
      if (delta < PULSE_BAND) {
        const int rp = mul255(show_tables::PULSE_GAUSS[delta], s.pulse);
        r += mul255(MUSTARD.r, rp); g += mul255(MUSTARD.g, rp); b += mul255(MUSTARD.b, rp);
      }
    }

    if (tapOn) {  // needle down: a warm pulse from the needle tip
      const float ddx = static_cast<float>(x) - tipX;
      const float d2 = ddx * ddx + tapDy2;
      if (d2 >= tapLo && d2 <= tapHi) {
        // distance in quarter pixels = round(sqrt(16 * d2)), by integer root of 4 * (16 * d2)
        const uint32_t d16 = static_cast<uint32_t>(d2 * 16.f + 0.5f);
        const int dist4 = static_cast<int>((isqrt(4u * d16) + 1u) >> 1);
        const int delta = abs(dist4 - static_cast<int>(s.tapR4));
        if (delta < PULSE_BAND) {
          const int np = mul255(show_tables::TAP_GAUSS[delta], s.tap);
          r += mul255(TAP.r, np); g += mul255(TAP.g, np); b += mul255(TAP.b, np);
        }
      }
    }

    if (armRow) {  // tonearm: pivot, headshell, arm
      const float fx = static_cast<float>(x);
      if (fx >= armX0 && fx <= armX1) {
        const float wx = fx - ARM_PIVOT_X, wy = fy - ARM_PIVOT_Y;
        const float hx = fx - tipX, hy = fy - tipY;
        if (wx * wx + wy * wy < PIVOT_R2) {
          r = PIVOT.r; g = PIVOT.g; b = PIVOT.b;
        } else if (hx * hx + hy * hy < HEAD_R2) {
          r = HEADSHELL.r; g = HEADSHELL.g; b = HEADSHELL.b;
        } else {
          const float u = clamp01((wx * armVx + wy * armVy) * armInvVv);
          const float ex = wx - u * armVx, ey = wy - u * armVy;
          if (ex * ex + ey * ey < ARM_R2) { r = ARM.r; g = ARM.g; b = ARM.b; }
        }
      }
    }

    if (swirling) {
      r = (r * s.swirl) >> 8;
      g = (g * s.swirl) >> 8;
      b = (b * s.swirl) >> 8;
      if (haveQr) {  // the code twists and shrinks into the centre
        const int ai = static_cast<int>(swirlK * static_cast<float>(reach4 - imin(r4, reach4)));
        const float ca = show_tables::SINQ[ai + 256] * (1.f / 32767.f);
        const float sa = show_tables::SINQ[ai] * (1.f / 32767.f);
        const float qfx = 31.5f + (cx * ca - cy * sa) * swirlZoom + 0.5f;
        const float qfy = 31.5f + (cx * sa + cy * ca) * swirlZoom + 0.5f;
        if (qfx >= 0.f && qfy >= 0.f) {
          const int qx = static_cast<int>(qfx), qy = static_cast<int>(qfy);
          if (qx < W && qy < H && setup_qr::lit(ql, src.qrBits, src.qrModules, qx, qy)) {
            r = imax(r, swirlQ); g = imax(g, swirlQ); b = imax(b, swirlQ);
          }
        }
      }
    }

    put(out, r, g, b, fade);
  }
}

}  // namespace show_render
