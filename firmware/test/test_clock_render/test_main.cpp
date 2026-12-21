#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

#include <unity.h>

#include "core/clock_render.h"

void setUp() {}
void tearDown() {}

namespace {

constexpr int FRAME_BYTES = 64 * 64 * 3;
constexpr int TOLERANCE = 4;  // per channel, against the reference's golden frames

void frame(const clock_render::Scene& s, uint8_t out[FRAME_BYTES]) {
  for (int y = 0; y < 64; y++) clock_render::renderRow(s, y, out + y * 192);
}

// pio runs native tests from firmware/; fall back to the repo root for other launchers.
bool loadFixture(const char* name, uint8_t out[FRAME_BYTES]) {
  const char* prefixes[] = {"test/fixtures/", "firmware/test/fixtures/"};
  for (const char* prefix : prefixes) {
    FILE* f = fopen((std::string(prefix) + name).c_str(), "rb");
    if (!f) continue;
    const size_t n = fread(out, 1, FRAME_BYTES, f);
    fclose(f);
    return n == static_cast<size_t>(FRAME_BYTES);
  }
  return false;
}

void expectDigits(const int8_t got[4], int a, int b, int c, int d) {
  char msg[64];
  snprintf(msg, sizeof msg, "got {%d,%d,%d,%d}", got[0], got[1], got[2], got[3]);
  TEST_ASSERT_TRUE_MESSAGE(got[0] == a && got[1] == b && got[2] == c && got[3] == d, msg);
}

// The four golden cases of tools/gen_clock_golden.js; weekday 1 = Monday, day 21 in each.
clock_render::Scene goldenScene(ClockFace face, const char* name) {
  clock_render::Scene s;
  s.face = face;
  s.weekday = 1;
  s.day = 21;
  if (strcmp(name, "steady") == 0) {
    s.hour = 18; s.minute = 7; s.second = 23; s.ms = 400; s.hour24 = false;
  } else if (strcmp(name, "hour") == 0) {
    s.hour = 10; s.minute = 0; s.second = 0; s.ms = 250; s.hour24 = false;
  } else if (strcmp(name, "noon") == 0) {
    s.hour = 12; s.minute = 0; s.second = 0; s.ms = 450; s.hour24 = false;
  } else {  // h24
    s.hour = 7; s.minute = 5; s.second = 41; s.ms = 900; s.hour24 = true;
  }
  return s;
}

void expectGolden(ClockFace face, const char* name) {
  char file[64];
  snprintf(file, sizeof file, "clock/%s_%s.rgb", clockFaceName(face), name);
  static uint8_t want[FRAME_BYTES], got[FRAME_BYTES];
  TEST_ASSERT_TRUE_MESSAGE(loadFixture(file, want), file);
  frame(goldenScene(face, name), got);
  int worst = -1, worstAt = 0;
  for (int i = 0; i < FRAME_BYTES; i++) {
    const int d = abs(static_cast<int>(got[i]) - static_cast<int>(want[i]));
    if (d > worst) {
      worst = d;
      worstAt = i;
    }
  }
  const int p = worstAt / 3;
  char msg[160];
  snprintf(msg, sizeof msg, "%s: worst pixel (%d,%d) got %d,%d,%d want %d,%d,%d (diff %d)", file, p % 64, p / 64,
           got[p * 3], got[p * 3 + 1], got[p * 3 + 2], want[p * 3], want[p * 3 + 1], want[p * 3 + 2], worst);
  TEST_ASSERT_TRUE_MESSAGE(worst <= TOLERANCE, msg);
}

}  // namespace

void test_time_digits() {
  int8_t d[4];
  clock_render::timeDigits(18, 7, false, d);
  expectDigits(d, -1, 6, 0, 7);
  clock_render::timeDigits(0, 5, false, d);
  expectDigits(d, 1, 2, 0, 5);
  clock_render::timeDigits(12, 0, false, d);
  expectDigits(d, 1, 2, 0, 0);
  clock_render::timeDigits(7, 5, true, d);
  expectDigits(d, 0, 7, 0, 5);
  clock_render::timeDigits(0, 0, true, d);
  expectDigits(d, 0, 0, 0, 0);
}

