#include <unity.h>
#include <stdio.h>
#include <string>
#include "core/spotify_parse.h"

void setUp() {}
void tearDown() {}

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

void test_track_playing_picks_64() {
  NowPlaying np = parseCurrentlyPlaying(200, fixture("track_playing.json"));
  TEST_ASSERT_TRUE(np.state == PlayState::Playing);
  TEST_ASSERT_TRUE(np.hasCover);
  TEST_ASSERT_EQUAL_STRING("5Idv7CsthuLu48CSGnB63M", np.coverId.c_str());
  TEST_ASSERT_EQUAL_STRING("dream garden", np.title.c_str());
  TEST_ASSERT_EQUAL_STRING("https://i.scdn.co/image/ab67616d00004851b15d144dd6aca3c917d7adfb", np.imageUrl.c_str());
  TEST_ASSERT_EQUAL_UINT16(64, np.imageWidth);
}

void test_paused_track() {
  NowPlaying np = parseCurrentlyPlaying(200, fixture("track_paused.json"));
  TEST_ASSERT_TRUE(np.state == PlayState::Paused);
  TEST_ASSERT_TRUE(np.hasCover);
  TEST_ASSERT_EQUAL_STRING("5Idv7CsthuLu48CSGnB63M", np.coverId.c_str());
}

void test_episode_uses_show() {
  NowPlaying np = parseCurrentlyPlaying(200, fixture("episode.json"));
  TEST_ASSERT_TRUE(np.state == PlayState::Playing);
  TEST_ASSERT_TRUE(np.hasCover);
  TEST_ASSERT_EQUAL_STRING("4yFakeShowId00000000a", np.coverId.c_str());
  TEST_ASSERT_EQUAL_STRING("The Test Show", np.title.c_str());
  TEST_ASSERT_EQUAL_STRING("https://i.scdn.co/image/show64", np.imageUrl.c_str());
  TEST_ASSERT_EQUAL_UINT16(64, np.imageWidth);
}

void test_episode_falls_back_to_episode_images() {
  NowPlaying np = parseCurrentlyPlaying(200, fixture("episode_show_no_images.json"));
  TEST_ASSERT_TRUE(np.hasCover);
  TEST_ASSERT_EQUAL_STRING("4yFakeShowId00000000a", np.coverId.c_str());
  TEST_ASSERT_EQUAL_STRING("https://i.scdn.co/image/episode300", np.imageUrl.c_str());
  TEST_ASSERT_EQUAL_UINT16(300, np.imageWidth);
}

void test_204_is_nothing() {
  NowPlaying np = parseCurrentlyPlaying(204, "");
  TEST_ASSERT_TRUE(np.state == PlayState::Nothing);
  TEST_ASSERT_FALSE(np.hasCover);
}

void test_ad_keeps_cover() {
  NowPlaying np = parseCurrentlyPlaying(200, fixture("ad.json"));
  TEST_ASSERT_TRUE(np.state == PlayState::Playing);
  TEST_ASSERT_FALSE(np.hasCover);
}

void test_local_file_no_image() {
  NowPlaying np = parseCurrentlyPlaying(200, fixture("local_file.json"));
  TEST_ASSERT_TRUE(np.state == PlayState::Playing);
  TEST_ASSERT_FALSE(np.hasCover);
}

void test_falls_back_to_smallest() {
  NowPlaying np = parseCurrentlyPlaying(200, fixture("no_64_image.json"));
  TEST_ASSERT_TRUE(np.hasCover);
  TEST_ASSERT_EQUAL_UINT16(300, np.imageWidth);
  TEST_ASSERT_EQUAL_STRING("https://i.scdn.co/image/ab67616d00001e02b15d144dd6aca3c917d7adfb", np.imageUrl.c_str());
}

void test_garbage_body_is_nothing() {
  NowPlaying np = parseCurrentlyPlaying(200, "{oops");
  TEST_ASSERT_TRUE(np.state == PlayState::Nothing);
  TEST_ASSERT_FALSE(np.hasCover);
}

void test_non_200_is_nothing() {
  NowPlaying np = parseCurrentlyPlaying(429, fixture("track_playing.json"));
  TEST_ASSERT_TRUE(np.state == PlayState::Nothing);
  TEST_ASSERT_FALSE(np.hasCover);
}

