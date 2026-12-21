#include "core/clock_render.h"

#include <math.h>

#include "core/clock_draw.h"

namespace clock_render {

namespace {

constexpr char DAYS[7][4] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};

// The reference's digitsOf.
void digitsOf(int hour, int minute, bool hour24, int8_t out[4]) {
  int h = hour;
  if (!hour24) {
    h %= 12;
    if (h == 0) h = 12;
  }
  out[0] = static_cast<int8_t>(!hour24 && h < 10 ? -1 : h / 10);
  out[1] = static_cast<int8_t>(h % 10);
  out[2] = static_cast<int8_t>(minute / 10);
  out[3] = static_cast<int8_t>(minute % 10);
}

// "MON 21": the weekday's three letters, a space and the day of the month.
void dayText(uint8_t weekday, uint8_t day, char out[8]) {
  const char* w = DAYS[weekday % 7];
  int n = 0;
  for (int i = 0; i < 3; i++) out[n++] = w[i];
  out[n++] = ' ';
  if (day >= 100) out[n++] = static_cast<char>('0' + day / 100);
  if (day >= 10) out[n++] = static_cast<char>('0' + day / 10 % 10);
  out[n++] = static_cast<char>('0' + day % 10);
  out[n] = '\0';
}

// The reference's ctxFromFields.
void faceTime(const Scene& s, clock_draw::FaceTime& t) {
  t.hour = s.hour;
  t.minute = s.minute;
  t.h12 = !s.hour24;
  t.pm = s.hour >= 12;
  t.frac = static_cast<float>(s.ms) / 1000.f;
  t.sm = static_cast<float>(s.second) + t.frac;
  t.sh = static_cast<float>(s.minute * 60) + t.sm;
  t.dayMs = static_cast<uint32_t>(s.hour) * 3600000u + static_cast<uint32_t>(s.minute) * 60000u +
            static_cast<uint32_t>(s.second) * 1000u + s.ms;
  t.sideSec = static_cast<float>((s.hour % 12) * 3600) + t.sh;
  timeDigits(s.hour, s.minute, s.hour24, t.digs);
  prevTimeDigits(s.hour, s.minute, s.hour24, t.pdigs);
  dayText(s.weekday, s.day, t.day);
}

}  // namespace

void timeDigits(uint8_t hour, uint8_t minute, bool hour24, int8_t out[4]) { digitsOf(hour, minute, hour24, out); }

void prevTimeDigits(uint8_t hour, uint8_t minute, bool hour24, int8_t out[4]) {
  int pmin = minute - 1, phour = hour;
  if (pmin < 0) {
    pmin = 59;
    phour = (hour + 23) % 24;
  }
  digitsOf(phour, pmin, hour24, out);
}

void renderRow(const Scene& s, int y, uint8_t* rgb) {
  if (y < 0 || y >= H) return;
  clock_draw::FaceTime t;
  faceTime(s, t);
  float px[W * 3] = {};
  clock_draw::Row row{y, px};
  switch (s.face) {
    case ClockFace::Flip: clock_draw::drawFlip(row, t); break;
    case ClockFace::Record: clock_draw::drawRecord(row, t); break;
    case ClockFace::Tape: clock_draw::drawTape(row, t); break;
    case ClockFace::Hifi: clock_draw::drawHifi(row, t); break;
    case ClockFace::Sunset: clock_draw::drawSunset(row, t); break;
  }
  // Round and clamp as the golden frames do (min(255, max(0, round(v)))), then fade as show_render does.
  const int mult = s.fade + 1;
  for (int i = 0; i < W * 3; i++) {
    const float v = floorf(px[i] + 0.5f);
    const int iv = v <= 0.f ? 0 : v >= 255.f ? 255 : static_cast<int>(v);
    rgb[i] = static_cast<uint8_t>((iv * mult) >> 8);
  }
}

}  // namespace clock_render
