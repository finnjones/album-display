// Sunset: big rolling digits over striped seventies arcs that flow outward from a horizon below the panel,
// swell on the minute, with a spark crossing the sky once a minute. Port of the reference's faceSunset.
#include <math.h>
#include <stdint.h>

#include "core/clock_draw.h"

namespace clock_draw {

namespace {

// ---- Levels and positions. Everything the look depends on is here, for tuning on the panel.
constexpr float CX = 31.5f, CY = 67.f;                   // centre of the arcs (below the panel)
constexpr int STRIPE_Y0 = 28;                            // first row the arcs may reach
constexpr float R_MIN = 8.f, R_MAX = 37.5f;              // arcs live between these radii
constexpr float R_FADE_OUT = 4.f, R_FADE_IN = 2.f;       // soft edges: outer and inner, in pixels
constexpr float STRIPE_PERIOD = 7.f, STRIPE_BAND = 5.f;  // pixels per stripe; the solid part of it
constexpr float STRIPE_EDGE = 6.5f;                      // start of the blend into the next colour
constexpr int STRIPE_COLOURS = 4;
constexpr Col STRIPE[STRIPE_COLOURS] = {ORANGE, MUSTARD, TEAL, BROWN2};
constexpr float FLOW_SPEED = 1.2f;                       // pixels per second, outward
constexpr float LIFT_BASE = 1.f, LIFT_GAIN = 0.5f, LIFT_DECAY = 3.f;  // brightness swell on the minute

// the spark
constexpr int SPARKS = 7;                                // the head and six trailing
constexpr float SPARK_R = 39.6f;                         // its path's radius around the centre
constexpr float SPARK_MARGIN = 0.12f;                    // radians kept clear at each end of the sky
constexpr float SPARK_GAP = 0.35f;                       // seconds between trailing sparks
constexpr float SPARK_R_HEAD = 0.75f, SPARK_R_TAIL = 0.5f;
constexpr float SPARK_TAIL_LEVEL = 0.4f;                 // alpha of the first tail spark, fading to 0

// the digits
constexpr int DIGIT_X[4] = {4, 17, 36, 49};
constexpr int DIGIT_Y = 4, DIGIT_W = 11, DIGIT_H = 20, DIGIT_T = 3;
constexpr int DIGIT_PITCH = 13;                          // for the centring shift when the first digit is blank
constexpr float DIGIT_DUR = 0.45f, DIGIT_STAGGER = 0.07f;
constexpr Col INK_LOW = CREAM, INK_HIGH = {255, 214, 150};  // digit colour at the top and the foot
constexpr float INK_SPAN = 19.f;
constexpr int COLON_X = 31, COLON_Y0 = 10, COLON_Y1 = 17, COLON_H = 2;
constexpr float COLON_BASE = 0.3f, COLON_GAIN = 0.7f, COLON_DECAY = 3.f;

constexpr float MS_FLOW_DIV = 5.f;                       // dayMs * 1.2 / 1000 px = dayMs * 6 / 5 thousandths
constexpr uint32_t FLOW_WRAP_MILLI = 28000;              // flow repeats every 4 stripes (4 * 7 px)

// Pixels the stripes have flowed out since midnight, reduced to 0..28 (the pattern's period) in integers
// so that float keeps its precision.
float flowPixels(uint32_t dayMs) {
  const uint32_t m = dayMs * 6u;  // up to 5.2e8
  const uint32_t whole = m / 5u, rem = m % 5u;
  return (static_cast<float>(whole % FLOW_WRAP_MILLI) + static_cast<float>(rem) / MS_FLOW_DIV) * 0.001f;
}

}  // namespace

void drawSunset(Row& row, const FaceTime& t) {
  const int y = row.y;

  // striped arcs, one sqrt per pixel
  const float dy = static_cast<float>(y) - CY;
  const float span2 = R_MAX * R_MAX - dy * dy;
  if (y >= STRIPE_Y0 && span2 >= 0.f) {
    const float flow = flowPixels(t.dayMs);
    const float lift = LIFT_BASE + LIFT_GAIN * expf(-LIFT_DECAY * t.sm);
    const float half = sqrtf(span2);
    int x0 = static_cast<int>(floorf(CX - half)), x1 = static_cast<int>(ceilf(CX + half));
    if (x0 < 0) x0 = 0;
    if (x1 > W - 1) x1 = W - 1;
    const float dy2 = dy * dy;
    for (int x = x0; x <= x1; x++) {
      const float dx = static_cast<float>(x) - CX;
      const float r = sqrtf(dx * dx + dy2);
      if (r < R_MIN || r > R_MAX) continue;
      const float rr = r - flow + FLOW_WRAP_MILLI * 0.001f;  // positive; the period of the colours divides it
      const float band = floorf(rr / STRIPE_PERIOD);
      const float pos = rr - band * STRIPE_PERIOD;
      int idx = static_cast<int>(band) % STRIPE_COLOURS;
      float k = fmaxf(clamp01(fminf(pos, STRIPE_BAND - pos) + 0.5f), 0.f);
      if (pos > STRIPE_EDGE) {
        k = clamp01(pos - STRIPE_EDGE);
        idx = (idx + 1) % STRIPE_COLOURS;
      }
      k *= clamp01((R_MAX - r) / R_FADE_OUT) * clamp01((r - R_MIN) / R_FADE_IN) * lift;
      if (k > 0.f) {
        const Col c = STRIPE[idx];
        setX(row, x, {fminf(255.f, c.r * k), fminf(255.f, c.g * k), fminf(255.f, c.b * k)});
      }
    }
  }

  // seconds: a spark crossing the sky once a minute
  if (y >= 0) {
    for (int s = 0; s < SPARKS; s++) {
      const float a = PI_F - SPARK_MARGIN - (t.sm - static_cast<float>(s) * SPARK_GAP) / 60.f * (PI_F - 2.f * SPARK_MARGIN);
      if (a > PI_F - SPARK_MARGIN) continue;
      const float cy = CY - SPARK_R * sinf(a);
      const float rad = s ? SPARK_R_TAIL : SPARK_R_HEAD;
      if (fabsf(cy - static_cast<float>(y)) > rad + 1.f) continue;
      disc(row, CX + SPARK_R * cosf(a), cy, rad, CREAM, s ? SPARK_TAIL_LEVEL * (1.f - static_cast<float>(s) / SPARKS) : 1.f);
    }
  }

  // the time
  if (y >= DIGIT_Y && y < DIGIT_Y + DIGIT_H) {
    const int sh = lead(t, DIGIT_PITCH);
    const auto ink = [](int r, int) { return mix(INK_LOW, INK_HIGH, static_cast<float>(r) / INK_SPAN); };
    for (int d = 0; d < 4; d++)
      rollDigit(row, t.pdigs[d], t.digs[d], change(t, d, DIGIT_DUR, DIGIT_STAGGER), DIGIT_X[d] - sh, DIGIT_Y, DIGIT_W,
                DIGIT_H, DIGIT_T, ink);
  }
  if (y == COLON_Y0 || y == COLON_Y0 + 1 || y == COLON_Y1 || y == COLON_Y1 + 1) {
    const int sh = lead(t, DIGIT_PITCH);
    const float blink = COLON_BASE + COLON_GAIN * expf(-COLON_DECAY * t.frac);
    rect(row, COLON_X - sh, COLON_Y0, 2, COLON_H, ORANGE, blink);
    rect(row, COLON_X - sh, COLON_Y1, 2, COLON_H, ORANGE, blink);
  }
}

}  // namespace clock_draw