void test_recently_played() {
  NowPlaying np = parseRecentlyPlayed(fixture("recently_played.json"));
  TEST_ASSERT_TRUE(np.state == PlayState::Paused);
  TEST_ASSERT_TRUE(np.hasCover);
  TEST_ASSERT_EQUAL_STRING("4I6gtyhBZ5V8VRv4GJ2vOw", np.coverId.c_str());
  TEST_ASSERT_EQUAL_STRING("We Dream", np.title.c_str());
  TEST_ASSERT_EQUAL_UINT16(64, np.imageWidth);
}

void test_recently_played_empty_or_garbage() {
  TEST_ASSERT_FALSE(parseRecentlyPlayed("{\"items\":[]}").hasCover);
  TEST_ASSERT_FALSE(parseRecentlyPlayed("nope").hasCover);
}

void test_token_ok_and_rotation() {
  TokenResult ok = parseTokenResponse(200, fixture("token_ok.json"));
  TEST_ASSERT_EQUAL(TokenResult::Ok, ok.kind);
  TEST_ASSERT_EQUAL_STRING("FAKE_ACCESS_TOKEN_NOT_REAL", ok.accessToken.c_str());
  TEST_ASSERT_EQUAL_UINT32(3600, ok.expiresInS);
  TEST_ASSERT_TRUE(ok.newRefreshToken.empty());

  TokenResult rot = parseTokenResponse(200, fixture("token_rotated.json"));
  TEST_ASSERT_EQUAL(TokenResult::Ok, rot.kind);
  TEST_ASSERT_EQUAL_STRING("FAKE_ROTATED_REFRESH_TOKEN_NOT_REAL", rot.newRefreshToken.c_str());
}

void test_token_expires_defaults() {
  TokenResult r = parseTokenResponse(200, "{\"access_token\":\"x\"}");
  TEST_ASSERT_EQUAL(TokenResult::Ok, r.kind);
  TEST_ASSERT_EQUAL_UINT32(3600, r.expiresInS);
}

void test_token_invalid_grant() {
  TokenResult r = parseTokenResponse(400, fixture("token_invalid_grant.json"));
  TEST_ASSERT_EQUAL(TokenResult::InvalidGrant, r.kind);
}

void test_token_other_failures_are_retry() {
  TEST_ASSERT_EQUAL(TokenResult::Retry, parseTokenResponse(503, "").kind);
  TEST_ASSERT_EQUAL(TokenResult::Retry, parseTokenResponse(0, "").kind);
  TEST_ASSERT_EQUAL(TokenResult::Retry, parseTokenResponse(400, "{\"error\":\"invalid_client\"}").kind);
  TEST_ASSERT_EQUAL(TokenResult::Retry, parseTokenResponse(401, fixture("token_invalid_grant.json")).kind);
  TEST_ASSERT_EQUAL(TokenResult::Retry, parseTokenResponse(200, "garbage").kind);
  TEST_ASSERT_EQUAL(TokenResult::Retry, parseTokenResponse(200, "{\"token_type\":\"Bearer\"}").kind);
}

void test_currently_playing_time() {
  const char* body =
      "{\"timestamp\":1796264799595,\"is_playing\":true,\"item\":{\"type\":\"track\",\"album\":{\"id\":\"a\","
      "\"name\":\"A\",\"images\":[{\"url\":\"u\",\"width\":64}]}}}";
  NowPlaying np = parseCurrentlyPlaying(200, body);
  TEST_ASSERT_TRUE(np.hasCover);
  TEST_ASSERT_EQUAL_INT64(1796264799595LL, np.spotifyAtMs);
  TEST_ASSERT_EQUAL_INT64(0, parseCurrentlyPlaying(200, fixture("track_playing.json")).spotifyAtMs);
}

void test_recently_played_time() {
  TEST_ASSERT_EQUAL_INT64(1796264799595LL, parseRecentlyPlayed(fixture("recently_played.json")).spotifyAtMs);
}

