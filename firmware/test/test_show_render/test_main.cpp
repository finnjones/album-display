#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <unity.h>

#include "core/setup_qr.h"
#include "core/show_render.h"
#include "core/show_tables.h"

void setUp() {}
void tearDown() {}

namespace {

constexpr int QN = 25;
constexpr int FRAME_BYTES = 64 * 64 * 3;

void frame(const show_render::Scene& s, const show_render::Source& src, uint8_t out[FRAME_BYTES]) {
  for (int y = 0; y < 64; y++) show_render::renderRow(s, src, y, out + y * 192);
}

void testQr(uint8_t bits[setup_qr::BITS_BYTES]) {
  memset(bits, 0, setup_qr::BITS_BYTES);
  for (int y = 0; y < QN; y++)
    for (int x = 0; x < QN; x++)
      if ((x * 7 + y * 3) % 5 < 2) setup_qr::setDark(bits, QN, x, y);
}

show_render::Scene rec() {
  show_render::Scene s;
  s.swirl = 256;
  return s;
}

show_render::Source qrSource(const uint8_t* bits) { return show_render::Source{bits, QN, nullptr}; }

void px(const uint8_t* f, int x, int y, uint8_t& r, uint8_t& g, uint8_t& b) {
  const uint8_t* p = f + (y * 64 + x) * 3;
  r = p[0];
  g = p[1];
  b = p[2];
}

void expectPx(const uint8_t* f, int x, int y, int er, int eg, int eb) {
  uint8_t r, g, b;
  px(f, x, y, r, g, b);
  char msg[64];
  snprintf(msg, sizeof msg, "pixel (%d,%d) = %d,%d,%d", x, y, r, g, b);
  TEST_ASSERT_TRUE_MESSAGE(r == er && g == eg && b == eb, msg);
}

void expectPxNear(const uint8_t* f, int x, int y, int er, int eg, int eb, int tol) {
  uint8_t r, g, b;
  px(f, x, y, r, g, b);
  char msg[64];
  snprintf(msg, sizeof msg, "pixel (%d,%d) = %d,%d,%d", x, y, r, g, b);
  TEST_ASSERT_TRUE_MESSAGE(abs(r - er) <= tol && abs(g - eg) <= tol && abs(b - eb) <= tol, msg);
}

int diffPixels(const uint8_t* a, const uint8_t* b) {
  int n = 0;
  for (int i = 0; i < 64 * 64; i++)
    if (memcmp(a + i * 3, b + i * 3, 3) != 0) n++;
  return n;
}

}  // namespace

void test_tables_match_geometry() {
  TEST_ASSERT_EQUAL_UINT8(3, show_tables::RADIUS4[31 * 64 + 31]);
  TEST_ASSERT_EQUAL_UINT8(122, show_tables::RADIUS4[31 * 64 + 62]);
  TEST_ASSERT_UINT8_WITHIN(1, 64, show_tables::ANGLE[62 * 64 + 31]);
}

void test_swirl_zero_is_exactly_the_code() {
  uint8_t bits[setup_qr::BITS_BYTES];
  testQr(bits);
  show_render::Scene s;  // swirl = 0
  static uint8_t f[FRAME_BYTES];
  frame(s, qrSource(bits), f);
  setup_qr::Layout l = setup_qr::layout(QN);
  for (int y = 0; y < 64; y++)
    for (int x = 0; x < 64; x++) {
      int v = setup_qr::lit(l, bits, QN, x, y) ? 255 : 0;
      expectPx(f, x, y, v, v, v);
    }
}

void test_swirl_full_has_no_code_left() {
  uint8_t bits[setup_qr::BITS_BYTES];
  testQr(bits);
  uint8_t zero[setup_qr::BITS_BYTES] = {0};
  static uint8_t a[FRAME_BYTES], b[FRAME_BYTES], c[FRAME_BYTES];
  frame(rec(), qrSource(bits), a);
  frame(rec(), qrSource(zero), b);
  frame(rec(), show_render::Source{nullptr, 0, nullptr}, c);
  TEST_ASSERT_EQUAL_MEMORY(a, b, FRAME_BYTES);
  TEST_ASSERT_EQUAL_MEMORY(a, c, FRAME_BYTES);
}

