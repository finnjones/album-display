#include <unity.h>
#include <string.h>
#include <string>
#include "core/update_policy.h"

using namespace update_policy;

void setUp() {}
void tearDown() {}

// Base64 of the 64 bytes 0x00..0x3F: 86 characters then "==".
static const char* kSig = "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8gISIjJCUmJygpKissLS4vMDEyMzQ1Njc4OTo7PD0+Pw==";
static const char* kSig63 = "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8gISIjJCUmJygpKissLS4vMDEyMzQ1Njc4OTo7PD0+";
static const char* kSig65 = "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8gISIjJCUmJygpKissLS4vMDEyMzQ1Njc4OTo7PD0+P0A=";

static Request good() {
  Request r;
  r.keyOk = true;
  r.hasLength = true;
  r.contentLength = 1000;
  r.signatureB64 = kSig;
  r.hotspotUp = false;
  r.updateRunning = false;
  return r;
}

static void expect(Verdict v, int status, const char* reason) {
  TEST_ASSERT_EQUAL(status, v.status);
  TEST_ASSERT_EQUAL_STRING(reason, v.reason);
}

void test_admit_accepts_a_good_request() { expect(admit(good(), 2000), 0, ""); }

void test_admit_wrong_key_is_401() {
  Request r = good();
  r.keyOk = false;
  expect(admit(r, 2000), 401, "unauthorized");
}

void test_admit_hotspot_is_busy() {
  Request r = good();
  r.hotspotUp = true;
  expect(admit(r, 2000), 409, "busy");
}

void test_admit_update_running_is_busy() {
  Request r = good();
  r.updateRunning = true;
  expect(admit(r, 2000), 409, "busy");
}

void test_admit_missing_length_is_400() {
  Request r = good();
  r.hasLength = false;
  expect(admit(r, 2000), 400, "bad_request");
}

void test_admit_undecodable_signature_is_400() {
  Request r = good();
  r.signatureB64 = "not a signature";
  expect(admit(r, 2000), 400, "bad_request");
  r.signatureB64 = "";
  expect(admit(r, 2000), 400, "bad_request");
}

void test_admit_zero_length_is_413() {
  Request r = good();
  r.contentLength = 0;
  expect(admit(r, 2000), 413, "too_large");
}

void test_admit_slot_boundary() {
  Request r = good();
  r.contentLength = 2000;
  expect(admit(r, 2000), 0, "");
  r.contentLength = 2001;
  expect(admit(r, 2000), 413, "too_large");
}

void test_admit_wrong_key_beats_too_large() {
  Request r = good();
  r.keyOk = false;
  r.contentLength = 99999;
  expect(admit(r, 2000), 401, "unauthorized");
}

void test_admit_busy_beats_bad_signature() {
  Request r = good();
  r.hotspotUp = true;
  r.signatureB64 = "x";
  expect(admit(r, 2000), 409, "busy");
}

void test_admit_bad_request_beats_too_large() {
  Request r = good();
  r.hasLength = false;
  r.contentLength = 99999;
  expect(admit(r, 2000), 400, "bad_request");
}

void test_decode_valid_signature() {
  uint8_t out[SIG_LEN];
  memset(out, 0xEE, sizeof out);
  TEST_ASSERT_TRUE(decodeSignature(kSig, out));
  for (size_t i = 0; i < SIG_LEN; i++) TEST_ASSERT_EQUAL_UINT8(i, out[i]);
}

void test_decode_rejects_wrong_lengths() {
  uint8_t out[SIG_LEN];
  std::string s = kSig;
  TEST_ASSERT_FALSE(decodeSignature(s.substr(0, 87), out));
  TEST_ASSERT_FALSE(decodeSignature(s + "A", out));
  TEST_ASSERT_FALSE(decodeSignature("", out));
}

void test_decode_rejects_63_and_65_bytes() {
  uint8_t out[SIG_LEN];
  TEST_ASSERT_FALSE(decodeSignature(kSig63, out));
  TEST_ASSERT_FALSE(decodeSignature(kSig65, out));
}

void test_decode_rejects_url_safe_alphabet() {
  uint8_t out[SIG_LEN];
  std::string s = kSig;
  std::string dash = s;
  dash[4] = '-';
  std::string under = s;
  under[4] = '_';
  TEST_ASSERT_FALSE(decodeSignature(dash, out));
  TEST_ASSERT_FALSE(decodeSignature(under, out));
}

void test_decode_accepts_plus_and_slash() {
  // 64 bytes of 0xFB give "+" runs, 0xFF give "/" runs.
  uint8_t out[SIG_LEN];
  std::string plus = std::string(84, '+') + "+g==";
  std::string slash = std::string(84, '/') + "/w==";
  TEST_ASSERT_TRUE(decodeSignature(plus, out));
  TEST_ASSERT_EQUAL_UINT8(0xFB, out[0]);
  TEST_ASSERT_TRUE(decodeSignature(slash, out));
  TEST_ASSERT_EQUAL_UINT8(0xFF, out[0]);
  TEST_ASSERT_EQUAL_UINT8(0xFF, out[63]);
}

void test_decode_rejects_missing_padding() {
  uint8_t out[SIG_LEN];
  std::string s = kSig;
  TEST_ASSERT_FALSE(decodeSignature(s.substr(0, 86), out));
  TEST_ASSERT_FALSE(decodeSignature(s.substr(0, 86) + "A=", out));
}