void test_song_position_and_length() {
  NowPlaying np = parseCurrentlyPlaying(200, fixture("track_playing.json"));
  TEST_ASSERT_EQUAL_STRING("08FjONQVdAlGYOPKGWCzGs", np.itemId.c_str());
  TEST_ASSERT_EQUAL_INT64(62268, np.progressMs);
  TEST_ASSERT_EQUAL_INT64(118938, np.durationMs);
  NowPlaying ep = parseCurrentlyPlaying(200, fixture("episode.json"));
  TEST_ASSERT_EQUAL_STRING("3ZfakeEpisodeId0000000", ep.itemId.c_str());
  TEST_ASSERT_EQUAL_INT64(5000, ep.progressMs);
  TEST_ASSERT_EQUAL_INT64(1800000, ep.durationMs);
}

void test_song_position_unknown() {
  NowPlaying ad = parseCurrentlyPlaying(200, fixture("ad.json"));  // item null: no id, no length
  TEST_ASSERT_TRUE(ad.itemId.empty());
  TEST_ASSERT_EQUAL_INT64(1200, ad.progressMs);
  TEST_ASSERT_EQUAL_INT64(-1, ad.durationMs);
  NowPlaying none = parseCurrentlyPlaying(204, "");
  TEST_ASSERT_TRUE(none.itemId.empty());
  TEST_ASSERT_EQUAL_INT64(-1, none.progressMs);
  TEST_ASSERT_EQUAL_INT64(-1, none.durationMs);
  NowPlaying nul = parseCurrentlyPlaying(200, R"({"is_playing":true,"progress_ms":null,"item":{"type":"track","id":"x","duration_ms":null}})");
  TEST_ASSERT_EQUAL_STRING("x", nul.itemId.c_str());
  TEST_ASSERT_EQUAL_INT64(-1, nul.progressMs);
  TEST_ASSERT_EQUAL_INT64(-1, nul.durationMs);
}

void test_song_name_is_read() {
  TEST_ASSERT_EQUAL_STRING("dream garden", parseCurrentlyPlaying(200, fixture("track_playing.json")).song.c_str());
  TEST_ASSERT_EQUAL_STRING("Episode 42: Testing", parseCurrentlyPlaying(200, fixture("episode.json")).song.c_str());
  TEST_ASSERT_EQUAL_STRING("", parseCurrentlyPlaying(200, fixture("ad.json")).song.c_str());
  TEST_ASSERT_EQUAL_STRING("", parseCurrentlyPlaying(200, R"({"is_playing":true,"progress_ms":1})").song.c_str());
}

void test_error_reason() {
  TEST_ASSERT_EQUAL_STRING("QUOTA_EXCEEDED",
      parseErrorReason(R"({"error":{"status":429,"message":"Too many requests","reason":"QUOTA_EXCEEDED"}})").c_str());
  TEST_ASSERT_EQUAL_STRING("", parseErrorReason(R"({"error":{"status":429,"message":"API rate limit exceeded"}})").c_str());
  TEST_ASSERT_EQUAL_STRING("", parseErrorReason("").c_str());
  TEST_ASSERT_EQUAL_STRING("", parseErrorReason("Too Many Requests").c_str());
  TEST_ASSERT_EQUAL_STRING("", parseErrorReason(R"({"error":"rate"})").c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_track_playing_picks_64);
  RUN_TEST(test_paused_track);
  RUN_TEST(test_episode_uses_show);
  RUN_TEST(test_episode_falls_back_to_episode_images);
  RUN_TEST(test_204_is_nothing);
  RUN_TEST(test_ad_keeps_cover);
  RUN_TEST(test_local_file_no_image);
  RUN_TEST(test_falls_back_to_smallest);
  RUN_TEST(test_garbage_body_is_nothing);
  RUN_TEST(test_non_200_is_nothing);
  RUN_TEST(test_recently_played);
  RUN_TEST(test_recently_played_empty_or_garbage);
  RUN_TEST(test_token_ok_and_rotation);
  RUN_TEST(test_token_expires_defaults);
  RUN_TEST(test_song_name_is_read);
  RUN_TEST(test_token_invalid_grant);
  RUN_TEST(test_token_other_failures_are_retry);
  RUN_TEST(test_currently_playing_time);
  RUN_TEST(test_recently_played_time);
  RUN_TEST(test_song_position_and_length);
  RUN_TEST(test_song_position_unknown);
  RUN_TEST(test_error_reason);
  return UNITY_END();
}
