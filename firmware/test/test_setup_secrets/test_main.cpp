#include <unity.h>

#include <map>
#include <string>

#include "core/ports.h"
#include "core/setup_qr.h"
#include "core/setup_secrets.h"

class FakeStore : public KeyValueStore {
 public:
  std::map<std::string, std::string> data;
  int puts = 0;
  bool failPut = false;

  bool getString(const char* key, std::string& out) override {
    auto it = data.find(key);
    if (it == data.end()) return false;
    out = it->second;
    return true;
  }
  bool putString(const char* key, const std::string& v) override {
    puts++;
    if (failPut) return false;
    data[key] = v;
    return true;
  }
  bool remove(const char* key) override { return data.erase(key) > 0; }
};

static uint8_t g_next = 0;
static int g_highLeft = 0;

static void countingRandom(uint8_t* out, size_t n) {
  for (size_t i = 0; i < n; i++) out[i] = g_next++;
}

static void otherRandom(uint8_t* out, size_t n) {
  for (size_t i = 0; i < n; i++) out[i] = (uint8_t)(100 + 7 * i);
}

static void biasedRandom(uint8_t* out, size_t n) {
  for (size_t i = 0; i < n; i++) {
    if (g_highLeft > 0) {
      g_highLeft--;
      out[i] = 250;
    } else {
      out[i] = g_next++;
    }
  }
}

static FakeStore* store;

void setUp() {
  g_next = 0;
  g_highLeft = 0;
  store = new FakeStore();
}
void tearDown() { delete store; }

void test_creates_valid_secrets_and_stores_both() {
  setup_secrets::Secrets s = setup_secrets::loadOrCreate(*store, countingRandom);
  TEST_ASSERT_TRUE(setup_secrets::valid(s.setupCode, setup_secrets::CODE_LEN));
  TEST_ASSERT_TRUE(setup_secrets::valid(s.apPassword, setup_secrets::AP_PASS_LEN));
  TEST_ASSERT_EQUAL_STRING(s.setupCode.c_str(), store->data["setup_code"].c_str());
  TEST_ASSERT_EQUAL_STRING(s.apPassword.c_str(), store->data["ap_pass"].c_str());
}

void test_reuses_stored_secrets() {
  setup_secrets::Secrets a = setup_secrets::loadOrCreate(*store, countingRandom);
  int putsAfterFirst = store->puts;
  setup_secrets::Secrets b = setup_secrets::loadOrCreate(*store, otherRandom);
  TEST_ASSERT_EQUAL_STRING(a.setupCode.c_str(), b.setupCode.c_str());
  TEST_ASSERT_EQUAL_STRING(a.apPassword.c_str(), b.apPassword.c_str());
  TEST_ASSERT_EQUAL_INT(putsAfterFirst, store->puts);
}

static void expectRegenerated(const char* code, const char* pass, bool hasCode, bool hasPass) {
  delete store;
  store = new FakeStore();
  if (hasCode) store->data["setup_code"] = code;
  if (hasPass) store->data["ap_pass"] = pass;
  setup_secrets::Secrets s = setup_secrets::loadOrCreate(*store, countingRandom);
  TEST_ASSERT_TRUE(setup_secrets::valid(s.setupCode, setup_secrets::CODE_LEN));
  TEST_ASSERT_TRUE(setup_secrets::valid(s.apPassword, setup_secrets::AP_PASS_LEN));
  TEST_ASSERT_EQUAL_STRING(s.setupCode.c_str(), store->data["setup_code"].c_str());
  TEST_ASSERT_EQUAL_STRING(s.apPassword.c_str(), store->data["ap_pass"].c_str());
  TEST_ASSERT_EQUAL_INT(2, store->puts);
}

void test_regenerates_both_when_one_is_missing_or_invalid() {
  expectRegenerated("abcdefgh", "", true, false);                 // only the code
  expectRegenerated("", "abcdefghjk", false, true);               // only the password
  expectRegenerated("abcdefg", "abcdefghjk", true, true);         // code of length 7
  expectRegenerated("abcdefgh", "abcdefgh;k", true, true);        // password with ';'
  expectRegenerated("abcdefgh", "Abcdefghjk", true, true);        // uppercase letter
}

void test_no_modulo_bias_path() {
  g_highLeft = 40;
  setup_secrets::Secrets s = setup_secrets::loadOrCreate(*store, biasedRandom);
  TEST_ASSERT_TRUE(setup_secrets::valid(s.setupCode, setup_secrets::CODE_LEN));
  TEST_ASSERT_TRUE(setup_secrets::valid(s.apPassword, setup_secrets::AP_PASS_LEN));
}

void test_failed_write_still_returns_pair() {
  store->failPut = true;
  setup_secrets::Secrets s = setup_secrets::loadOrCreate(*store, countingRandom);
  TEST_ASSERT_TRUE(setup_secrets::valid(s.setupCode, setup_secrets::CODE_LEN));
  TEST_ASSERT_TRUE(setup_secrets::valid(s.apPassword, setup_secrets::AP_PASS_LEN));
}

void test_longest_payload_fits_qr_version_2() {
  std::string p = setup_qr::payload("AlbumDisplay-4F2A", std::string(8, 'z'), std::string(10, 'z'));
  TEST_ASSERT_TRUE(p.size() <= setup_secrets::QR_V2_L_BYTES);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_creates_valid_secrets_and_stores_both);
  RUN_TEST(test_reuses_stored_secrets);
  RUN_TEST(test_regenerates_both_when_one_is_missing_or_invalid);
  RUN_TEST(test_no_modulo_bias_path);
  RUN_TEST(test_failed_write_still_returns_pair);
  RUN_TEST(test_longest_payload_fits_qr_version_2);
  return UNITY_END();
}