void test_swirl_midway_shows_code_and_record() {
  uint8_t bits[setup_qr::BITS_BYTES];
  testQr(bits);
  show_render::Scene s = rec();
  s.swirl = 128;
  static uint8_t mid[FRAME_BYTES], full[FRAME_BYTES];
  frame(s, qrSource(bits), mid);
  frame(rec(), qrSource(bits), full);
  TEST_ASSERT_TRUE(diffPixels(mid, full) > 500);
  // The record is half faded: the orange label is darker than at full strength, unless the code covers it.
  uint8_t r, g, b;
  px(mid, 28, 31, r, g, b);
  TEST_ASSERT_TRUE(r >= 100);
}

void test_fade_zero_is_black() {
  uint8_t bits[setup_qr::BITS_BYTES];
  testQr(bits);
  static uint8_t f[FRAME_BYTES];
  show_render::Scene s = rec();
  s.fade = 0;
  frame(s, qrSource(bits), f);
  for (int i = 0; i < FRAME_BYTES; i++) TEST_ASSERT_EQUAL_UINT8(0, f[i]);
  show_render::Scene q;  // the code, faded to black
  q.fade = 0;
  frame(q, qrSource(bits), f);
  for (int i = 0; i < FRAME_BYTES; i++) TEST_ASSERT_EQUAL_UINT8(0, f[i]);
}

void test_record_parts() {
  static uint8_t f[FRAME_BYTES];
  frame(rec(), show_render::Source{nullptr, 0, nullptr}, f);
  expectPx(f, 31, 31, 0, 0, 0);       // spindle
  expectPx(f, 28, 31, 217, 98, 43);   // label
  expectPx(f, 36, 31, 224, 165, 38);  // mustard bar
  uint8_t r, g, b;
  px(f, 46, 31, r, g, b);             // groove
  TEST_ASSERT_TRUE(r > 0 && r >= g && g >= b);
  expectPx(f, 4, 31, 78, 72, 64);     // rim
  expectPx(f, 0, 0, 0, 0, 0);         // corner
}

void test_label_turns_with_angle() {
  static uint8_t a[FRAME_BYTES], b[FRAME_BYTES], c[FRAME_BYTES];
  show_render::Source none{nullptr, 0, nullptr};
  frame(rec(), none, a);
  show_render::Scene s = rec();
  s.angle = 16384;
  frame(s, none, b);
  uint8_t r, g, bl;
  px(b, 36, 31, r, g, bl);
  TEST_ASSERT_FALSE(r == 224 && g == 165 && bl == 38);
  s.angle = 65535;
  frame(s, none, c);
  TEST_ASSERT_TRUE(diffPixels(a, c) < 40);
}

void test_tonearm_positions() {
  static uint8_t f[FRAME_BYTES];
  show_render::Source none{nullptr, 0, nullptr};
  show_render::Scene s = rec();
  s.arm = 0;
  frame(s, none, f);
  expectPx(f, 59, 30, 240, 232, 214);
  s.arm = 255;
  frame(s, none, f);
  expectPx(f, 45, 26, 240, 232, 214);
  uint8_t r, g, b;
  px(f, 59, 30, r, g, b);
  TEST_ASSERT_FALSE(r == 240 && g == 232 && b == 214);
}

void test_status_ring() {
  static uint8_t f[FRAME_BYTES];
  show_render::Source none{nullptr, 0, nullptr};
  show_render::Scene s = rec();
  s.arc = 255;
  s.arcHead = 31744;
  frame(s, none, f);
  expectPxNear(f, 1, 31, 217, 98, 43, 20);
  uint8_t r, g, b;
  px(f, 1, 31, r, g, b);
  TEST_ASSERT_TRUE(r > g && g > b);
  s.arcHead = 0;
  frame(s, none, f);
  expectPx(f, 1, 31, 0, 0, 0);
  s = rec();
  s.ring = 255;
  frame(s, none, f);
  expectPxNear(f, 1, 31, 224, 165, 38, 4);
  frame(rec(), none, f);
  expectPx(f, 1, 31, 0, 0, 0);
}

