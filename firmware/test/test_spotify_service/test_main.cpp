#include <unity.h>
#include <stdio.h>
#include <deque>
#include <map>
#include <string>
#include <vector>
#include "core/ports.h"
#include "core/spotify_service.h"

// One counter shared by both fakes, so tests can order store writes against HTTP requests.
static uint32_t g_seq = 0;

struct StoreOp {
  std::string kind;  // "put" or "remove"
  std::string key;
  uint32_t seq;
};

class FakeStore : public KeyValueStore {
 public:
  std::map<std::string, std::string> data;
  std::vector<StoreOp> ops;
  bool failPut = false;

  bool getString(const char* key, std::string& out) override {
    auto it = data.find(key);
    if (it == data.end()) return false;
    out = it->second;
    return true;
  }
  bool putString(const char* key, const std::string& v) override {
    ops.push_back({"put", key, ++g_seq});
    if (failPut) return false;
    data[key] = v;
    return true;
  }
  bool remove(const char* key) override {
    ops.push_back({"remove", key, ++g_seq});
    return data.erase(key) > 0;
  }
  bool has(const char* key) const { return data.count(key) > 0; }
};

struct HttpRequest {
  std::string method;  // "GET" or "POST"
  std::string url;
  std::string bearerOrForm;
  uint32_t seq;
};

class FakeHttp : public HttpTransport {
 public:
  std::deque<HttpResponse> script;
  std::vector<HttpRequest> requests;

  HttpResponse get(const std::string& url, const std::string& bearer) override {
    requests.push_back({"GET", url, bearer, ++g_seq});
    return next();
  }
  HttpResponse postForm(const std::string& url, const std::string& form) override {
    requests.push_back({"POST", url, form, ++g_seq});
    return next();
  }
  bool download(const std::string&, std::vector<uint8_t>&, size_t) override { return false; }

 private:
  HttpResponse next() {
    if (script.empty()) return {0, "", 0};  // unscripted request looks like a network failure
    HttpResponse r = script.front();
    script.pop_front();
    return r;
  }
};

static const char* TOKEN_URL = "https://accounts.spotify.com/api/token";
static const char* NOW_URL =
    "https://api.spotify.com/v1/me/player/currently-playing?additional_types=episode";
static const char* RECENT_URL = "https://api.spotify.com/v1/me/player/recently-played?limit=1";
static const char* ACCESS = "FAKE_ACCESS_TOKEN_NOT_REAL";
static const char* ROTATED = "FAKE_ROTATED_REFRESH_TOKEN_NOT_REAL";
static const char* REFRESH_FORM = "grant_type=refresh_token&refresh_token=R&client_id=C";

// pio runs native tests from firmware/; fall back to the repo root for other launchers.
static std::string fixture(const char* name) {
  const char* prefixes[] = {"test/fixtures/", "firmware/test/fixtures/"};
  for (const char* prefix : prefixes) {
    FILE* f = fopen((std::string(prefix) + name).c_str(), "rb");
    if (!f) continue;
    std::string out;
    char buf[512];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    fclose(f);
    return out;
  }
  TEST_FAIL_MESSAGE(name);
  return "";
}

static HttpResponse ok(const char* fixtureName) { return {200, fixture(fixtureName), 0}; }
static HttpResponse status(int code) { return {code, "", 0}; }

static FakeStore* store;
static FakeHttp* http;

void setUp() {
  g_seq = 0;
  store = new FakeStore();
  http = new FakeHttp();
  store->data["sp_client"] = "C";
  store->data["sp_refresh"] = "R";
}

void tearDown() {
  delete store;
  delete http;
}

