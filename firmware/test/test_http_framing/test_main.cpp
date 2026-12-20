#include <unity.h>
#include <deque>
#include <string>
#include "core/http_body.h"
#include "core/http_framing.h"

void setUp() {}
void tearDown() {}

// Scripted source, as in test_http_body. Each step is either data (handed out in pieces no larger
// than the reader asks for, nor than `piece`), a "nothing yet" gap of some milliseconds, or the close.
class FakeSource : public BodySource {
 public:
  struct Step {
    enum Kind { Data, Gap, Close } kind;
    std::string data;
    uint32_t gapMs;
  };
  std::deque<Step> steps;
  uint32_t clock = 1000;
  size_t piece = SIZE_MAX;  // the wire delivers at most this many bytes per read
  int idles = 0;

  explicit FakeSource(size_t pieceBytes = SIZE_MAX) : piece(pieceBytes) {}
  void data(const std::string& d) { steps.push_back({Step::Data, d, 0}); }
  void gap(uint32_t ms) { steps.push_back({Step::Gap, "", ms}); }
  void close() { steps.push_back({Step::Close, "", 0}); }

  int read(uint8_t* buf, size_t n) override {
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
    if (k > piece) k = piece;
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

// Reads src through a ChunkedSource the way the transport does (512-byte reads), until -1 or until
// nothing has come for a long time. Returns the decoded bytes.
static std::string drain(ChunkedSource& cs, int* lastRead = nullptr) {
  std::string out;
  uint8_t buf[512];
  int idleRun = 0;
  for (;;) {
    int n = cs.read(buf, sizeof(buf));
    if (lastRead) *lastRead = n;
    if (n < 0) break;
    if (n == 0) {
      if (++idleRun > 100000) break;
      cs.idle();
      continue;
    }
    idleRun = 0;
    out.append((const char*)buf, (size_t)n);
  }
  return out;
}

static const char* const kTwoChunks = "5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n";

void test_framing_choice() {
  TEST_ASSERT_EQUAL(Framing::None, framingFor(204, -1, false));
  TEST_ASSERT_EQUAL(Framing::None, framingFor(304, 10, false));
  TEST_ASSERT_EQUAL(Framing::None, framingFor(200, 0, false));
  TEST_ASSERT_EQUAL(Framing::Length, framingFor(200, 2600, false));
  TEST_ASSERT_EQUAL(Framing::Chunked, framingFor(200, 2600, true));
  TEST_ASSERT_EQUAL(Framing::Chunked, framingFor(200, -1, true));
  TEST_ASSERT_EQUAL(Framing::ToClose, framingFor(200, -1, false));
}

void test_transfer_is_chunked() {
  TEST_ASSERT_TRUE(transferIsChunked("chunked"));
  TEST_ASSERT_TRUE(transferIsChunked("Chunked"));
  TEST_ASSERT_TRUE(transferIsChunked("gzip, chunked"));
  TEST_ASSERT_FALSE(transferIsChunked(""));
  TEST_ASSERT_FALSE(transferIsChunked("gzip"));
  TEST_ASSERT_FALSE(transferIsChunked("chunkedx"));
}

void test_decodes_two_chunks() {
  const size_t pieces[] = {1, 3, 512};
  for (size_t p : pieces) {
    FakeSource src(p);
    src.data(kTwoChunks);
    ChunkedSource cs(src);
    TEST_ASSERT_EQUAL_STRING("hello world", drain(cs).c_str());
    TEST_ASSERT_TRUE(cs.complete());
    TEST_ASSERT_FALSE(cs.malformed());
  }
}

void test_chunk_extensions_and_trailers() {
  const size_t pieces[] = {1, 3, 512};
  for (size_t p : pieces) {
    FakeSource src(p);
    src.data("5;x=1\r\nhello\r\n0\r\nX-T: 1\r\n\r\n");
    ChunkedSource cs(src);
    TEST_ASSERT_EQUAL_STRING("hello", drain(cs).c_str());
    TEST_ASSERT_TRUE(cs.complete());
  }
}

void test_hex_sizes_any_case() {
  const char* const wires[] = {"A\r\n0123456789\r\n0\r\n\r\n", "a\r\n0123456789\r\n0\r\n\r\n"};
  const size_t pieces[] = {1, 3, 512};
  for (size_t p : pieces) {
    for (const char* w : wires) {
      FakeSource src(p);
      src.data(w);
      ChunkedSource cs(src);
      std::string out = drain(cs);
      TEST_ASSERT_EQUAL_UINT32(10, out.size());
      TEST_ASSERT_EQUAL_STRING("0123456789", out.c_str());
      TEST_ASSERT_TRUE(cs.complete());
    }
  }
}

void test_split_at_every_byte() {
  std::string wire = std::string("1F4\r\n") + pattern(500) + "\r\n3;ext\r\nxyz\r\n0\r\nA: b\r\n\r\n";
  FakeSource whole;
  whole.data(wire);
  ChunkedSource csWhole(whole);
  std::string expected = drain(csWhole);
  TEST_ASSERT_TRUE(csWhole.complete());
  TEST_ASSERT_EQUAL_UINT32(503, expected.size());

  FakeSource bytes(1);
  for (char c : wire) {  // every byte a separate delivery, with a wait between them
    bytes.data(std::string(1, c));
    bytes.gap(1);
  }
  ChunkedSource csBytes(bytes);
  TEST_ASSERT_TRUE(drain(csBytes) == expected);
  TEST_ASSERT_TRUE(csBytes.complete());
  TEST_ASSERT_FALSE(csBytes.malformed());
}

void test_closed_mid_body_is_not_complete() {
  const size_t pieces[] = {1, 3, 512};
  for (size_t p : pieces) {
    FakeSource src(p);
    src.data("5\r\nhel");
    src.close();
    ChunkedSource cs(src);
    int last = 0;
    TEST_ASSERT_EQUAL_STRING("hel", drain(cs, &last).c_str());
    TEST_ASSERT_EQUAL_INT(-1, last);
    uint8_t buf[16];
    TEST_ASSERT_EQUAL_INT(-1, cs.read(buf, sizeof(buf)));
    TEST_ASSERT_FALSE(cs.complete());
    TEST_ASSERT_FALSE(cs.malformed());
  }
}

void test_bad_size_line_is_malformed() {
  const size_t pieces[] = {1, 3, 512};
  for (size_t p : pieces) {
    FakeSource src(p);
    src.data("zz\r\n");
    ChunkedSource cs(src);
    uint8_t buf[16];
    TEST_ASSERT_EQUAL_INT(-1, cs.read(buf, sizeof(buf)));
    TEST_ASSERT_TRUE(cs.malformed());
    TEST_ASSERT_FALSE(cs.complete());
    TEST_ASSERT_EQUAL_INT(-1, cs.read(buf, sizeof(buf)));  // stays ended
  }
}

void test_read_body_through_chunked_source() {
  const size_t pieces[] = {1, 3, 512};
  for (size_t p : pieces) {
    FakeSource src(p);
    src.data(kTwoChunks);
    ChunkedSource cs(src);
    std::string out;
    TEST_ASSERT_EQUAL(BodyStatus::Ok, readBody(cs, -1, 16384, 10000, out));
    TEST_ASSERT_EQUAL_STRING("hello world", out.c_str());
    TEST_ASSERT_TRUE(cs.complete());
  }
}

void test_over_cap_is_refused() {
  const size_t pieces[] = {1, 3, 512};
  for (size_t p : pieces) {
    FakeSource src(p);
    src.data(std::string("4E20\r\n") + pattern(20000) + "\r\n0\r\n\r\n");
    ChunkedSource cs(src);
    std::string out;
    TEST_ASSERT_EQUAL(BodyStatus::TooLarge, readBody(cs, -1, 16384, 10000, out));
    TEST_ASSERT_TRUE(out.empty());
  }
}

// ---- Bounded framing (a broken or hostile server must not hold read() or overflow a line) ----

// Hands out the same byte for ever, one per read, then closes after `limit` bytes so a reader that
// never returns still ends. given counts what was taken.
class EndlessSource : public BodySource {
 public:
  EndlessSource(std::string prefix, char fill, size_t limit) : prefix_(std::move(prefix)), fill_(fill), limit_(limit) {}
  size_t given = 0;
  uint32_t clock = 1000;
  int read(uint8_t* buf, size_t n) override {
    if (n == 0) return 0;
    if (given >= limit_) return -1;
    buf[0] = (uint8_t)(given < prefix_.size() ? prefix_[given] : fill_);
    given++;
    return 1;
  }
  uint32_t nowMs() override { return clock; }
  void idle() override { clock++; }

 private:
  std::string prefix_;
  char fill_;
  size_t limit_;
};

static std::string remaining(const FakeSource& src) {
  std::string s;
  for (const auto& st : src.steps) {
    if (st.kind == FakeSource::Step::Data) s += st.data;
  }
  return s;
}

void test_bytes_after_the_body_stay_in_the_source() {
  const size_t pieces[] = {1, 3, 512};
  for (size_t p : pieces) {
    FakeSource src(p);
    src.data(std::string(kTwoChunks) + "HTTP/1.1 200 OK\r\n");
    ChunkedSource cs(src);
    TEST_ASSERT_EQUAL_STRING("hello world", drain(cs).c_str());
    TEST_ASSERT_TRUE(cs.complete());
    TEST_ASSERT_EQUAL_STRING("HTTP/1.1 200 OK\r\n", remaining(src).c_str());
  }
}

void test_overflowing_size_is_malformed() {
  const size_t pieces[] = {1, 3, 512};
  for (size_t p : pieces) {
    FakeSource src(p);
    src.data("100000000\r\nx\r\n0\r\n\r\n");  // 2^32: does not fit 32 bits
    ChunkedSource cs(src);
    TEST_ASSERT_TRUE(drain(cs).empty());
    TEST_ASSERT_TRUE(cs.malformed());
  }
}

void test_size_line_without_digits_is_malformed() {
  const char* const wires[] = {"\r\nhello\r\n0\r\n\r\n", ";x=1\r\nhello\r\n0\r\n\r\n", " 5\r\nhello\r\n0\r\n\r\n"};
  for (const char* w : wires) {
    FakeSource src;
    src.data(w);
    ChunkedSource cs(src);
    TEST_ASSERT_TRUE(drain(cs).empty());
    TEST_ASSERT_TRUE(cs.malformed());
  }
}

void test_missing_crlf_after_data_is_malformed() {
  const size_t pieces[] = {1, 3, 512};
  for (size_t p : pieces) {
    FakeSource src(p);
    src.data("5\r\nhelloX\r\n0\r\n\r\n");
    ChunkedSource cs(src);
    TEST_ASSERT_EQUAL_STRING("hello", drain(cs).c_str());
    TEST_ASSERT_TRUE(cs.malformed());
    TEST_ASSERT_FALSE(cs.complete());
  }
}

// 256 digits on one size line (255 leading zeros, then 5) is a valid size, at the line limit.
void test_size_line_of_256_digits_is_accepted() {
  FakeSource src(3);
  src.data(std::string(255, '0') + "5\r\nhello\r\n0\r\n\r\n");
  ChunkedSource cs(src);
  TEST_ASSERT_EQUAL_STRING("hello", drain(cs).c_str());
  TEST_ASSERT_TRUE(cs.complete());
}

void test_over_long_lines_are_malformed() {
  const std::string wires[] = {
      std::string(300, '0') + "5\r\nhello\r\n0\r\n\r\n",          // size line
      "5;" + std::string(300, 'x') + "\r\nhello\r\n0\r\n\r\n",       // extension
      "5\r\nhello\r\n0\r\nX-T: " + std::string(300, 'y') + "\r\n\r\n",  // trailer line
  };
  for (const std::string& w : wires) {
    FakeSource src(512);
    src.data(w);
    ChunkedSource cs(src);
    drain(cs);
    TEST_ASSERT_TRUE(cs.malformed());
    TEST_ASSERT_FALSE(cs.complete());
  }
}

// Endless leading zeros: each read() returns after a bounded number of framing bytes, so the
// caller's time limit is checked, and the over-long line ends the body as malformed.
void test_endless_zeros_never_hold_read() {
  EndlessSource src("", '0', 100000);
  ChunkedSource cs(src);
  uint8_t buf[512];
  TEST_ASSERT_EQUAL_INT(0, cs.read(buf, sizeof(buf)));
  TEST_ASSERT_TRUE(src.given <= 64);
  int n = 0;
  for (int i = 0; i < 100 && n == 0; i++) n = cs.read(buf, sizeof(buf));
  TEST_ASSERT_EQUAL_INT(-1, n);
  TEST_ASSERT_TRUE(cs.malformed());
  TEST_ASSERT_TRUE(src.given <= 257);
}

// Endless short trailer lines: never over-long, so only the caller's time limit can end them.
class TrailerFlood : public BodySource {
 public:
  size_t given = 0;
  uint32_t clock = 1000;
  int read(uint8_t* buf, size_t n) override {
    static const char kHead[] = "0\r\n";
    static const char kLine[] = "X: y\r\n";
    if (n == 0) return 0;
    if (given > 10000000) return -1;  // a reader that never returns still ends
    size_t i = given++;
    buf[0] = (uint8_t)(i < 3 ? kHead[i] : kLine[(i - 3) % 6]);
    return 1;
  }
  uint32_t nowMs() override { return clock; }
  void idle() override { clock++; }
};

void test_trailer_flood_times_out() {
  TrailerFlood src;
  ChunkedSource cs(src);
  uint8_t buf[512];
  TEST_ASSERT_EQUAL_INT(0, cs.read(buf, sizeof(buf)));
  TEST_ASSERT_TRUE(src.given <= 64);
  std::string out;
  TEST_ASSERT_EQUAL(BodyStatus::Timeout, readBody(cs, -1, 16384, 100, out));
  TEST_ASSERT_FALSE(cs.complete());
  TEST_ASSERT_TRUE(src.given < 100000);
}

void test_framing_choice_1xx() {
  TEST_ASSERT_EQUAL(Framing::None, framingFor(100, -1, false));
  TEST_ASSERT_EQUAL(Framing::None, framingFor(101, 10, true));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_bytes_after_the_body_stay_in_the_source);
  RUN_TEST(test_overflowing_size_is_malformed);
  RUN_TEST(test_size_line_without_digits_is_malformed);
  RUN_TEST(test_missing_crlf_after_data_is_malformed);
  RUN_TEST(test_size_line_of_256_digits_is_accepted);
  RUN_TEST(test_over_long_lines_are_malformed);
  RUN_TEST(test_endless_zeros_never_hold_read);
  RUN_TEST(test_trailer_flood_times_out);
  RUN_TEST(test_framing_choice_1xx);
  RUN_TEST(test_framing_choice);
  RUN_TEST(test_transfer_is_chunked);
  RUN_TEST(test_decodes_two_chunks);
  RUN_TEST(test_chunk_extensions_and_trailers);
  RUN_TEST(test_hex_sizes_any_case);
  RUN_TEST(test_split_at_every_byte);
  RUN_TEST(test_closed_mid_body_is_not_complete);
  RUN_TEST(test_bad_size_line_is_malformed);
  RUN_TEST(test_read_body_through_chunked_source);
  RUN_TEST(test_over_cap_is_refused);
  return UNITY_END();
}
