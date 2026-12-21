// Long player: the setup show's record, turning once a minute, with the clock hands over it. Port of the
// reference's faceRecord.
#include <math.h>

#include "core/clock_draw.h"

namespace clock_draw {

namespace {

// ---- Levels and positions. Everything the look depends on is here, for tuning on the panel.
constexpr float CENTRE = 31.5f;
constexpr float SPINDLE_R = 2.f;                     // nothing inside this
constexpr float LABEL_R = 9.f;                       // label out to here, then a gap to GROOVE_R0
constexpr float GROOVE_R0 = 10.f, GROOVE_R1 = 27.f;  // grooved vinyl
constexpr float RIM_R = 28.f;                        // one-pixel rim, 27 to 28
constexpr Col RIM = {78, 72, 64};
constexpr float TRAIL_R0 = 29.f, TRAIL_R1 = 31.2f;   // orange comet trail round the edge
constexpr float TRAIL_SPAN = 1.1f;                   // radians behind the second marker

constexpr Col LABEL_HOLE = {70, 30, 12};             // the label's dark patch
constexpr float LABEL_STRIPE_W = 1.3f;               // mustard stripe half-width, across the pointer
constexpr float LABEL_STRIPE_X0 = 3.f, LABEL_STRIPE_X1 = 8.f;
constexpr float LABEL_HOLE_X = -5.f, LABEL_HOLE_HX = 1.f, LABEL_HOLE_HY = 3.f;  // patch centre and half-sizes

constexpr float GROOVE_DARK = 12.f, GROOVE_LIGHT = 30.f;  // base level; every third ring is the dark one
constexpr int GROOVE_PITCH = 3;
constexpr float GLINT_PHASE = 0.9f;                  // radians; fixed glint shape on the turning record
constexpr float GLINT_GAIN = 80.f;                   // glint level, power GLINT_POW (16: four squarings)
constexpr float SHEEN_GAIN = 22.f;                   // sheen riding with the second marker, power 6
constexpr float GROOVE_G = 0.93f, GROOVE_B = 0.84f;  // warm tint of the grooves

constexpr float RIPPLE_TIME = 1.8f;                  // seconds the ripple takes, from the top of the hour
constexpr float RIPPLE_R0 = 10.f, RIPPLE_SPAN = 26.f;  // ring runs from R0 to R0 + SPAN
constexpr float RIPPLE_SIGMA2 = 4.f;                 // exp(-d^2 / this)

constexpr float MARK_R = 30.f;                       // hour marks on this circle
constexpr float MARK_BIG_R = 1.0f, MARK_SMALL_R = 0.55f;
constexpr float MARK_SMALL_LEVEL = 0.6f;             // times CREAM; quarter marks are MUSTARD

constexpr float BOUNCE_TIME = 0.6f;                  // seconds the minute hand overshoots for
constexpr float HAND_START = 11.5f;
constexpr float HOUR_END = 18.5f, HOUR_W = 2.6f;     // hour hand (MUSTARD)
constexpr float MIN_END = 25.5f, MIN_W = 1.5f;       // minute hand (CREAM)
constexpr float SHADOW_BACK = 0.5f, SHADOW_FWD = 0.7f, SHADOW_WIDEN = 2.f, SHADOW_ALPHA = 0.8f;

// sin and cos of the twelve hour marks, h * 30 degrees from 12 o'clock clockwise.
constexpr float MARK_SIN[12] = {0.f, 0.5f, 0.8660254f, 1.f, 0.8660254f, 0.5f, 0.f, -0.5f, -0.8660254f, -1.f, -0.8660254f, -0.5f};
constexpr float MARK_COS[12] = {1.f, 0.8660254f, 0.5f, 0.f, -0.5f, -0.8660254f, -1.f, -0.8660254f, -0.5f, 0.f, 0.5f, 0.8660254f};

inline float sqr(float v) { return v * v; }

// One clock hand: a dark shadow stroke under a coloured one, from r0 to r1 along angle ang.
void hand(Row& row, float ang, float r0, float r1, float w, Col col) {
  const float ux = cosf(ang), uy = sinf(ang);
  line(row, CENTRE + ux * (r0 - SHADOW_BACK), CENTRE + uy * (r0 - SHADOW_BACK), CENTRE + ux * (r1 + SHADOW_FWD),
       CENTRE + uy * (r1 + SHADOW_FWD), w + SHADOW_WIDEN, BLACK, SHADOW_ALPHA);
  line(row, CENTRE + ux * r0, CENTRE + uy * r0, CENTRE + ux * r1, CENTRE + uy * r1, w, col);
}

}  // namespace

void drawRecord(Row& row, const FaceTime& t) {
  const float th = t.sm / 60.f * TAU_F - PI_F / 2.f, cs = cosf(th), sn = sinf(th);
  const float q = t.sh < RIPPLE_TIME ? t.sh / RIPPLE_TIME : -1.f;
  const float dy = static_cast<float>(row.y) - CENTRE;
  const float glintC = cosf(GLINT_PHASE), glintS = sinf(GLINT_PHASE);

  // The record: every pixel in the reference's if-chain, then the ripple added on top.
  const bool onRecord = fabsf(dy) < TRAIL_R1;
  if (onRecord || q >= 0.f) {
    const float ringC = RIPPLE_R0 + q * RIPPLE_SPAN;
    for (int x = 0; x < W; x++) {
      const float dx = static_cast<float>(x) - CENTRE;
      const float r2 = dx * dx + dy * dy;
      if (!(q >= 0.f) && r2 >= TRAIL_R1 * TRAIL_R1) continue;
      const float r = sqrtf(r2);
      bool lit = false;
      Col col = BLACK;
      if (r < SPINDLE_R) {
      } else if (r < LABEL_R) {
        const float lx = dx * cs + dy * sn, ly = -dx * sn + dy * cs;
        col = ORANGE;
        if (fabsf(ly) < LABEL_STRIPE_W && lx > LABEL_STRIPE_X0 && lx < LABEL_STRIPE_X1) col = MUSTARD;
        if (fabsf(lx - LABEL_HOLE_X) < LABEL_HOLE_HX && fabsf(ly) < LABEL_HOLE_HY) col = LABEL_HOLE;
        lit = true;
      } else if (r < GROOVE_R0) {
      } else if (r < GROOVE_R1) {
        float v = static_cast<int>(r) % GROOVE_PITCH == 0 ? GROOVE_DARK : GROOVE_LIGHT;
        // cos(a + phase) and cos(a - th) from dx, dy directly: no atan2 per pixel
        const float inv = 1.f / r;
        const float g = fabsf((dx * glintC - dy * glintS) * inv), g2 = g * g, g4 = g2 * g2, g8 = g4 * g4;
        const float sh = fmaxf(0.f, (dx * cs + dy * sn) * inv), sh2 = sh * sh;
        v += g8 * g8 * GLINT_GAIN + sh2 * sh2 * sh2 * SHEEN_GAIN;
        col = {v, v * GROOVE_G, v * GROOVE_B};
        lit = true;
      } else if (r < RIM_R) {
        col = RIM;
        lit = true;
      } else if (r >= TRAIL_R0 && r < TRAIL_R1) {
        float da = th - atan2f(dy, dx);
        while (da < 0.f) da += TAU_F;
        while (da >= TAU_F) da -= TAU_F;
        if (da < TRAIL_SPAN) {
          const float kk = 1.f - da / TRAIL_SPAN;
          col = sc(ORANGE, kk * kk);
          lit = true;
        }
      }
      if (lit) setX(row, x, col);
      if (q >= 0.f && r > GROOVE_R0 - 1.f) {
        const float d2 = sqr(r - ringC);
        if (d2 < 16.f * RIPPLE_SIGMA2) addX(row, x, MUSTARD, (1.f - q) * expf(-d2 / RIPPLE_SIGMA2));
      }
    }
  }

  // hour marks: the quarters mustard and bigger
  for (int h = 0; h < 12; h++) {
    const float mx = CENTRE + MARK_R * MARK_SIN[h], my = CENTRE - MARK_R * MARK_COS[h];
    if (fabsf(my - static_cast<float>(row.y)) > MARK_BIG_R + 1.5f) continue;
    if (h % 3 == 0) disc(row, mx, my, MARK_BIG_R, MUSTARD);
    else disc(row, mx, my, MARK_SMALL_R, sc(CREAM, MARK_SMALL_LEVEL));
  }

  // hands; the minute hand overshoots as the minute turns
  const float mEff = static_cast<float>(t.minute) + (t.sm < BOUNCE_TIME ? backOut(t.sm / BOUNCE_TIME) - 1.f : 0.f);
  const float am = mEff / 60.f * TAU_F - PI_F / 2.f;
  const float ahr = (static_cast<float>(t.hour % 12) + mEff / 60.f) / 12.f * TAU_F - PI_F / 2.f;
  hand(row, ahr, HAND_START, HOUR_END, HOUR_W, MUSTARD);
  hand(row, am, HAND_START, MIN_END, MIN_W, CREAM);
}

}  // namespace clock_draw