void test_first_poll_refreshes_then_gets() {
  SpotifyService svc(*http, *store);
  TEST_ASSERT_TRUE(svc.status() == LinkStatus::Linked);

  // Start just before millis() wraps so the expiry checks below cross the rollover.
  const uint32_t t0 = UINT32_MAX - 1000;
  http->script = {ok("token_ok.json"), ok("track_playing.json")};
  PollResult r = svc.pollNowPlaying(t0);

  TEST_ASSERT_EQUAL(2, http->requests.size());
  TEST_ASSERT_EQUAL_STRING("POST", http->requests[0].method.c_str());
  TEST_ASSERT_EQUAL_STRING(TOKEN_URL, http->requests[0].url.c_str());
  TEST_ASSERT_EQUAL_STRING(REFRESH_FORM, http->requests[0].bearerOrForm.c_str());
  TEST_ASSERT_TRUE(http->requests[0].bearerOrForm.find("client_secret") == std::string::npos);
  TEST_ASSERT_EQUAL_STRING("GET", http->requests[1].method.c_str());
  TEST_ASSERT_EQUAL_STRING(NOW_URL, http->requests[1].url.c_str());
  TEST_ASSERT_EQUAL_STRING(ACCESS, http->requests[1].bearerOrForm.c_str());
  TEST_ASSERT_TRUE(r.np.state == PlayState::Playing);
  TEST_ASSERT_EQUAL_STRING("5Idv7CsthuLu48CSGnB63M", r.np.coverId.c_str());
  TEST_ASSERT_TRUE(r.link == LinkStatus::Linked);
  TEST_ASSERT_FALSE(r.networkError);
  TEST_ASSERT_FALSE(r.rateLimited);

  // 61 s before expiry (3600 s token): cached token reused, no refresh.
  http->script = {ok("track_playing.json")};
  svc.pollNowPlaying(t0 + (3600 - 61) * 1000u);
  TEST_ASSERT_EQUAL(3, http->requests.size());
  TEST_ASSERT_EQUAL_STRING("GET", http->requests[2].method.c_str());

  // Recently played shares the token.
  http->script = {ok("recently_played.json")};
  r = svc.pollRecentlyPlayed(t0 + (3600 - 61) * 1000u);
  TEST_ASSERT_EQUAL(4, http->requests.size());
  TEST_ASSERT_EQUAL_STRING(RECENT_URL, http->requests[3].url.c_str());
  TEST_ASSERT_EQUAL_STRING(ACCESS, http->requests[3].bearerOrForm.c_str());
  TEST_ASSERT_TRUE(r.np.state == PlayState::Paused);
  TEST_ASSERT_TRUE(r.np.hasCover);

  // 59 s before expiry: refresh first.
  http->script = {ok("token_ok.json"), ok("track_playing.json")};
  svc.pollNowPlaying(t0 + (3600 - 59) * 1000u);
  TEST_ASSERT_EQUAL(6, http->requests.size());
  TEST_ASSERT_EQUAL_STRING("POST", http->requests[4].method.c_str());
  TEST_ASSERT_EQUAL_STRING("GET", http->requests[5].method.c_str());
}

void test_rotated_refresh_saved_before_use() {
  SpotifyService svc(*http, *store);
  http->script = {ok("token_rotated.json"), ok("track_playing.json")};
  PollResult r = svc.pollNowPlaying(1000);

  TEST_ASSERT_TRUE(r.np.state == PlayState::Playing);
  TEST_ASSERT_EQUAL_STRING(ROTATED, store->data["sp_refresh"].c_str());
  TEST_ASSERT_EQUAL(1, store->ops.size());
  TEST_ASSERT_EQUAL_STRING("put", store->ops[0].kind.c_str());
  TEST_ASSERT_EQUAL_STRING("sp_refresh", store->ops[0].key.c_str());
  TEST_ASSERT_EQUAL(2, http->requests.size());
  TEST_ASSERT_TRUE(http->requests[0].seq < store->ops[0].seq);
  TEST_ASSERT_TRUE(store->ops[0].seq < http->requests[1].seq);
  TEST_ASSERT_EQUAL_STRING(ACCESS, http->requests[1].bearerOrForm.c_str());

  // The next refresh presents the rotated token.
  http->script = {status(401), ok("token_ok.json"), ok("track_playing.json")};
  svc.pollNowPlaying(2000);
  TEST_ASSERT_EQUAL(5, http->requests.size());
  TEST_ASSERT_EQUAL_STRING(
      "grant_type=refresh_token&refresh_token=FAKE_ROTATED_REFRESH_TOKEN_NOT_REAL&client_id=C",
      http->requests[3].bearerOrForm.c_str());
}

