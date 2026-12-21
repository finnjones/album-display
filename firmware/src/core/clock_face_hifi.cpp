// Hi-fi: a receiver. A tuner dial whose red needle crosses once an hour and sweeps back, green fluorescent
// digits with their unlit segments faintly visible (cross-fading when they change), and two meters whose
// needles kick on alternate half seconds. Port of the reference's faceHifi.
#include <math.h>
#include <stdint.h>

#include "core/clock_draw.h"

namespace clock_draw {

namespace {

// ---- Levels and positions. Everything the look depends on is here, for tuning on the panel.
constexpr Col VFD = {120, 228, 206};
constexpr Col RED = {255, 92, 44};

// tuner dial
constexpr int DIAL_Y0 = 2, DIAL_Y1 = 17;                 // dial rows; the first and last are its frame
constexpr float DIAL_FRAME = 0.7f;                       // frame lines, times BROWN2
constexpr float DIAL_BASE = 0.06f, DIAL_GLOW = 0.13f;    // backlight level (times MUSTARD) and its glow under the needle
constexpr float DIAL_GLOW_W = 9.f;                       // glow width (gaussian)
constexpr float FLASH_LEVEL = 0.12f;                     // extra light as the needle returns
constexpr float BACK_TIME = 1.4f;                        // seconds the needle takes to sweep back, from the hour
constexpr float NEEDLE_X0 = 2.f, NEEDLE_SPAN = 60.f;     // needle runs from x0 across this many pixels
constexpr int SCALE_STEP = 5, SCALE_LAST = 60, SCALE_TALL_EVERY = 15;
constexpr float SCALE_TALL = 0.95f, SCALE_SHORT = 0.55f; // times MUSTARD
constexpr int SCALE_X = 2;
constexpr int SCALE_TALL_Y = 12, SCALE_TALL_H = 4, SCALE_SHORT_Y = 13, SCALE_SHORT_H = 3;
constexpr int LABEL_Y = 5;
constexpr int NEEDLE_Y0 = 3, NEEDLE_Y1 = 16;
constexpr float NEEDLE_HALO = 0.22f, NEEDLE_HALO_W = 3.f;

// fluorescent digits
constexpr int DIGIT_X[4] = {7, 19, 35, 47};
constexpr int DIGIT_Y = 22, DIGIT_W = 10, DIGIT_H = 17, DIGIT_T = 2;
constexpr float GHOST_LEVEL = 0.07f;                     // unlit segment brightness
constexpr float FADE_DUR = 0.35f, FADE_STAGGER = 0.f;
constexpr int COLON_X = 31, COLON_Y0 = 27, COLON_Y1 = 33, COLON_H = 2;
constexpr float COLON_ON = 1.f, COLON_OFF = 0.2f;

// meters
constexpr int METER_X[2] = {3, 34};
constexpr int METER_Y = 43, METER_W = 27, METER_H = 18;
constexpr float METER_FILL = 0.07f, METER_EDGE = 0.7f;   // times MUSTARD / BROWN2
constexpr float METER_PIVOT_DX = 13.f, METER_PIVOT_Y = 62.f;
constexpr float TICK_R = 14.f, TICK_R_LONG = 15.2f, TICK_LEVEL = 0.85f;
constexpr float ANGLE0 = -50.f, ANGLE_STEP = 12.5f, ANGLE_SPAN = 100.f;  // degrees
constexpr int TICKS = 9, TICKS_RED_FROM = 6;             // ticks above index 5 are red
constexpr float NEEDLE_R0 = 3.5f, NEEDLE_R1 = 12.5f, NEEDLE_W = 1.1f;
constexpr float KICK_DECAY = 4.f, KICK_ATTACK = 40.f;
constexpr float REST[2] = {0.3f, 0.26f}, KICK_GAIN[2] = {0.45f, 0.36f};
constexpr float DRIFT_AMP = 0.04f;
constexpr uint32_t DRIFT_DIV[2] = {700, 900};            // drift is sin(dayMs / div), div in ms per radian

constexpr float DEG = 3.14159265f / 180.f;

// sin(dayMs / div) without losing precision in float: the phase dayMs / div, in units of 1e-9 radian, is
// found in integers and reduced modulo 2 pi before it becomes a float.
float driftSin(uint32_t dayMs, uint32_t div) {
  const uint64_t ph = static_cast<uint64_t>(dayMs) * 1000000000ull / div;
  return sinf(static_cast<float>(ph % 6283185307ull) * 1e-9f);
}

float kick(float f) { return expf(-KICK_DECAY * f) * (1.f - expf(-KICK_ATTACK * f)); }

}  // namespace

void drawHifi(Row& row, const FaceTime& t) {
  const int y = row.y;

  // tuner dial: backlight, then frame lines
  if (y >= DIAL_Y0 && y <= DIAL_Y1) {
    const float back = t.sh < BACK_TIME ? t.sh / BACK_TIME : -1.f;
    const float nx = NEEDLE_X0 + (back >= 0.f ? NEEDLE_SPAN * (1.f - smooth(back)) : t.sh / 60.f);
    const float flash = back >= 0.f ? FLASH_LEVEL * (1.f - back) : 0.f;
    const bool frame = y == DIAL_Y0 || y == DIAL_Y1;
    for (int x = 0; x < W; x++) {
      const float u = (static_cast<float>(x) - nx) / DIAL_GLOW_W;
      const float g = DIAL_BASE + flash + DIAL_GLOW * expf(-u * u);
      setX(row, x, frame ? sc(BROWN2, DIAL_FRAME) : sc(MUSTARD, g));
    }
  }
  if (y >= SCALE_TALL_Y && y < SCALE_TALL_Y + SCALE_TALL_H) {
    for (int i = 0; i <= SCALE_LAST; i += SCALE_STEP) {
      const bool tall = i % SCALE_TALL_EVERY == 0;
      const int y0 = tall ? SCALE_TALL_Y : SCALE_SHORT_Y, h = tall ? SCALE_TALL_H : SCALE_SHORT_H;
      if (y >= y0 && y < y0 + h) setX(row, SCALE_X + i, sc(MUSTARD, tall ? SCALE_TALL : SCALE_SHORT));
    }
  }
  if (y >= LABEL_Y && y < LABEL_Y + 5) {
    text(row, "0", 1, LABEL_Y, MUSTARD);
    text(row, "15", 14, LABEL_Y, MUSTARD);
    text(row, "30", 29, LABEL_Y, MUSTARD);
    if (t.h12) {
      text(row, "45", 43, LABEL_Y, MUSTARD);
      text(row, t.pm ? "PM" : "AM", 55, LABEL_Y, ORANGE);
    } else {
      text(row, "45", 44, LABEL_Y, MUSTARD);
    }
  }
  if (y >= NEEDLE_Y0 && y <= NEEDLE_Y1) {
    const float back = t.sh < BACK_TIME ? t.sh / BACK_TIME : -1.f;
    const float nx = NEEDLE_X0 + (back >= 0.f ? NEEDLE_SPAN * (1.f - smooth(back)) : t.sh / 60.f);
    for (int x = static_cast<int>(floorf(nx)) - 3; x <= static_cast<int>(ceilf(nx)) + 3; x++) {
      const float dxn = fabsf(static_cast<float>(x) - nx);
      addX(row, x, RED, NEEDLE_HALO * clamp01(1.f - dxn / NEEDLE_HALO_W));
      setX(row, x, RED, clamp01(1.f - dxn));
    }
  }

  // fluorescent digits: every segment faintly visible, lit ones cross-fading between old and new digit
  if (y >= DIGIT_Y && y < DIGIT_Y + DIGIT_H) {
    const int r = y - DIGIT_Y;
    const uint32_t ghost = digitMask(8, DIGIT_W, DIGIT_H, DIGIT_T, true, r);
    for (int i = 0; i < 4; i++) {
      const uint32_t mo = t.pdigs[i] >= 0 ? digitMask(t.pdigs[i], DIGIT_W, DIGIT_H, DIGIT_T, true, r) : 0;
      const uint32_t mn = t.digs[i] >= 0 ? digitMask(t.digs[i], DIGIT_W, DIGIT_H, DIGIT_T, true, r) : 0;
      const float p = change(t, i, FADE_DUR, FADE_STAGGER);
      for (int q = 0; q < DIGIT_W; q++) {
        if (!(ghost >> q & 1u)) continue;
        const bool o = mo >> q & 1u, n = mn >> q & 1u;
        const float lv = o && n ? 1.f : o ? 1.f - p : n ? p : 0.f;
        setX(row, DIGIT_X[i] + q, sc(VFD, fmaxf(GHOST_LEVEL, lv)));
      }
    }
  }
  if ((y >= COLON_Y0 && y < COLON_Y0 + COLON_H) || (y >= COLON_Y1 && y < COLON_Y1 + COLON_H)) {
    const float cb = t.frac < 0.5f ? COLON_ON : COLON_OFF;
    rect(row, COLON_X, COLON_Y0, 2, COLON_H, VFD, cb);
    rect(row, COLON_X, COLON_Y1, 2, COLON_H, VFD, cb);
  }

  // two meters, kicking on alternate half seconds
  if (y < METER_Y || y > static_cast<int>(METER_PIVOT_Y)) return;
  const float lv[2] = {
      REST[0] + KICK_GAIN[0] * kick(t.frac) + DRIFT_AMP * driftSin(t.dayMs, DRIFT_DIV[0]),
      REST[1] + KICK_GAIN[1] * kick(fmodf(t.frac + 0.5f, 1.f)) + DRIFT_AMP * driftSin(t.dayMs, DRIFT_DIV[1])};
  for (int m = 0; m < 2; m++) {
    const int x0 = METER_X[m];
    const float cx = static_cast<float>(x0) + METER_PIVOT_DX, cy = METER_PIVOT_Y;
    rrect(row, x0, METER_Y, METER_W, METER_H, sc(MUSTARD, METER_FILL), sc(BROWN2, METER_EDGE));
    for (int tk = 0; tk < TICKS; tk++) {
      const float a = (ANGLE0 + static_cast<float>(tk) * ANGLE_STEP) * DEG;
      const float sn = sinf(a), cs = cosf(a);
      const Col col = tk >= TICKS_RED_FROM ? RED : sc(MUSTARD, TICK_LEVEL);
      set(row, cx + TICK_R * sn, cy - TICK_R * cs, col);
      if (tk % 2 == 0) set(row, cx + TICK_R_LONG * sn, cy - TICK_R_LONG * cs, col);
    }
    const float na = (ANGLE0 + ANGLE_SPAN * clamp01(lv[m])) * DEG;
    const float sn = sinf(na), cs = cosf(na);
    line(row, cx + NEEDLE_R0 * sn, cy - NEEDLE_R0 * cs, cx + NEEDLE_R1 * sn, cy - NEEDLE_R1 * cs, NEEDLE_W, CREAM);
  }
}

}  // namespace clock_draw
