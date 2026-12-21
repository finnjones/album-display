#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "core/clock_render.h"

// The faces' drawing kit: row-clipped equivalents of the look reference's helpers
// (docs/superpowers/specs/2026-12-21-off-mode-clock-mockups.html, between FACES-BEGIN and FACES-END).
//
// The reference draws whole shapes, in order, into a 64x64 float frame. Here a face is called once per
// row with a Row target and runs the same draw calls in the same order; every primitive touches only
// the pixels of that row, so each row comes out as the reference's frame would have it. Keep per-row
// work cheap: test y before looping over x.
//
// Coordinates: x right, y down, pixel (0,0) top left, 64x64. Colours are floats on the reference's
// 0..255 scale; a pixel may go above 255 (by add) and is clamped and rounded only when the row is
// written out. "Overwrite" primitives (set and everything built on it) replace the pixel when the
// alpha a >= 1, blend p += (c - p) * a when 0 < a < 1, and do nothing when a <= 0, as the reference's
// set does. "Add" primitives add c * k.
//
// Internal to clock_render and the clock_face_*.cpp files.
namespace clock_draw {

using clock_render::H;
using clock_render::W;

struct Col {
  float r, g, b;
};

// The reference's palette.
constexpr Col BLACK = {0, 0, 0};
constexpr Col CREAM = {243, 230, 204};
constexpr Col ORANGE = {217, 98, 43};
constexpr Col MUSTARD = {224, 165, 38};
constexpr Col TEAL = {111, 179, 170};
constexpr Col BROWN = {74, 44, 23};
constexpr Col BROWN2 = {122, 74, 34};

constexpr float PI_F = 3.14159265f;
constexpr float TAU_F = 6.2831853f;

// ---- the reference's small maths helpers
inline float clamp01(float v) { return v < 0.f ? 0.f : v > 1.f ? 1.f : v; }
inline float smooth(float v) {  // smoothstep of v clamped to 0..1
  v = clamp01(v);
  return v * v * (3.f - 2.f * v);
}
inline float lerp(float a, float b, float p) { return a + (b - a) * p; }
inline Col mix(Col a, Col b, float p) { return {lerp(a.r, b.r, p), lerp(a.g, b.g, p), lerp(a.b, b.b, p)}; }
inline Col sc(Col c, float k) { return {c.r * k, c.g * k, c.b * k}; }  // scale a colour
inline float backOut(float x) {  // overshooting ease, 0..1 -> 0..1
  x = clamp01(x) - 1.f;
  return 1.f + 2.70158f * x * x * x + 1.70158f * x * x;
}
inline int roundi(float v) { return static_cast<int>(floorf(v + 0.5f)); }  // JavaScript's Math.round

// ---- the row target
// One row of the frame being drawn: y is its row (0..63), px its 64 RGB float triples, black (0) at the
// start of every row.
struct Row {
  int y;
  float* px;
};

// Overwrite pixel (x, row.y) with c at alpha a; integer x, ignored outside 0..63. For faces that loop
// over the pixels of the row themselves (the reference's set(fb, x, y, ...) with y the current row).
inline void setX(Row& row, int x, Col c, float a = 1.f) {
  if (x < 0 || x >= W) return;
  float* p = row.px + x * 3;
  if (a >= 1.f) {
    p[0] = c.r; p[1] = c.g; p[2] = c.b;
  } else if (a > 0.f) {
    p[0] += (c.r - p[0]) * a; p[1] += (c.g - p[1]) * a; p[2] += (c.b - p[2]) * a;
  }
}
// Add c * k to pixel (x, row.y); integer x, ignored outside 0..63 or when k <= 0.
inline void addX(Row& row, int x, Col c, float k) {
  if (x < 0 || x >= W || k <= 0.f) return;
  float* p = row.px + x * 3;
  p[0] += c.r * k; p[1] += c.g * k; p[2] += c.b * k;
}

// set: overwrite pixel (round(x), round(y)) with c at alpha a. Only acts when round(y) is the row.
inline void set(Row& row, float x, float y, Col c, float a = 1.f) {
  if (roundi(y) == row.y) setX(row, roundi(x), c, a);
}
// add: add c * k to pixel (x, y); integer coordinates (the reference does not round here).
inline void add(Row& row, int x, int y, Col c, float k) {
  if (y == row.y) addX(row, x, c, k);
}

// rect: overwrite the w x h block with top left (x, y), i.e. columns x..x+w-1 and rows y..y+h-1, at alpha a.
void rect(Row& row, int x, int y, int w, int h, Col c, float a = 1.f);
// rrect: the w x h block at (x, y) with its four corner pixels left out (a rounded box), opaque. The
// one-pixel border is drawn in edge, the inside in fill; the first form draws all of it in fill.
void rrect(Row& row, int x, int y, int w, int h, Col fill);
void rrect(Row& row, int x, int y, int w, int h, Col fill, Col edge);
// disc: antialiased filled circle centred on (cx, cy) with radius r; pixel (x, y) gets alpha
// a * clamp01(r - distance + 0.5) (overwrite blend), pixels at alpha 0 untouched.
void disc(Row& row, float cx, float cy, float r, Col c, float a = 1.f);
// line: antialiased segment (x0, y0)-(x1, y1) of width w with round ends; pixel alpha
// a * clamp01(w / 2 - distance to the segment + 0.5) (overwrite blend).
void line(Row& row, float x0, float y0, float x1, float y1, float w, Col c, float a = 1.f);

// ---- 3x5 text: A-Z and 0-9; any other character (a space) draws nothing but still takes its cell.
// text: string s with its first glyph's top left at (x, y), glyphs 3 wide on a pitch of 4, rows y..y+4,
// overwrite at alpha a.
void text(Row& row, const char* s, int x, int y, Col c, float a = 1.f);
// textW: width in pixels of s as text draws it (4 per character less 1; -1 for "", as the reference).
inline int textW(const char* s) { return static_cast<int>(strlen(s)) * 4 - 1; }

// ---- big digits, built from seven strokes (the reference's digitMask). seg = false: chunky joined block
// numerals; seg = true: LED segments. d is 0..9 (anything else is blank), the box is w x h pixels (w up
// to 32) with strokes t thick.
// digitMask: row r (0..h-1) of the digit as bits, bit q set when column q is lit; 0 outside the box.
uint32_t digitMask(int d, int w, int h, int t, bool seg, int r);

// drawDigit: digit d (-1 = nothing) in its w x h box with top left (x, y); lit pixel (q, r) of the box is
// overwritten with colFn(r, q) at alpha a. colFn is any callable Col(int r, int q).
template <class ColFn>
void drawDigit(Row& row, int d, int x, int y, int w, int h, int t, bool seg, ColFn colFn, float a = 1.f) {
  const int r = row.y - y;
  if (d < 0 || r < 0 || r >= h) return;
  const uint32_t m = digitMask(d, w, h, t, seg, r);
  for (int q = 0; q < w; q++)
    if (m >> q & 1u) setX(row, x + q, colFn(r, q), a);
}

// rollDigit: block digit (seg = false) changing from od to nd (-1 = blank) as p goes 0..1. The old digit
// slides up out of its w x h box at (x, y) while the new one follows it in, 3 blank rows behind; lit
// pixel (q, r) of the box is overwritten (opaque) with colFn(r, q). Nothing is drawn outside the box.
template <class ColFn>
void rollDigit(Row& row, int od, int nd, float p, int x, int y, int w, int h, int t, ColFn colFn) {
  const int r = row.y - y;
  if (r < 0 || r >= h) return;
  const int span = h + 3, off = roundi(smooth(p) * span);
  const int so = r + off, sn = r + off - span;
  uint32_t m = 0;
  if (od >= 0 && so < h) m |= digitMask(od, w, h, t, false, so);
  if (nd >= 0 && sn >= 0 && sn < h) m |= digitMask(nd, w, h, t, false, sn);
  for (int q = 0; q < w; q++)
    if (m >> q & 1u) setX(row, x + q, colFn(r, q));
}

// ---- time, as the reference's context (ctxFromFields) holds it. Worked out once per renderRow call.
struct FaceTime {
  uint8_t hour, minute;  // local, 0-23 and 0-59
  bool h12;              // 12-hour display
  bool pm;               // hour >= 12
  float sm;              // seconds into the minute, with the milliseconds (0..60)
  float sh;              // seconds into the hour (0..3600)
  float frac;            // fraction of the current second (0..1)
  uint32_t dayMs;        // milliseconds since midnight; beyond float precision: reduce it in integers first
  float sideSec;         // seconds into the 12-hour half day (0..43200)
  int8_t digs[4];        // the digits shown now, -1 = blank (see clock_render::timeDigits)
  int8_t pdigs[4];       // the digits of the minute before
  char day[8];           // weekday and day of the month, e.g. "MON 21"
};

// Pixels to shift left so a time whose first digit is blank sits in the middle (pitch = digit width +
// gap). It eases across in the first 0.45 s of a minute when the hour gains or loses its first digit.
inline int lead(const FaceTime& t, int pitch) {
  const float now = t.digs[0] < 0 ? 1.f : 0.f, was = t.pdigs[0] < 0 ? 1.f : 0.f;
  return roundi(lerp(was, now, smooth(t.sm / 0.45f)) * static_cast<float>(pitch) / 2.f);
}
// Progress 0..1 of digit i's change animation at the start of a minute (1 when it did not change).
// Digit i starts (3 - i) * stagger seconds into the minute and takes dur seconds.
inline float change(const FaceTime& t, int i, float dur, float stagger) {
  if (t.digs[i] == t.pdigs[i]) return 1.f;
  return clamp01((t.sm - static_cast<float>(3 - i) * stagger) / dur);
}

// ---- the faces, one per clock_face_<name>.cpp. A face draws its part of row.y and nothing else.
void drawFlip(Row& row, const FaceTime& t);
void drawRecord(Row& row, const FaceTime& t);
void drawTape(Row& row, const FaceTime& t);
void drawHifi(Row& row, const FaceTime& t);
void drawSunset(Row& row, const FaceTime& t);

}  // namespace clock_draw
