#include <unity.h>
#include <algorithm>
#include <string>
#include <vector>
#include "core/image.h"

static int ch5(uint16_t c) { return (c >> 11) & 31; }
static int ch6(uint16_t c) { return (c >> 5) & 63; }
static int ch5b(uint16_t c) { return c & 31; }

void test_scale_choice() {
  TEST_ASSERT_EQUAL_UINT8(1, jpegScaleFor(64));
  TEST_ASSERT_EQUAL_UINT8(1, jpegScaleFor(100));
  TEST_ASSERT_EQUAL_UINT8(1, jpegScaleFor(127));
  TEST_ASSERT_EQUAL_UINT8(2, jpegScaleFor(128));
  TEST_ASSERT_EQUAL_UINT8(4, jpegScaleFor(300));
  TEST_ASSERT_EQUAL_UINT8(8, jpegScaleFor(640));
  TEST_ASSERT_EQUAL_UINT8(8, jpegScaleFor(2000));
}

void test_resample_identity() {
  std::vector<uint16_t> in(4096), out(4096, 0);
  for (int i = 0; i < 4096; i++) in[i] = (uint16_t)(i * 16 + 7);
  resampleTo64(in.data(), 64, 64, out.data());
  for (int i = 0; i < 4096; i++) TEST_ASSERT_EQUAL_HEX16(in[i], out[i]);
}

void test_resample_average() {
  std::vector<uint16_t> in(128 * 128), out(4096, 0);
  for (int y = 0; y < 128; y++)
    for (int x = 0; x < 128; x++) in[y * 128 + x] = ((x + y) & 1) ? 0xFFFF : 0x0000;
  resampleTo64(in.data(), 128, 128, out.data());
  for (int i = 0; i < 4096; i++) {
    TEST_ASSERT_INT_WITHIN(1, 15, ch5(out[i]));
    TEST_ASSERT_INT_WITHIN(1, 31, ch6(out[i]));
    TEST_ASSERT_INT_WITHIN(1, 15, ch5b(out[i]));
  }
}

void test_resample_crops_to_square() {
  const int w = 96, h = 64;
  std::vector<uint16_t> in(w * h, 0x07E0), out(4096, 0xFFFF);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      if (x < 16 || x >= w - 16) in[y * w + x] = 0xF800;
  resampleTo64(in.data(), w, h, out.data());
  for (int i = 0; i < 4096; i++) {
    TEST_ASSERT_EQUAL_INT(0, ch5(out[i]));
    TEST_ASSERT_EQUAL_HEX16(0x07E0, out[i]);
  }
}

void test_resample_upscale_nearest() {
  std::vector<uint16_t> in(32 * 32, 0x1234), out(4096, 0);
  in[0] = 0xABCD;
  resampleTo64(in.data(), 32, 32, out.data());
  TEST_ASSERT_EQUAL_HEX16(0xABCD, out[0]);
  TEST_ASSERT_EQUAL_HEX16(0xABCD, out[65]);
  TEST_ASSERT_EQUAL_HEX16(0x1234, out[2]);
  TEST_ASSERT_EQUAL_HEX16(0x1234, out[4095]);
}

void test_cover_blob_round_trip() {
  std::vector<uint16_t> px(4096);
  for (int i = 0; i < 4096; i++) px[i] = (uint16_t)(i * 31 + 5);
  std::vector<uint8_t> blob;
  TEST_ASSERT_TRUE(packCover("4aawyAB9vmqN3uQ7FjRGTy", px.data(), blob));
  TEST_ASSERT_EQUAL_UINT32(COVER_BLOB_BYTES, blob.size());
  std::string id;
  std::vector<uint16_t> back(4096, 0);
  TEST_ASSERT_TRUE(unpackCover(blob, id, back.data()));
  TEST_ASSERT_EQUAL_STRING("4aawyAB9vmqN3uQ7FjRGTy", id.c_str());
  for (int i = 0; i < 4096; i++) TEST_ASSERT_EQUAL_HEX16(px[i], back[i]);
}

void test_cover_blob_rejects_wrong_size() {
  std::vector<uint8_t> blob(8000, 0x41);
  std::string id;
  std::vector<uint16_t> px(4096);
  TEST_ASSERT_FALSE(unpackCover(blob, id, px.data()));
}

void test_pack_rejects_bad_id() {
  std::vector<uint16_t> px(4096, 0);
  std::vector<uint8_t> blob;
  TEST_ASSERT_FALSE(packCover("", px.data(), blob));
  TEST_ASSERT_FALSE(packCover(std::string(64, 'a'), px.data(), blob));
  TEST_ASSERT_TRUE(packCover(std::string(63, 'a'), px.data(), blob));
}

