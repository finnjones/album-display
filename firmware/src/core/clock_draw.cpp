#include "core/clock_draw.h"

namespace clock_draw {

namespace {

inline int imin(int a, int b) { return a < b ? a : b; }
inline int imax(int a, int b) { return a > b ? a : b; }

// A 3x5 glyph from the reference's 15-character string: bit r * 3 + q set when row r, column q is lit.
constexpr uint16_t glyph(const char* s) {
  uint16_t g = 0;
  for (int i = 0; i < 15; i++)
    if (s[i] == '1') g = static_cast<uint16_t>(g | (1u << i));
  return g;
}

constexpr uint16_t LETTERS[26] = {
    glyph("010101111101101"), glyph("110101110101110"), glyph("011100100100011"), glyph("110101101101110"),
    glyph("111100110100111"), glyph("111100110100100"), glyph("011100101101011"), glyph("101101111101101"),
    glyph("111010010010111"), glyph("001001001101010"), glyph("101101110101101"), glyph("100100100100111"),
    glyph("101111111101101"), glyph("110101101101101"), glyph("010101101101010"), glyph("110101110100100"),
    glyph("010101101111011"), glyph("110101110101101"), glyph("011100010001110"), glyph("111010010010010"),
    glyph("101101101101111"), glyph("101101101101010"), glyph("101101111111101"), glyph("101101010101101"),
    glyph("101101010010010"), glyph("111001010100111")};
constexpr uint16_t DIGITS[10] = {
    glyph("111101101101111"), glyph("010110010010111"), glyph("110001010100111"), glyph("110001010001110"),
    glyph("101101111001001"), glyph("111100110001110"), glyph("011100111101111"), glyph("111001010010010"),
    glyph("111101111101111"), glyph("111101111001110")};

uint16_t glyphOf(char ch) {
  if (ch >= 'A' && ch <= 'Z') return LETTERS[ch - 'A'];
  if (ch >= '0' && ch <= '9') return DIGITS[ch - '0'];
  return 0;
}

// Segments lit for each digit, as bits a = 1, b = 2, ... g = 64 (the reference's SEGS strings).
constexpr uint8_t SA = 1, SB = 2, SC = 4, SD = 8, SE = 16, SF = 32, SG = 64;
constexpr uint8_t SEGS[10] = {
    SA | SB | SC | SD | SE | SF,       // 0
    SB | SC,                           // 1
    SA | SB | SG | SE | SD,            // 2
    SA | SB | SG | SC | SD,            // 3
    SF | SG | SB | SC,                 // 4
    SA | SF | SG | SC | SD,            // 5
    SA | SF | SG | SE | SD | SC,       // 6
    SA | SB | SC,                      // 7
    SA | SB | SC | SD | SE | SF | SG,  // 8
    SA | SB | SC | SD | SF | SG};      // 9

// Bits x..x+ww-1 (clipped to the box width w) when row r falls in y..y+hh-1, else 0: one of the
// reference's R(x, y, ww, hh) rectangles, seen from row r.
uint32_t strip(int r, int w, int x, int y, int ww, int hh) {
  if (r < y || r >= y + hh) return 0;
  const int a = imax(x, 0), b = imin(x + ww, w);
  if (a >= b) return 0;
  const uint32_t hi = b >= 32 ? 0xFFFFFFFFu : ((1u << b) - 1u);
  return hi & ~((1u << a) - 1u);
}

}  // namespace

void rect(Row& row, int x, int y, int w, int h, Col c, float a) {
  if (row.y < y || row.y >= y + h) return;
  for (int i = x; i < x + w; i++) setX(row, i, c, a);
}

void rrect(Row& row, int x, int y, int w, int h, Col fill) { rrect(row, x, y, w, h, fill, fill); }

void rrect(Row& row, int x, int y, int w, int h, Col fill, Col edge) {
  const int j = row.y - y;
  if (j < 0 || j >= h) return;
  const bool cy = j == 0 || j == h - 1;
  for (int i = 0; i < w; i++) {
    const bool cx = i == 0 || i == w - 1;
    if (cx && cy) continue;
    setX(row, x + i, (cx || cy) ? edge : fill);
  }
}

void disc(Row& row, float cx, float cy, float r, Col c, float a) {
  if (row.y < static_cast<int>(floorf(cy - r - 1.f)) || row.y > static_cast<int>(ceilf(cy + r + 1.f))) return;
  const float dy = static_cast<float>(row.y) - cy;
  const int x1 = static_cast<int>(ceilf(cx + r + 1.f));
  for (int x = static_cast<int>(floorf(cx - r - 1.f)); x <= x1; x++) {
    const float k = clamp01(r - hypotf(static_cast<float>(x) - cx, dy) + 0.5f);
    if (k > 0.f) setX(row, x, c, a * k);
  }
}

void line(Row& row, float x0, float y0, float x1, float y1, float w, Col c, float a) {
  const float m = w / 2.f + 1.f;
  if (row.y < static_cast<int>(floorf(fminf(y0, y1) - m)) || row.y > static_cast<int>(ceilf(fmaxf(y0, y1) + m)))
    return;
  const float vx = x1 - x0, vy = y1 - y0, len2 = vx * vx + vy * vy;
  const float inv = 1.f / (len2 != 0.f ? len2 : 1.f);
  const float dy = static_cast<float>(row.y) - y0;
  const int xe = static_cast<int>(ceilf(fmaxf(x0, x1) + m));
  for (int x = static_cast<int>(floorf(fminf(x0, x1) - m)); x <= xe; x++) {
    const float dx = static_cast<float>(x) - x0;
    const float u = clamp01((dx * vx + dy * vy) * inv);
    const float k = clamp01(w / 2.f - hypotf(dx - u * vx, dy - u * vy) + 0.5f);
    if (k > 0.f) setX(row, x, c, a * k);
  }
}

void text(Row& row, const char* s, int x, int y, Col c, float a) {
  const int r = row.y - y;
  if (r < 0 || r >= 5) return;
  for (; *s != '\0'; s++, x += 4) {
    const unsigned bits = (glyphOf(*s) >> (r * 3)) & 7u;
    for (int q = 0; q < 3; q++)
      if (bits >> q & 1u) setX(row, x + q, c, a);
  }
}

uint32_t digitMask(int d, int w, int h, int t, bool seg, int r) {
  if (d < 0 || d > 9 || r < 0 || r >= h || w <= 0 || w > 32) return 0;
  const uint8_t on = SEGS[d];
  const int mid = (h - t) / 2;  // floor: h >= t in every use
  uint32_t m = 0;
  if (seg) {
    if (on & SA) m |= strip(r, w, t, 0, w - 2 * t, t);
    if (on & SG) m |= strip(r, w, t, mid, w - 2 * t, t);
    if (on & SD) m |= strip(r, w, t, h - t, w - 2 * t, t);
    if (on & SF) m |= strip(r, w, 0, 1, t, mid - 1);
    if (on & SB) m |= strip(r, w, w - t, 1, t, mid - 1);
    if (on & SE) m |= strip(r, w, 0, mid + t, t, h - 1 - mid - t);
    if (on & SC) m |= strip(r, w, w - t, mid + t, t, h - 1 - mid - t);
  } else if (d == 1) {
    const int sx = (w - t) / 2 + 1;
    m |= strip(r, w, sx, 0, t, h);
    m |= strip(r, w, sx - 2, 1, 2, t - 1);
  } else {
    if (on & SA) m |= strip(r, w, 0, 0, w, t);
    if (on & SG) m |= d == 3 ? strip(r, w, 2, mid, w - 2, t) : strip(r, w, 0, mid, w, t);
    if (on & SD) m |= strip(r, w, 0, h - t, w, t);
    if (on & SF) m |= strip(r, w, 0, 0, t, mid + t);
    if (on & SB) m |= strip(r, w, w - t, 0, t, mid + t);
    if (on & SE) m |= strip(r, w, 0, mid, t, h - mid);
    if (on & SC) m |= strip(r, w, w - t, mid, t, h - mid);
    if (r == 0 || r == h - 1) m &= ~(1u | (1u << (w - 1)));  // rounded outer corners
  }
  return m;
}

}  // namespace clock_draw