void test_pulses_add_light_outside_the_label() {
  static uint8_t base[FRAME_BYTES], f[FRAME_BYTES];
  show_render::Source none{nullptr, 0, nullptr};
  frame(rec(), none, base);
  show_render::Scene s = rec();
  s.pulse = 255;
  s.pulseR4 = 4 * 20;  // a ring 20 px from the centre
  frame(s, none, f);
  uint8_t r0, g0, b0, r1, g1, b1;
  px(base, 51, 31, r0, g0, b0);  // 19.5 px out
  px(f, 51, 31, r1, g1, b1);
  TEST_ASSERT_TRUE(r1 > r0 + 100);
  px(base, 36, 31, r0, g0, b0);  // label: untouched
  px(f, 36, 31, r1, g1, b1);
  TEST_ASSERT_EQUAL_UINT8(r0, r1);
  s = rec();
  s.arm = 255;
  s.tap = 255;
  s.tapR4 = 4 * 10;  // 10 px from the needle tip near (45, 26), so (45, 16) is on the ring
  frame(s, none, f);
  static uint8_t arm[FRAME_BYTES];
  show_render::Scene a = rec();
  a.arm = 255;
  frame(a, none, arm);
  px(arm, 45, 16, r0, g0, b0);
  px(f, 45, 16, r1, g1, b1);
  TEST_ASSERT_TRUE(r1 > r0 + 100);
  TEST_ASSERT_TRUE(b1 > b0 + 50);
  px(arm, 45, 20, r0, g0, b0);  // 6 px from the tip: well inside the ring, so the pulse must not reach it
  px(f, 45, 20, r1, g1, b1);
  TEST_ASSERT_TRUE(r0 == r1 && g0 == g1 && b0 == b1);
}

void test_label_flash_brightens() {
  static uint8_t a[FRAME_BYTES], b[FRAME_BYTES];
  show_render::Source none{nullptr, 0, nullptr};
  frame(rec(), none, a);
  show_render::Scene s = rec();
  s.flash = 255;
  frame(s, none, b);
  uint8_t r0, g0, b0, r1, g1, b1;
  px(a, 28, 31, r0, g0, b0);
  px(b, 28, 31, r1, g1, b1);
  TEST_ASSERT_TRUE(r1 > r0 && g1 > g0 && b1 > b0);
}

void test_sleeve_full_is_exactly_the_cover() {
  static uint16_t cover[64 * 64];
  for (int i = 0; i < 64 * 64; i++) cover[i] = (uint16_t)(i * 2654435761u >> 16);
  static uint8_t f[FRAME_BYTES];
  show_render::Scene s = rec();
  s.sleeve = 65;
  frame(s, show_render::Source{nullptr, 0, cover}, f);
  for (int y = 0; y < 64; y++)
    for (int x = 0; x < 64; x++) {
      uint8_t r, g, b;
      show_render::rgb565to888(cover[y * 64 + x], r, g, b);
      expectPx(f, x, y, r, g, b);
    }
}

void test_sleeve_half() {
  static uint16_t cover[64 * 64];
  for (int i = 0; i < 64 * 64; i++) cover[i] = (uint16_t)(i * 2654435761u >> 16);
  static uint8_t f[FRAME_BYTES], none[FRAME_BYTES];
  show_render::Scene s = rec();
  frame(s, show_render::Source{nullptr, 0, cover}, none);
  s.sleeve = 32;
  frame(s, show_render::Source{nullptr, 0, cover}, f);
  for (int y = 0; y < 64; y++) {
    for (int x = 0; x <= 30; x++) {
      uint8_t r, g, b;
      show_render::rgb565to888(cover[y * 64 + x + 32], r, g, b);
      expectPx(f, x, y, r, g, b);
    }
    expectPx(f, 31, y, 255, 244, 226);
    for (int x = 32; x < 64; x++) {
      uint8_t r, g, b;
      px(none, x, y, r, g, b);
      expectPx(f, x, y, r, g, b);
    }
  }
}

