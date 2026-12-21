// Flip: a split-flap bedside clock. The flaps drop one after another on the minute, and the stripe
// band fills with the seconds, then wipes clean. Port of the reference's faceFlip, flapImg and drawFlap.
#include <math.h>

#include "core/clock_draw.h"

namespace clock_draw {

namespace {

// ---- Levels and positions. Everything the look depends on is here, for tuning on the panel.
constexpr int DIGIT_X[4] = {1, 16, 34, 49};  // left edge of each flap
constexpr int FLAP_Y = 17;                   // top of the flaps
constexpr int FLAP_W = 14, FLAP_H = 25;
constexpr int FLAP_SPLIT = 12;               // the black row between the two halves
constexpr Col FLAP_TOP = {54, 40, 31};       // card colour above the split
constexpr Col FLAP_BOTTOM = {42, 31, 24};    // and below it
constexpr float DIGIT_LOWER = 0.84f;         // digit cream on the lower half, times CREAM
constexpr int GLYPH_X = 2, GLYPH_Y = 4;      // digit box inside the flap
constexpr int GLYPH_W = 10, GLYPH_H = 17, GLYPH_T = 3;
constexpr float FLIP_TIME = 0.5f;            // seconds for one flap to drop
constexpr float FLIP_STAGGER = 0.09f;        // seconds between flaps, the rightmost first
constexpr float FOLD_TOP_K0 = 0.5f, FOLD_TOP_K1 = 0.5f;          // falling top half: k0 + k1 * cos
constexpr float FOLD_BOTTOM_K0 = 0.6f, FOLD_BOTTOM_K1 = -0.4f;   // landing bottom half: k0 + k1 * cos

constexpr int DAY_X = 2, DAY_Y = 5;          // "MON 21"
constexpr float DAY_LEVEL = 0.55f;           // times CREAM
constexpr int TAG_RIGHT = 62, TAG_Y = 5;     // AM / PM, right-aligned so its last pixel is column 61
constexpr float TAG_LEVEL = 0.85f;           // times MUSTARD

constexpr int COLON_X = 31, COLON_Y0 = 25, COLON_Y1 = 33, COLON_SIZE = 2;
constexpr float BLINK_BASE = 0.3f, BLINK_DECAY = 3.f;  // alpha 0.3 + 0.7 * exp(-3 * frac)

constexpr int BAND_X = 4, BAND_W = 56;       // seconds band
constexpr int BAND_Y = 48, BAND_PITCH = 3;   // three stripes, each two rows, a blank row between
constexpr int BAND_SKEW = 2;                 // each stripe lags the one above by this many pixels
constexpr float BAND_DIM = 0.1f;             // unfilled stripe level
constexpr float WIPE_TIME = 0.7f;            // seconds the wipe takes at the start of a minute
constexpr Col BAND_COLS[3] = {ORANGE, MUSTARD, TEAL};

// Pixel (q, r) of the flap card showing digit d, given mrow, the digit's mask row for r (0 if none).
Col flapPixel(int r, int q, uint32_t mrow) {
  const bool side = q == 0 || q == FLAP_W - 1;
  const bool corner = side && (r == 0 || r == FLAP_H - 1);
  const bool notch = side && r >= FLAP_SPLIT - 1 && r <= FLAP_SPLIT + 1;
  if (corner || notch || r == FLAP_SPLIT) return BLACK;
  if (q >= GLYPH_X && q < GLYPH_X + GLYPH_W && (mrow >> (q - GLYPH_X) & 1u))
    return r < FLAP_SPLIT ? CREAM : sc(CREAM, DIGIT_LOWER);
  return r < FLAP_SPLIT ? FLAP_TOP : FLAP_BOTTOM;
}

// One flap at (x, y) turning from digit od to nd (-1 = blank card) as p goes 0..1.
void drawFlap(Row& row, int x, int y, int od, int nd, float p) {
  const int r = row.y - y;
  if (r < 0 || r >= FLAP_H) return;
  int src = p >= 1.f ? nd : od, sr = r;
  float k = 1.f;
  if (p > 0.f && p < 1.f) {
    // cos(p * pi), written so it is exactly 0 at p = 0.5 (float cosf(pi / 2) is slightly negative, which
    // would flip a half-way flap's bottom half where the reference's is not).
    const float co = sinf((0.5f - p) * PI_F);
    const float half = static_cast<float>(FLAP_SPLIT);
    if (r < FLAP_SPLIT) {  // the old top half folds down over the new top half
      const float hh = half * co;
      if (p < 0.5f && static_cast<float>(r) >= half - hh) {
        src = od;
        const int s = static_cast<int>(floorf((static_cast<float>(r) - (half - hh)) / hh * half));
        sr = s < FLAP_SPLIT - 1 ? s : FLAP_SPLIT - 1;
        k = FOLD_TOP_K0 + FOLD_TOP_K1 * co;
      } else {
        src = nd;
      }
    } else if (r > FLAP_SPLIT) {  // the new bottom half lands on the old bottom half
      const float hb = -half * co;
      const int rr = r - FLAP_SPLIT - 1;
      if (p >= 0.5f && static_cast<float>(rr) < hb) {
        src = nd;
        const int s = static_cast<int>(floorf(static_cast<float>(rr) / hb * half));
        sr = FLAP_SPLIT + 1 + (s < FLAP_SPLIT - 1 ? s : FLAP_SPLIT - 1);
        k = FOLD_BOTTOM_K0 + FOLD_BOTTOM_K1 * co;
      } else {
        src = od;
      }
    }
  }
  const uint32_t mrow = digitMask(src, GLYPH_W, GLYPH_H, GLYPH_T, false, sr - GLYPH_Y);
  for (int q = 0; q < FLAP_W; q++) setX(row, x + q, sc(flapPixel(sr, q, mrow), k));
}

}  // namespace

void drawFlip(Row& row, const FaceTime& t) {
  text(row, t.day, DAY_X, DAY_Y, sc(CREAM, DAY_LEVEL));
  const char* tag = t.h12 ? (t.pm ? "PM" : "AM") : "";
  text(row, tag, TAG_RIGHT - textW(tag), TAG_Y, sc(MUSTARD, TAG_LEVEL));
  for (int i = 0; i < 4; i++) drawFlap(row, DIGIT_X[i], FLAP_Y, t.pdigs[i], t.digs[i], change(t, i, FLIP_TIME, FLIP_STAGGER));
  const float blink = BLINK_BASE + (1.f - BLINK_BASE) * expf(-BLINK_DECAY * t.frac);
  rect(row, COLON_X, COLON_Y0, COLON_SIZE, COLON_SIZE, ORANGE, blink);
  rect(row, COLON_X, COLON_Y1, COLON_SIZE, COLON_SIZE, ORANGE, blink);

  // seconds: the stripe band fills across the minute, then wipes out as the flaps drop
  const int band = row.y - BAND_Y;
  if (band < 0 || band >= 3 * BAND_PITCH || band % BAND_PITCH == BAND_PITCH - 1) return;
  const int s = band / BAND_PITCH;
  const float fill = t.sm / 60.f * BAND_W;
  const float wipe = t.sm < WIPE_TIME ? BAND_W * smooth(t.sm / WIPE_TIME) : -1.f;
  for (int x = 0; x < BAND_W; x++) {
    float k = clamp01(fill - static_cast<float>(s * BAND_SKEW + x) + 0.5f);
    if (wipe >= 0.f) k = fmaxf(k, clamp01(static_cast<float>(x) - wipe - static_cast<float>(s * BAND_SKEW) + 0.5f));
    setX(row, BAND_X + x, mix(sc(BAND_COLS[s], BAND_DIM), BAND_COLS[s], k));
  }
}

}  // namespace clock_draw