void test_saved_cover_needs_an_id() {
  std::vector<uint16_t> px(COVER_PIXELS, 0x1234), back(COVER_PIXELS);
  std::vector<uint8_t> blob;
  std::string id;
  TEST_ASSERT_TRUE(packCover("abc", px.data(), blob));
  TEST_ASSERT_TRUE(unpackSavedCover(blob, id, back.data()));
  TEST_ASSERT_EQUAL_STRING("abc", id.c_str());

  // A blob of the right size whose id is all NULs (e.g. a zeroed file) is not a cover.
  std::fill(blob.begin(), blob.begin() + COVER_ID_BYTES, 0);
  TEST_ASSERT_TRUE(unpackCover(blob, id, back.data()));
  TEST_ASSERT_FALSE(unpackSavedCover(blob, id, back.data()));

  blob.resize(10);
  TEST_ASSERT_FALSE(unpackSavedCover(blob, id, back.data()));
}

static std::vector<uint8_t> jpegHead(uint8_t sof, uint16_t h, uint16_t w) {
  std::vector<uint8_t> b = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10};
  for (int i = 0; i < 14; i++) b.push_back(0);  // APP0 payload (length 16 includes its own 2 bytes)
  const uint8_t sofSeg[] = {0xFF, sof, 0x00, 0x11, 0x08, (uint8_t)(h >> 8), (uint8_t)h,
                            (uint8_t)(w >> 8), (uint8_t)w, 0x03};
  b.insert(b.end(), sofSeg, sofSeg + sizeof(sofSeg));
  for (int i = 0; i < 9; i++) b.push_back(0x11);  // 3 components x 3 bytes: SOF length 17 in full
  return b;
}

void test_baseline_size_read() {
  std::vector<uint8_t> b = jpegHead(0xC0, 300, 300);
  uint16_t w = 0, h = 0;
  TEST_ASSERT_TRUE(jpegBaselineSize(b.data(), b.size(), w, h));
  TEST_ASSERT_EQUAL_UINT16(300, w);
  TEST_ASSERT_EQUAL_UINT16(300, h);

  b = jpegHead(0xC0, 200, 4096);  // non-square, upper limit
  TEST_ASSERT_TRUE(jpegBaselineSize(b.data(), b.size(), w, h));
  TEST_ASSERT_EQUAL_UINT16(4096, w);
  TEST_ASSERT_EQUAL_UINT16(200, h);
}

void test_progressive_and_truncated_are_rejected() {
  uint16_t w = 0, h = 0;
  std::vector<uint8_t> b = jpegHead(0xC2, 300, 300);  // progressive
  TEST_ASSERT_FALSE(jpegBaselineSize(b.data(), b.size(), w, h));

  b = jpegHead(0xC0, 300, 300);
  TEST_ASSERT_FALSE(jpegBaselineSize(b.data(), b.size() - 4, w, h));  // cut inside SOF0
  TEST_ASSERT_FALSE(jpegBaselineSize(b.data(), 1, w, h));
  TEST_ASSERT_FALSE(jpegBaselineSize(b.data(), 0, w, h));

  b = jpegHead(0xC0, 300, 300);
  b[0] = 0x00;  // no SOI
  TEST_ASSERT_FALSE(jpegBaselineSize(b.data(), b.size(), w, h));

  b = jpegHead(0xC0, 300, 0);  // width 0
  TEST_ASSERT_FALSE(jpegBaselineSize(b.data(), b.size(), w, h));
  b = jpegHead(0xC0, 0, 300);  // height 0
  TEST_ASSERT_FALSE(jpegBaselineSize(b.data(), b.size(), w, h));
  b = jpegHead(0xC0, 300, 4097);  // too wide
  TEST_ASSERT_FALSE(jpegBaselineSize(b.data(), b.size(), w, h));

  const uint8_t sosFirst[] = {0xFF, 0xD8, 0xFF, 0xDA, 0x00, 0x02};  // SOS before any SOF
  TEST_ASSERT_FALSE(jpegBaselineSize(sosFirst, sizeof(sosFirst), w, h));
}

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  UNITY_BEGIN();
  RUN_TEST(test_scale_choice);
  RUN_TEST(test_baseline_size_read);
  RUN_TEST(test_progressive_and_truncated_are_rejected);
  RUN_TEST(test_resample_identity);
  RUN_TEST(test_resample_average);
  RUN_TEST(test_resample_crops_to_square);
  RUN_TEST(test_resample_upscale_nearest);
  RUN_TEST(test_cover_blob_round_trip);
  RUN_TEST(test_cover_blob_rejects_wrong_size);
  RUN_TEST(test_pack_rejects_bad_id);
  RUN_TEST(test_saved_cover_needs_an_id);
  return UNITY_END();
}