void test_prev_time_digits() {
  int8_t d[4];
  clock_render::prevTimeDigits(0, 0, true, d);
  expectDigits(d, 2, 3, 5, 9);
  clock_render::prevTimeDigits(1, 0, false, d);
  expectDigits(d, 1, 2, 5, 9);
  clock_render::prevTimeDigits(10, 0, false, d);
  expectDigits(d, -1, 9, 5, 9);
  clock_render::prevTimeDigits(13, 0, false, d);
  expectDigits(d, 1, 2, 5, 9);
  clock_render::prevTimeDigits(18, 7, false, d);
  expectDigits(d, -1, 6, 0, 6);
}

void test_flip_steady() { expectGolden(ClockFace::Flip, "steady"); }
void test_flip_hour() { expectGolden(ClockFace::Flip, "hour"); }
void test_flip_noon() { expectGolden(ClockFace::Flip, "noon"); }
void test_flip_h24() { expectGolden(ClockFace::Flip, "h24"); }

void test_record_steady() { expectGolden(ClockFace::Record, "steady"); }
void test_record_hour() { expectGolden(ClockFace::Record, "hour"); }
void test_record_noon() { expectGolden(ClockFace::Record, "noon"); }
void test_record_h24() { expectGolden(ClockFace::Record, "h24"); }

void test_tape_steady() { expectGolden(ClockFace::Tape, "steady"); }
void test_tape_hour() { expectGolden(ClockFace::Tape, "hour"); }
void test_tape_noon() { expectGolden(ClockFace::Tape, "noon"); }
void test_tape_h24() { expectGolden(ClockFace::Tape, "h24"); }

void test_hifi_steady() { expectGolden(ClockFace::Hifi, "steady"); }
void test_hifi_hour() { expectGolden(ClockFace::Hifi, "hour"); }
void test_hifi_noon() { expectGolden(ClockFace::Hifi, "noon"); }
void test_hifi_h24() { expectGolden(ClockFace::Hifi, "h24"); }

void test_sunset_steady() { expectGolden(ClockFace::Sunset, "steady"); }
void test_sunset_hour() { expectGolden(ClockFace::Sunset, "hour"); }
void test_sunset_noon() { expectGolden(ClockFace::Sunset, "noon"); }
void test_sunset_h24() { expectGolden(ClockFace::Sunset, "h24"); }

void test_fade_scales_every_pixel() {
  static uint8_t full[FRAME_BYTES], half[FRAME_BYTES], none[FRAME_BYTES];
  clock_render::Scene s = goldenScene(ClockFace::Flip, "steady");
  frame(s, full);
  s.fade = 128;
  frame(s, half);
  s.fade = 0;
  frame(s, none);
  int lit = 0;
  for (int i = 0; i < FRAME_BYTES; i++) {
    if (full[i] > 0) lit++;
    TEST_ASSERT_EQUAL_UINT8((full[i] * 129) >> 8, half[i]);
    TEST_ASSERT_EQUAL_UINT8(0, none[i]);
  }
  TEST_ASSERT_TRUE(lit > 1000);  // the face is not black to begin with
}

void test_row_out_of_range_is_ignored() {
  const clock_render::Scene s = goldenScene(ClockFace::Flip, "steady");
  uint8_t buf[192];
  memset(buf, 0xA5, sizeof buf);
  clock_render::renderRow(s, -1, buf);
  clock_render::renderRow(s, 64, buf);
  for (int i = 0; i < 192; i++) TEST_ASSERT_EQUAL_UINT8(0xA5, buf[i]);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_time_digits);
  RUN_TEST(test_prev_time_digits);
  RUN_TEST(test_flip_steady);
  RUN_TEST(test_flip_hour);
  RUN_TEST(test_flip_noon);
  RUN_TEST(test_flip_h24);
  RUN_TEST(test_record_steady);
  RUN_TEST(test_record_hour);
  RUN_TEST(test_record_noon);
  RUN_TEST(test_record_h24);
  RUN_TEST(test_tape_steady);
  RUN_TEST(test_tape_hour);
  RUN_TEST(test_tape_noon);
  RUN_TEST(test_tape_h24);
  RUN_TEST(test_hifi_steady);
  RUN_TEST(test_hifi_hour);
  RUN_TEST(test_hifi_noon);
  RUN_TEST(test_hifi_h24);
  RUN_TEST(test_sunset_steady);
  RUN_TEST(test_sunset_hour);
  RUN_TEST(test_sunset_noon);
  RUN_TEST(test_sunset_h24);
  RUN_TEST(test_fade_scales_every_pixel);
  RUN_TEST(test_row_out_of_range_is_ignored);
  return UNITY_END();
}