void test_rgb565_conversion() {
  uint8_t r, g, b;
  show_render::rgb565to888(0xFFFF, r, g, b);
  TEST_ASSERT_TRUE(r == 255 && g == 255 && b == 255);
  show_render::rgb565to888(0x0000, r, g, b);
  TEST_ASSERT_TRUE(r == 0 && g == 0 && b == 0);
  show_render::rgb565to888(0xF800, r, g, b);
  TEST_ASSERT_TRUE(r == 255 && g == 0 && b == 0);
  show_render::rgb565to888(0x07E0, r, g, b);
  TEST_ASSERT_TRUE(r == 0 && g == 255 && b == 0);
  show_render::rgb565to888(0x8410, r, g, b);
  TEST_ASSERT_TRUE(r == 132 && g == 130 && b == 132);
}

// Writes eight frames side by side as a binary PPM when SHOW_DUMP names a file, for a look with the eye.
void test_dump_frames() {
  const char* path = getenv("SHOW_DUMP");
  if (!path || !*path) TEST_IGNORE_MESSAGE("SHOW_DUMP not set");
  uint8_t bits[setup_qr::BITS_BYTES];
  testQr(bits);
  static uint16_t cover[64 * 64];
  for (int y = 0; y < 64; y++)
    for (int x = 0; x < 64; x++) {
      int r = 40 + y * 3, g = 60 + x * 2, b = 120;
      cover[y * 64 + x] = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    }
  show_render::Source src{bits, QN, cover};
  show_render::Scene sc[8];
  sc[0] = show_render::Scene();
  sc[1] = rec(); sc[1].swirl = 96; sc[1].angle = 9000;
  sc[2] = rec(); sc[2].swirl = 200; sc[2].angle = 20000;
  sc[3] = rec(); sc[3].arc = 255; sc[3].arcHead = 20000;
  sc[4] = rec(); sc[4].ring = 255; sc[4].pulse = 200; sc[4].pulseR4 = 100;
  sc[5] = rec(); sc[5].arm = 128;
  sc[6] = rec(); sc[6].arm = 255; sc[6].tap = 180; sc[6].tapR4 = 40;
  sc[7] = rec(); sc[7].sleeve = 32;
  static uint8_t f[FRAME_BYTES];
  static uint8_t img[512 * 64 * 3];
  for (int k = 0; k < 8; k++) {
    frame(sc[k], src, f);
    for (int y = 0; y < 64; y++) memcpy(img + (y * 512 + k * 64) * 3, f + y * 192, 192);
  }
  FILE* fp = fopen(path, "wb");
  TEST_ASSERT_NOT_NULL(fp);
  const char hdr[] = "P6\n512 64\n255\n";
  fwrite(hdr, 1, sizeof hdr - 1, fp);
  fwrite(img, 1, sizeof img, fp);
  fclose(fp);
  fp = fopen(path, "rb");
  TEST_ASSERT_NOT_NULL(fp);
  fseek(fp, 0, SEEK_END);
  long size = ftell(fp);
  fclose(fp);
  TEST_ASSERT_EQUAL_INT((long)(sizeof hdr - 1 + sizeof img), size);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_tables_match_geometry);
  RUN_TEST(test_swirl_zero_is_exactly_the_code);
  RUN_TEST(test_swirl_full_has_no_code_left);
  RUN_TEST(test_swirl_midway_shows_code_and_record);
  RUN_TEST(test_fade_zero_is_black);
  RUN_TEST(test_record_parts);
  RUN_TEST(test_label_turns_with_angle);
  RUN_TEST(test_tonearm_positions);
  RUN_TEST(test_status_ring);
  RUN_TEST(test_pulses_add_light_outside_the_label);
  RUN_TEST(test_label_flash_brightens);
  RUN_TEST(test_sleeve_full_is_exactly_the_cover);
  RUN_TEST(test_sleeve_half);
  RUN_TEST(test_rgb565_conversion);
  RUN_TEST(test_dump_frames);
  return UNITY_END();
}