void test_rotation_save_failure_drops_access() {
  SpotifyService svc(*http, *store);
  store->failPut = true;
  http->script = {ok("token_rotated.json")};
  PollResult r = svc.pollNowPlaying(1000);

  TEST_ASSERT_TRUE(r.networkError);
  TEST_ASSERT_TRUE(r.link == LinkStatus::Linked);
  TEST_ASSERT_EQUAL(1, http->requests.size());  // no GET
  TEST_ASSERT_EQUAL_STRING("R", store->data["sp_refresh"].c_str());

  // The unsaved access token was discarded: the next poll refreshes again with the old token.
  store->failPut = false;
  http->script = {ok("token_ok.json"), ok("track_playing.json")};
  r = svc.pollNowPlaying(2000);
  TEST_ASSERT_EQUAL(3, http->requests.size());
  TEST_ASSERT_EQUAL_STRING("POST", http->requests[1].method.c_str());
  TEST_ASSERT_EQUAL_STRING(REFRESH_FORM, http->requests[1].bearerOrForm.c_str());
  TEST_ASSERT_TRUE(r.np.state == PlayState::Playing);
  TEST_ASSERT_FALSE(r.networkError);
}

void test_401_refreshes_once_and_retries() {
  SpotifyService svc(*http, *store);
  http->script = {ok("token_ok.json"), ok("track_playing.json")};
  svc.pollNowPlaying(1000);
  TEST_ASSERT_EQUAL(2, http->requests.size());

  http->script = {status(401), ok("token_ok.json"), ok("track_playing.json")};
  PollResult r = svc.pollNowPlaying(2000);
  TEST_ASSERT_EQUAL(5, http->requests.size());
  TEST_ASSERT_EQUAL_STRING("GET", http->requests[2].method.c_str());
  TEST_ASSERT_EQUAL_STRING("POST", http->requests[3].method.c_str());
  TEST_ASSERT_EQUAL_STRING("GET", http->requests[4].method.c_str());
  TEST_ASSERT_TRUE(r.np.state == PlayState::Playing);
  TEST_ASSERT_FALSE(r.networkError);

  // A second 401 after the refresh gives up for this poll: no third request to the token endpoint.
  http->script = {status(401), ok("token_ok.json"), status(401), ok("token_ok.json")};
  r = svc.pollNowPlaying(3000);
  TEST_ASSERT_EQUAL(8, http->requests.size());
  TEST_ASSERT_EQUAL_STRING("GET", http->requests[7].method.c_str());
  TEST_ASSERT_TRUE(r.networkError);
  TEST_ASSERT_TRUE(r.link == LinkStatus::Linked);
}

void test_invalid_grant_needs_relink_and_stops() {
  SpotifyService svc(*http, *store);
  http->script = {{400, fixture("token_invalid_grant.json"), 0}};
  PollResult r = svc.pollNowPlaying(1000);

  TEST_ASSERT_TRUE(r.link == LinkStatus::NeedsRelink);
  TEST_ASSERT_TRUE(svc.status() == LinkStatus::NeedsRelink);
  TEST_ASSERT_EQUAL_STRING("relink", store->data["sp_state"].c_str());
  TEST_ASSERT_EQUAL(1, http->requests.size());

  r = svc.pollNowPlaying(2000);
  r = svc.pollRecentlyPlayed(3000);
  TEST_ASSERT_EQUAL(1, http->requests.size());
  TEST_ASSERT_TRUE(r.link == LinkStatus::NeedsRelink);
  TEST_ASSERT_FALSE(r.networkError);

  // Survives a reboot.
  SpotifyService rebooted(*http, *store);
  TEST_ASSERT_TRUE(rebooted.status() == LinkStatus::NeedsRelink);

  // link() clears it.
  svc.link("C", "R2");
  TEST_ASSERT_TRUE(svc.status() == LinkStatus::Linked);
  TEST_ASSERT_FALSE(store->has("sp_state"));
  TEST_ASSERT_EQUAL_STRING("R2", store->data["sp_refresh"].c_str());
}

void test_429_reports_retry_after() {
  SpotifyService svc(*http, *store);
  http->script = {ok("token_ok.json"), {429, "", 17}};
  PollResult r = svc.pollNowPlaying(1000);

  TEST_ASSERT_TRUE(r.rateLimited);
  TEST_ASSERT_EQUAL_UINT32(17, r.retryAfterS);
  TEST_ASSERT_FALSE(r.networkError);
  TEST_ASSERT_TRUE(r.link == LinkStatus::Linked);
}

