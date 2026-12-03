#include <unity.h>
#include <deque>
#include <new>
#include <string>
#include <vector>
#include "core/http_body.h"

void setUp() {}
void tearDown() {}

// Scripted source. Each step is either data (handed out in pieces no larger than the reader
// asks for), a "nothing yet" gap of some milliseconds, or the close.
class FakeSource : public BodySource {
 public:
  struct Step {
    enum Kind { Data, Gap, Close } kind;
    std::string data;
    uint32_t gapMs;
  };
  std::deque<Step> steps;
  uint32_t clock = 1000;
  size_t maxAsked = 0;
  int reads = 0;
  int idles = 0;

  void data(const std::string& d) { steps.push_back({Step::Data, d, 0}); }
  void gap(uint32_t ms) { steps.push_back({Step::Gap, "", ms}); }
  void close() { steps.push_back({Step::Close, "", 0}); }

  int read(uint8_t* buf, size_t n) override {
    reads++;
    if (n > maxAsked) maxAsked = n;
    if (steps.empty()) return 0;  // nothing more ever arrives: only a timeout ends this
    Step& s = steps.front();
    if (s.kind == Step::Close) return -1;
    if (s.kind == Step::Gap) {
      if (s.gapMs == 0) {
        steps.pop_front();
        return read(buf, n);
      }
      return 0;
    }
    size_t k = s.data.size() < n ? s.data.size() : n;
    for (size_t i = 0; i < k; i++) buf[i] = (uint8_t)s.data[i];
    s.data.erase(0, k);
    if (s.data.empty()) steps.pop_front();
    return (int)k;
  }
  uint32_t nowMs() override { return clock; }
  void idle() override {
    idles++;
    clock++;
    if (!steps.empty() && steps.front().kind == Step::Gap && steps.front().gapMs > 0) steps.front().gapMs--;
  }
};

static std::string pattern(size_t n) {
  std::string s;
  for (size_t i = 0; i < n; i++) s += (char)('a' + i % 26);
  return s;
}

void test_reads_exact_content_length_in_small_pieces() {
  FakeSource src;
  std::string body = pattern(2654);  // a real currently-playing reply size
  src.data(body);
  src.data("trailing bytes past Content-Length must not be read");
  std::string out;
  TEST_ASSERT_EQUAL(BodyStatus::Ok, readBody(src, 2654, 16384, 10000, out));
  TEST_ASSERT_EQUAL_UINT32(2654, out.size());
  TEST_ASSERT_TRUE(out == body);
  TEST_ASSERT_TRUE(src.maxAsked <= BODY_CHUNK_BYTES);
}

void test_reserves_once_for_known_length() {
  FakeSource src;
  src.data(pattern(3000));
  std::vector<uint8_t> out;
  TEST_ASSERT_EQUAL(BodyStatus::Ok, readBody(src, 3000, 32768, 10000, out));
  TEST_ASSERT_EQUAL_UINT32(3000, out.size());
  TEST_ASSERT_EQUAL_UINT32(3000, out.capacity());  // reserved exactly; no growth reallocations
  TEST_ASSERT_EQUAL_UINT8('a', out[0]);
  TEST_ASSERT_EQUAL_UINT8('a' + 2999 % 26, out[2999]);
}

void test_zero_length_returns_at_once() {
  FakeSource src;  // nothing scripted: a read would only ever return 0
  std::string out = "stale";
  TEST_ASSERT_EQUAL(BodyStatus::Ok, readBody(src, 0, 16384, 10000, out));
  TEST_ASSERT_TRUE(out.empty());
  TEST_ASSERT_EQUAL(0, src.reads);
}

void test_waits_through_gaps() {
  FakeSource src;
  src.data("hello ");
  src.gap(500);
  src.data("world");
  std::string out;
  TEST_ASSERT_EQUAL(BodyStatus::Ok, readBody(src, 11, 16384, 10000, out));
  TEST_ASSERT_EQUAL_STRING("hello world", out.c_str());
  TEST_ASSERT_TRUE(src.idles >= 500);
}

void test_truncated_when_closed_early() {
  FakeSource src;
  src.data(pattern(1000));
  src.close();
  std::string out;
  TEST_ASSERT_EQUAL(BodyStatus::Truncated, readBody(src, 2654, 16384, 10000, out));
  TEST_ASSERT_TRUE(out.empty());
  TEST_ASSERT_TRUE(out.capacity() < 32);  // memory released, not just cleared
}

void test_timeout_when_data_stops() {
  FakeSource src;
  src.data(pattern(100));  // then silence, never closed
  std::string out;
  TEST_ASSERT_EQUAL(BodyStatus::Timeout, readBody(src, 2654, 16384, 10000, out));
  TEST_ASSERT_TRUE(out.empty());
  TEST_ASSERT_EQUAL(10000, src.idles);
}

void test_timeout_counts_from_last_data() {
  FakeSource src;
  src.data("a");
  src.gap(9000);
  src.data("b");
  src.gap(9000);
  src.data("c");
  std::string out;
  TEST_ASSERT_EQUAL(BodyStatus::Ok, readBody(src, 3, 16384, 10000, out));
  TEST_ASSERT_EQUAL_STRING("abc", out.c_str());
}

void test_timeout_survives_clock_rollover() {
  FakeSource src;
  src.clock = UINT32_MAX - 5;
  src.data("x");
  src.gap(20);
  src.data("y");
  std::string out;
  TEST_ASSERT_EQUAL(BodyStatus::Ok, readBody(src, 2, 16384, 10000, out));
  TEST_ASSERT_EQUAL_STRING("xy", out.c_str());
}

