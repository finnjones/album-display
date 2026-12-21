// Mixtape: a cassette whose tape winds from the left reel to the right across the hour, rewinds on the hour
// and turns over at noon and midnight, with rolling digits below. Port of the reference's faceTape.
//
// The reference draws the cassette into a second 64x64 buffer and resamples it sideways for the turn-over.
// The turn-over only squashes horizontally, so a row maps to the same row: the cassette's row is drawn
// into a second float row on the stack and resampled into the frame's row, each output pixel mapped back
// to its source column.
#include <math.h>
#include <stdio.h>

#include "core/clock_draw.h"

namespace clock_draw {

namespace {

// ---- Levels and positions. Everything the look depends on is here, for tuning on the panel.
constexpr int CASSETTE_ROWS = 43;                      // rows 0..42 hold the cassette (the turned buffer)
constexpr Col SHELL = {34, 25, 19};                    // cassette body
constexpr float SHELL_EDGE = 0.5f;                     // times CREAM
constexpr float LABEL_LEVEL = 0.6f;                    // paper label, times CREAM
constexpr float TEAL_LEVEL = 0.8f;                     // third label stripe, times TEAL
constexpr Col INK = {16, 8, 4};                        // lettering on the label
constexpr Col WINDOW = {5, 4, 3};                      // tape window
constexpr float WINDOW_EDGE = 0.35f;                   // times CREAM
constexpr Col BASE = {48, 35, 27};                     // lower trapezoid, drawn as a box
constexpr float BASE_EDGE = 0.3f;                      // times CREAM
constexpr float SCREW_LEVEL = 0.45f;                   // corner screws, times CREAM

constexpr float REEL_CY = 27.f;
constexpr float REEL_LX = 22.5f, REEL_RX = 40.5f;
constexpr float PACK_FULL = 8.5f, PACK_EMPTY = 4.f;    // pack radius when full / when empty (hub)
constexpr float PACK_SWING = 4.5f;                     // radius change across the hour
constexpr float WIND_K = 2.75f * 3600.f / 4.5f;        // log-integral angle gain
constexpr float REWIND_TIME = 2.4f;                    // seconds the rewind takes, from the top of the hour
constexpr float REWIND_SPIN = 50.f;                    // radians of spool turn during the rewind
constexpr float HUB_R = 1.2f, SPOKE_R = 3.3f;          // black hole, then the toothed hub, then tape
constexpr float SPOKE_THRESH = 0.35f;                  // cos(3 * angle) above this is a dark tooth
constexpr Col TOOTH = {44, 30, 20};
constexpr float SPOKE_LIGHT = 0.8f;                    // times CREAM
constexpr Col TAPE = {104, 64, 36};
constexpr float TAPE_ALT = 0.8f;                       // every other ring of tape

constexpr float FLIP_TIME = 1.2f;                      // seconds the turn-over takes (from sideSec 0)
constexpr float FLIP_MIN_SX = 0.02f;
constexpr double FLIP_TIME_D = 1.2, FLIP_MIN_SX_D = 0.02;  // the same, for the double tie path                   // narrowest the cassette gets edge-on
constexpr float FLIP_DIM_BASE = 0.45f, FLIP_DIM_GAIN = 0.55f;  // brightness while turned: base + gain * width
constexpr float FLIP_CENTRE = 31.5f;
// When the turned cassette's source column falls on (or within FLIP_TIE_WINDOW of) a half pixel, which
// happens for a hair of time around a third of the way through (cos = 1/2), which way Math.round goes in the
// reference depends on its double-precision rounding noise. Float cannot know that, so those pixels (and
// only those) are mapped in double, exactly as the reference does. Everywhere else float is plenty.
constexpr float FLIP_TIE_WINDOW = 1e-4f;

constexpr int DIGIT_X[4] = {8, 19, 36, 47};
constexpr int DIGIT_Y = 46, DIGIT_W = 9, DIGIT_H = 15, DIGIT_T = 3;
constexpr int DIGIT_PITCH = 11;                        // for the lead() shift
constexpr float DIGIT_GRAD_ROWS = 14.f;                // MUSTARD at the top to ORANGE at this row
constexpr float ROLL_DUR = 0.45f, ROLL_STAGGER = 0.07f;
constexpr int COLON_X = 31, COLON_Y0 = 50, COLON_Y1 = 55, COLON_H = 2;
constexpr float COLON_GRAD0 = 4.f, COLON_GRAD1 = 9.f;
constexpr float BLINK_BASE = 0.3f, BLINK_GAIN = 0.7f, BLINK_RATE = 3.f;

// The cassette's row y (0..42) into row t. Everything the reference draws into its second buffer, in order.
void drawCassetteRow(Row& t, const FaceTime& tm, bool sideB, float rew) {
  const int y = t.y;
  if (y < 2 || y > 40) return;  // the body spans rows 2..40; nothing else is outside it
  rrect(t, 2, 2, 60, 39, SHELL, sc(CREAM, SHELL_EDGE));
  rect(t, 6, 5, 52, 7, sc(CREAM, LABEL_LEVEL));
  rect(t, 6, 12, 52, 2, ORANGE);
  rect(t, 6, 14, 52, 2, MUSTARD);
  rect(t, 6, 16, 52, 2, sc(TEAL, TEAL_LEVEL));
  if (y >= 6 && y <= 10) {
    char side[8];
    snprintf(side, sizeof side, "SIDE %c", sideB ? 'B' : 'A');
    text(t, side, 8, 6, INK);
    text(t, tm.day, 56 - textW(tm.day), 6, INK);
  }
  rrect(t, 13, 21, 38, 13, WINDOW, sc(CREAM, WINDOW_EDGE));

  // tape packs: the left one empties and the right one fills across the hour
  if (y >= 22 && y <= 32) {
    const float u = rew >= 0.f ? 1.f - smooth(rew) : tm.sh / 3600.f;
    const float spin = rew >= 0.f ? -smooth(rew) * REWIND_SPIN : 0.f;
    const float rad[2] = {PACK_FULL - PACK_SWING * u, PACK_EMPTY + PACK_SWING * u};
    const float cx[2] = {REEL_LX, REEL_RX};
    const float ang[2] = {-WIND_K * logf(rad[0] / PACK_FULL) + spin, WIND_K * logf(rad[1] / PACK_EMPTY) + spin};
    const float dy = static_cast<float>(y) - REEL_CY;
    for (int n = 0; n < 2; n++) {
      for (int x = 14; x <= 49; x++) {
        const float dx = static_cast<float>(x) - cx[n];
        const float r = sqrtf(dx * dx + dy * dy);
        if (r > rad[n] + 0.5f) continue;
        Col col;
        if (r < HUB_R) col = BLACK;
        else if (r < SPOKE_R) col = cosf(3.f * (atan2f(dy, dx) + ang[n])) > SPOKE_THRESH ? TOOTH : sc(CREAM, SPOKE_LIGHT);
        else col = sc(TAPE, (static_cast<int>(r) & 1) ? TAPE_ALT : 1.f);
        setX(t, x, col, clamp01(rad[n] - r + 0.5f));
      }
    }
  }

  rrect(t, 14, 35, 36, 5, BASE, sc(CREAM, BASE_EDGE));
  static const int HOLES[4] = {19, 26, 37, 44};
  if (y == 37)
    for (int hx : HOLES) setX(t, hx, BLACK);
  disc(t, 31.5f, 37.f, 1.f, BLACK);
  const Col screw = sc(CREAM, SCREW_LEVEL);
  set(t, 4.f, 4.f, screw);
  set(t, 59.f, 4.f, screw);
  set(t, 4.f, 38.f, screw);
  set(t, 59.f, 38.f, screw);
}

}  // namespace

void drawTape(Row& row, const FaceTime& t) {
  const int y = row.y;

  if (y < CASSETTE_ROWS) {
    const float flipQ = t.sideSec < FLIP_TIME ? t.sideSec / FLIP_TIME : -1.f;
    const float rew = t.sh < REWIND_TIME ? t.sh / REWIND_TIME : -1.f;
    const bool sideB = flipQ >= 0.f && flipQ < 0.5f ? !t.pm : t.pm;
    float tpx[W * 3] = {};
    Row tr{y, tpx};
    drawCassetteRow(tr, t, sideB, rew);
    if (flipQ < 0.f) {
      memcpy(row.px, tpx, sizeof tpx);
    } else {
      const float sx = fmaxf(FLIP_MIN_SX, fabsf(cosf(flipQ * PI_F)));
      bool haveSxD = false;
      double sxD = 1.0;
      const float k = FLIP_DIM_BASE + FLIP_DIM_GAIN * sx;
      for (int x = 0; x < W; x++) {
        const float v = FLIP_CENTRE + (static_cast<float>(x) - FLIP_CENTRE) / sx;
        int srcX;
        if (fabsf(v - floorf(v) - 0.5f) > FLIP_TIE_WINDOW) {
          srcX = roundi(v);
        } else {
          if (!haveSxD) {  // the reference's own cos, in double, from the exact time of day
            const double sideSec = static_cast<double>(t.dayMs % 43200000u) / 1000.0;
            sxD = fmax(FLIP_MIN_SX_D, fabs(cos(sideSec / FLIP_TIME_D * 3.141592653589793)));
            haveSxD = true;
          }
          const double vd = static_cast<double>(FLIP_CENTRE) + (static_cast<double>(x) - static_cast<double>(FLIP_CENTRE)) / sxD;
          const double fl = floor(vd);
          srcX = static_cast<int>(fl) + (vd - fl >= 0.5 ? 1 : 0);  // Math.round
        }
        if (srcX < 0 || srcX >= W) continue;
        setX(row, x, {tpx[srcX * 3] * k, tpx[srcX * 3 + 1] * k, tpx[srcX * 3 + 2] * k});
      }
    }
  }

  if (y < DIGIT_Y || y >= DIGIT_Y + DIGIT_H) return;
  const auto grad = [](int r, int) { return mix(MUSTARD, ORANGE, static_cast<float>(r) / DIGIT_GRAD_ROWS); };
  const int sh = lead(t, DIGIT_PITCH);
  for (int d = 0; d < 4; d++)
    rollDigit(row, t.pdigs[d], t.digs[d], change(t, d, ROLL_DUR, ROLL_STAGGER), DIGIT_X[d] - sh, DIGIT_Y, DIGIT_W,
              DIGIT_H, DIGIT_T, grad);
  if ((y >= COLON_Y0 && y < COLON_Y0 + COLON_H) || (y >= COLON_Y1 && y < COLON_Y1 + COLON_H)) {
    const float blink = BLINK_BASE + BLINK_GAIN * expf(-BLINK_RATE * t.frac);
    rect(row, COLON_X - sh, COLON_Y0, 2, COLON_H, grad(static_cast<int>(COLON_GRAD0), 0), blink);
    rect(row, COLON_X - sh, COLON_Y1, 2, COLON_H, grad(static_cast<int>(COLON_GRAD1), 0), blink);
  }
}

}  // namespace clock_draw