void test_429_reads_quota_reason() {
  SpotifyService svc(*http, *store);
  http->script = {ok("token_ok.json"),
                  {429, R"({"error":{"status":429,"message":"Too many requests","reason":"QUOTA_EXCEEDED"}})", 17867}};
  PollResult r = svc.pollNowPlaying(1000);
  TEST_ASSERT_TRUE(r.rateLimited);
  TEST_ASSERT_TRUE(r.quotaExceeded);
  TEST_ASSERT_EQUAL_UINT32(17867, r.retryAfterS);

  http->script = {{429, R"({"error":{"status":429,"message":"API rate limit exceeded"}})", 5}};
  r = svc.pollRecentlyPlayed(2000);
  TEST_ASSERT_TRUE(r.rateLimited);
  TEST_ASSERT_FALSE(r.quotaExceeded);
  TEST_ASSERT_EQUAL_UINT32(5, r.retryAfterS);
}

void test_counts_web_api_requests_only() {
  SpotifyService svc(*http, *store);
  TEST_ASSERT_EQUAL_UINT32(0, svc.apiRequests());
  http->script = {ok("token_ok.json"), ok("track_playing.json")};
  svc.pollNowPlaying(1000);
  TEST_ASSERT_EQUAL_UINT32(1, svc.apiRequests());  // the token refresh is not a Web API request
  http->script = {status(401), ok("token_ok.json"), ok("track_playing.json")};
  svc.pollNowPlaying(2000);
  TEST_ASSERT_EQUAL_UINT32(3, svc.apiRequests());  // the refused request and its retry both count
  http->script = {{0, "", 0}};
  svc.pollRecentlyPlayed(3000);
  TEST_ASSERT_EQUAL_UINT32(4, svc.apiRequests());  // sent, even though no answer came back
}

void test_unlink_clears_store() {
  SpotifyService svc(*http, *store);
  http->script = {ok("token_ok.json"), ok("track_playing.json")};
  svc.pollNowPlaying(1000);
  TEST_ASSERT_EQUAL(2, http->requests.size());

  svc.unlink();
  TEST_ASSERT_TRUE(svc.status() == LinkStatus::NotLinked);
  TEST_ASSERT_FALSE(store->has("sp_refresh"));
  TEST_ASSERT_FALSE(store->has("sp_client"));
  PollResult r = svc.pollNowPlaying(2000);
  TEST_ASSERT_EQUAL(2, http->requests.size());
  TEST_ASSERT_TRUE(r.link == LinkStatus::NotLinked);
  TEST_ASSERT_FALSE(r.networkError);

  // The old access token went with it: relinking starts with a refresh.
  svc.link("C", "R");
  http->script = {ok("token_ok.json"), ok("track_playing.json")};
  svc.pollNowPlaying(3000);
  TEST_ASSERT_EQUAL(4, http->requests.size());
  TEST_ASSERT_EQUAL_STRING("POST", http->requests[2].method.c_str());
}

void test_link_save_failure_is_not_linked() {
  SpotifyService svc(*http, *store);
  TEST_ASSERT_TRUE(svc.status() == LinkStatus::Linked);

  store->failPut = true;
  TEST_ASSERT_FALSE(svc.link("C2", "R2"));
  TEST_ASSERT_TRUE(svc.status() == LinkStatus::NotLinked);
  // No half-written pair (and not the old one either) is left to come back after a reboot.
  TEST_ASSERT_FALSE(store->has("sp_client"));
  TEST_ASSERT_FALSE(store->has("sp_refresh"));
  SpotifyService rebooted(*http, *store);
  TEST_ASSERT_TRUE(rebooted.status() == LinkStatus::NotLinked);
  // And it makes no HTTP calls.
  PollResult r = svc.pollNowPlaying(1000);
  TEST_ASSERT_EQUAL(0, http->requests.size());
  TEST_ASSERT_TRUE(r.link == LinkStatus::NotLinked);

  store->failPut = false;
  TEST_ASSERT_TRUE(svc.link("C2", "R2"));
  TEST_ASSERT_TRUE(svc.status() == LinkStatus::Linked);
  TEST_ASSERT_EQUAL_STRING("R2", store->data["sp_refresh"].c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_first_poll_refreshes_then_gets);
  RUN_TEST(test_rotated_refresh_saved_before_use);
  RUN_TEST(test_rotation_save_failure_drops_access);
  RUN_TEST(test_401_refreshes_once_and_retries);
  RUN_TEST(test_invalid_grant_needs_relink_and_stops);
  RUN_TEST(test_429_reports_retry_after);
  RUN_TEST(test_429_reads_quota_reason);
  RUN_TEST(test_counts_web_api_requests_only);
  RUN_TEST(test_unlink_clears_store);
  RUN_TEST(test_link_save_failure_is_not_linked);
  return UNITY_END();
}