void test_content_length_over_cap_refused_before_reading() {
  FakeSource src;
  src.data(pattern(20000));
  std::string out;
  TEST_ASSERT_EQUAL(BodyStatus::TooLarge, readBody(src, 20000, 16384, 10000, out));
  TEST_ASSERT_TRUE(out.empty());
  TEST_ASSERT_EQUAL(0, src.reads);
}

void test_content_length_equal_to_cap_accepted() {
  FakeSource src;
  src.data(pattern(4096));
  std::vector<uint8_t> out;
  TEST_ASSERT_EQUAL(BodyStatus::Ok, readBody(src, 4096, 4096, 10000, out));
  TEST_ASSERT_EQUAL_UINT32(4096, out.size());
}

void test_unknown_length_reads_until_close() {
  FakeSource src;
  std::string body = pattern(1500);
  src.data(body);
  src.gap(10);
  src.close();
  std::string out;
  TEST_ASSERT_EQUAL(BodyStatus::Ok, readBody(src, -1, 16384, 10000, out));
  TEST_ASSERT_TRUE(out == body);
}

void test_unknown_length_over_cap_refused() {
  FakeSource src;
  src.data(pattern(5000));
  src.close();
  std::string out;
  TEST_ASSERT_EQUAL(BodyStatus::TooLarge, readBody(src, -1, 4096, 10000, out));
  TEST_ASSERT_TRUE(out.empty());
  TEST_ASSERT_TRUE(src.reads <= 9);  // stopped at the cap, did not drain the rest
}

void test_unknown_length_times_out_without_close() {
  FakeSource src;
  src.data(pattern(10));
  std::string out;
  TEST_ASSERT_EQUAL(BodyStatus::Timeout, readBody(src, -1, 16384, 10000, out));
  TEST_ASSERT_TRUE(out.empty());
}

// A buffer whose allocation fails, as a reserve or growth does on the device when the heap is short.
struct FailingBuffer : std::vector<uint8_t> {
  size_t failReserveAbove = SIZE_MAX;
  size_t failGrowAbove = SIZE_MAX;
  void reserve(size_t n) {
    if (n > failReserveAbove) throw std::bad_alloc();
    std::vector<uint8_t>::reserve(n);
  }
  template <class It>
  iterator insert(const_iterator pos, It first, It last) {
    if (size() + (size_t)(last - first) > failGrowAbove) throw std::bad_alloc();
    return std::vector<uint8_t>::insert(pos, first, last);
  }
};

void test_failed_reserve_is_no_memory() {
  FakeSource src;
  src.data(pattern(2654));
  FailingBuffer out;
  out.failReserveAbove = 2548;  // the largest free block once seen on the device
  TEST_ASSERT_EQUAL(BodyStatus::NoMemory, readBody(src, 2654, 16384, 10000, out));
  TEST_ASSERT_TRUE(out.empty());
}

void test_failed_growth_is_no_memory() {
  FakeSource src;
  src.data(pattern(3000));
  src.close();
  FailingBuffer out;
  out.failGrowAbove = 2000;
  TEST_ASSERT_EQUAL(BodyStatus::NoMemory, readBody(src, -1, 16384, 10000, out));
  TEST_ASSERT_TRUE(out.empty());
}

void test_status_names() {
  TEST_ASSERT_EQUAL_STRING("ok", bodyStatusName(BodyStatus::Ok));
  TEST_ASSERT_EQUAL_STRING("too large", bodyStatusName(BodyStatus::TooLarge));
  TEST_ASSERT_EQUAL_STRING("truncated", bodyStatusName(BodyStatus::Truncated));
  TEST_ASSERT_EQUAL_STRING("timeout", bodyStatusName(BodyStatus::Timeout));
  TEST_ASSERT_EQUAL_STRING("no memory", bodyStatusName(BodyStatus::NoMemory));
}

void test_expected_body_length() {
  TEST_ASSERT_EQUAL_INT32(0, expectedBodyLength(204, -1));  // nothing playing: no body, maybe no close
  TEST_ASSERT_EQUAL_INT32(0, expectedBodyLength(304, 120));
  TEST_ASSERT_EQUAL_INT32(0, expectedBodyLength(100, -1));
  TEST_ASSERT_EQUAL_INT32(2654, expectedBodyLength(200, 2654));
  TEST_ASSERT_EQUAL_INT32(-1, expectedBodyLength(200, -1));
  TEST_ASSERT_EQUAL_INT32(-1, expectedBodyLength(401, -1));
  TEST_ASSERT_EQUAL_INT32(75, expectedBodyLength(429, 75));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_reads_exact_content_length_in_small_pieces);
  RUN_TEST(test_reserves_once_for_known_length);
  RUN_TEST(test_zero_length_returns_at_once);
  RUN_TEST(test_waits_through_gaps);
  RUN_TEST(test_truncated_when_closed_early);
  RUN_TEST(test_timeout_when_data_stops);
  RUN_TEST(test_timeout_counts_from_last_data);
  RUN_TEST(test_timeout_survives_clock_rollover);
  RUN_TEST(test_content_length_over_cap_refused_before_reading);
  RUN_TEST(test_content_length_equal_to_cap_accepted);
  RUN_TEST(test_unknown_length_reads_until_close);
  RUN_TEST(test_unknown_length_over_cap_refused);
  RUN_TEST(test_unknown_length_times_out_without_close);
  RUN_TEST(test_failed_reserve_is_no_memory);
  RUN_TEST(test_failed_growth_is_no_memory);
  RUN_TEST(test_status_names);
  RUN_TEST(test_expected_body_length);
  return UNITY_END();
}