void test_decode_rejects_embedded_space_and_newline() {
  uint8_t out[SIG_LEN];
  std::string s = kSig;
  std::string sp = s;
  sp[10] = ' ';
  std::string nl = s;
  nl[10] = '\n';
  TEST_ASSERT_FALSE(decodeSignature(sp, out));
  TEST_ASSERT_FALSE(decodeSignature(nl, out));
  TEST_ASSERT_FALSE(decodeSignature(s + " ", out));
}

void test_decode_rejects_padding_in_the_middle() {
  uint8_t out[SIG_LEN];
  std::string s = kSig;
  s[40] = '=';
  TEST_ASSERT_FALSE(decodeSignature(s, out));
}

void test_verdict_each_finish() {
  expect(verdict(Finish::Ok), 200, "");
  expect(verdict(Finish::SizeMismatch), 400, "size_mismatch");
  expect(verdict(Finish::BadSignature), 422, "bad_signature");
  expect(verdict(Finish::WriteFailed), 500, "write_failed");
  expect(verdict(Finish::Timeout), 408, "timeout");
}

void test_stalled_threshold() {
  TEST_ASSERT_FALSE(stalled(1000, 1000 + 14999));
  TEST_ASSERT_TRUE(stalled(1000, 1000 + 15000));
  TEST_ASSERT_TRUE(stalled(1000, 1000 + 40000));
  TEST_ASSERT_FALSE(stalled(1000, 1000));
}

void test_stalled_across_wrap() {
  uint32_t last = 0xFFFFFFFFu - 5000;
  TEST_ASSERT_FALSE(stalled(last, last + 14999));  // wraps past zero
  TEST_ASSERT_TRUE(stalled(last, last + 15000));
}

void test_percent() {
  TEST_ASSERT_EQUAL(0, percent(0, 100));
  TEST_ASSERT_EQUAL(50, percent(50, 100));
  TEST_ASSERT_EQUAL(100, percent(100, 100));
  TEST_ASSERT_EQUAL(100, percent(200, 100));
  TEST_ASSERT_EQUAL(0, percent(5, 0));
  TEST_ASSERT_EQUAL(0, percent(0, 0));
}

void test_percent_large_values_do_not_overflow() {
  TEST_ASSERT_EQUAL(50, percent(2000000000u, 4000000000u));
  TEST_ASSERT_EQUAL(100, percent(4000000000u, 4000000000u));
}

void test_parse_content_length() {
  uint32_t v = 99;
  TEST_ASSERT_TRUE(parseContentLength("1", v));
  TEST_ASSERT_EQUAL_UINT32(1, v);
  TEST_ASSERT_TRUE(parseContentLength("1234567", v));
  TEST_ASSERT_EQUAL_UINT32(1234567, v);
  TEST_ASSERT_TRUE(parseContentLength("0", v));
  TEST_ASSERT_EQUAL_UINT32(0, v);
  TEST_ASSERT_TRUE(parseContentLength("4294967295", v));
  TEST_ASSERT_EQUAL_UINT32(4294967295u, v);
}

void test_parse_content_length_rejects_what_does_not_fit_or_is_not_a_number() {
  uint32_t v = 7;
  TEST_ASSERT_FALSE(parseContentLength("", v));
  TEST_ASSERT_FALSE(parseContentLength("4294967296", v));
  TEST_ASSERT_FALSE(parseContentLength("99999999999999999999", v));
  TEST_ASSERT_FALSE(parseContentLength("-1", v));
  TEST_ASSERT_FALSE(parseContentLength("+5", v));
  TEST_ASSERT_FALSE(parseContentLength("12a", v));
  TEST_ASSERT_FALSE(parseContentLength(" 12", v));
  TEST_ASSERT_FALSE(parseContentLength("12 ", v));
  TEST_ASSERT_FALSE(parseContentLength("1.5", v));
  TEST_ASSERT_FALSE(parseContentLength("0x10", v));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_admit_accepts_a_good_request);
  RUN_TEST(test_admit_wrong_key_is_401);
  RUN_TEST(test_admit_hotspot_is_busy);
  RUN_TEST(test_admit_update_running_is_busy);
  RUN_TEST(test_admit_missing_length_is_400);
  RUN_TEST(test_admit_undecodable_signature_is_400);
  RUN_TEST(test_admit_zero_length_is_413);
  RUN_TEST(test_admit_slot_boundary);
  RUN_TEST(test_admit_wrong_key_beats_too_large);
  RUN_TEST(test_admit_busy_beats_bad_signature);
  RUN_TEST(test_admit_bad_request_beats_too_large);
  RUN_TEST(test_decode_valid_signature);
  RUN_TEST(test_decode_rejects_wrong_lengths);
  RUN_TEST(test_decode_rejects_63_and_65_bytes);
  RUN_TEST(test_decode_rejects_url_safe_alphabet);
  RUN_TEST(test_decode_accepts_plus_and_slash);
  RUN_TEST(test_decode_rejects_missing_padding);
  RUN_TEST(test_decode_rejects_embedded_space_and_newline);
  RUN_TEST(test_decode_rejects_padding_in_the_middle);
  RUN_TEST(test_verdict_each_finish);
  RUN_TEST(test_stalled_threshold);
  RUN_TEST(test_stalled_across_wrap);
  RUN_TEST(test_percent);
  RUN_TEST(test_percent_large_values_do_not_overflow);
  RUN_TEST(test_parse_content_length);
  RUN_TEST(test_parse_content_length_rejects_what_does_not_fit_or_is_not_a_number);
  return UNITY_END();
}
