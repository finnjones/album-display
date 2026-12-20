#include <unity.h>

#include "core/display_policy.h"

void setUp() {}
void tearDown() {}

static PollResult ok(PlayState state, const char* coverId = "") {
  PollResult r;
  r.link = LinkStatus::Linked;
  r.np.state = state;
  if (*coverId) {
    r.np.hasCover = true;
    r.np.coverId = coverId;
    r.np.imageUrl = "https://i.scdn.co/image/x";
  }
  return r;
}

static PollResult networkError() {
  PollResult r;
  r.link = LinkStatus::Linked;
  r.networkError = true;
  return r;
}

static PollResult rateLimited() {
  PollResult r;
  r.link = LinkStatus::Linked;
  r.rateLimited = true;
  r.retryAfterS = 5;
  return r;
}

void test_poll_failed() {
  TEST_ASSERT_FALSE(pollFailed(ok(PlayState::Nothing)));
  TEST_ASSERT_TRUE(pollFailed(networkError()));
  TEST_ASSERT_TRUE(pollFailed(rateLimited()));
}

void test_recent_due_once_at_start_even_with_a_cover() {
  RecentPolicy p;
  TEST_ASSERT_TRUE(p.due());
  p.onRecent(ok(PlayState::Paused, "album1"));
  TEST_ASSERT_FALSE(p.due());
  // Currently-playing then says Nothing: the boot call already covered it, no second call.
  p.onNowPlaying(ok(PlayState::Nothing));
  TEST_ASSERT_FALSE(p.due());
}

void test_recent_boot_call_retried_after_failure() {
  RecentPolicy p;
  p.onRecent(networkError());
  TEST_ASSERT_TRUE(p.due());
  p.onRecent(rateLimited());
  TEST_ASSERT_TRUE(p.due());
  PollResult relink;
  relink.link = LinkStatus::NeedsRelink;
  p.onRecent(relink);
  TEST_ASSERT_TRUE(p.due());
  p.onRecent(ok(PlayState::Nothing));
  TEST_ASSERT_FALSE(p.due());
}

void test_recent_once_per_transition_into_nothing() {
  RecentPolicy p;
  p.onRecent(ok(PlayState::Paused, "a"));
  p.onNowPlaying(ok(PlayState::Playing, "a"));
  TEST_ASSERT_FALSE(p.due());
  p.onNowPlaying(ok(PlayState::Nothing));
  TEST_ASSERT_TRUE(p.due());
  p.onRecent(ok(PlayState::Paused, "a"));
  TEST_ASSERT_FALSE(p.due());
  // Still Nothing: no more calls.
  p.onNowPlaying(ok(PlayState::Nothing));
  p.onNowPlaying(ok(PlayState::Nothing));
  TEST_ASSERT_FALSE(p.due());
  // Paused counts as something; the next Nothing is a new transition.
  p.onNowPlaying(ok(PlayState::Paused, "b"));
  TEST_ASSERT_FALSE(p.due());
  p.onNowPlaying(ok(PlayState::Nothing));
  TEST_ASSERT_TRUE(p.due());
}

void test_recent_not_triggered_by_failures() {
  RecentPolicy p;
  p.onRecent(ok(PlayState::Paused, "a"));
  p.onNowPlaying(ok(PlayState::Playing, "a"));
  p.onNowPlaying(networkError());
  TEST_ASSERT_FALSE(p.due());
  p.onNowPlaying(rateLimited());
  TEST_ASSERT_FALSE(p.due());
  // A failure in between does not hide a later real transition.
  p.onNowPlaying(ok(PlayState::Nothing));
  TEST_ASSERT_TRUE(p.due());
}

void test_recent_reset_makes_it_due_again() {
  RecentPolicy p;
  p.onRecent(ok(PlayState::Paused, "a"));
  p.onNowPlaying(ok(PlayState::Nothing));
  TEST_ASSERT_FALSE(p.due());
  p.reset();  // new link
  TEST_ASSERT_TRUE(p.due());
}

void test_should_fetch_cover() {
  NowPlaying np = ok(PlayState::Playing, "new").np;
  TEST_ASSERT_TRUE(shouldFetchCover(np, "", ""));
  TEST_ASSERT_TRUE(shouldFetchCover(np, "old", ""));
  TEST_ASSERT_FALSE(shouldFetchCover(np, "new", ""));
  // A cover that failed to decode is not fetched again...
  TEST_ASSERT_FALSE(shouldFetchCover(np, "old", "new"));
  // ...but other covers still are.
  TEST_ASSERT_TRUE(shouldFetchCover(np, "old", "other"));

  NowPlaying none = ok(PlayState::Playing).np;  // local file, ad: no image
  TEST_ASSERT_FALSE(shouldFetchCover(none, "old", ""));
  NowPlaying noUrl = np;
  noUrl.imageUrl.clear();
  TEST_ASSERT_FALSE(shouldFetchCover(noUrl, "old", ""));
  NowPlaying noId = np;
  noId.coverId.clear();
  TEST_ASSERT_FALSE(shouldFetchCover(noId, "", ""));
}

void test_panel_target() {
  // First setup: dim setup pattern even though power (clock not set) says off.
  PanelTarget t = panelTarget(true, false, false, 60);
  TEST_ASSERT_TRUE(t.content == PanelContent::Setup);
  TEST_ASSERT_EQUAL_UINT8(SETUP_BRIGHTNESS_PCT, t.brightnessPct);

  t = panelTarget(false, true, true, 60);
  TEST_ASSERT_TRUE(t.content == PanelContent::Cover);
  TEST_ASSERT_EQUAL_UINT8(60, t.brightnessPct);

  t = panelTarget(false, true, false, 60);
  TEST_ASSERT_TRUE(t.content == PanelContent::Placeholder);
  TEST_ASSERT_EQUAL_UINT8(60, t.brightnessPct);

  // Off: dark, the frame is kept so switching on needs no redraw.
  t = panelTarget(false, false, true, 60);
  TEST_ASSERT_TRUE(t.content == PanelContent::Cover);
  TEST_ASSERT_EQUAL_UINT8(0, t.brightnessPct);
  t = panelTarget(false, false, false, 100);
  TEST_ASSERT_EQUAL_UINT8(0, t.brightnessPct);
}

void test_setup_code_first_time() {
  SetupCodeInputs in;
  in.hotspotUp = true;
  in.savedWifi = false;
  TEST_ASSERT_TRUE(showSetupCode(in));  // whatever the clock and the schedule say
  in.clockSynced = true;
  TEST_ASSERT_TRUE(showSetupCode(in));
  in.savedWifi = true;  // the app has sent the Wi-Fi details
  TEST_ASSERT_FALSE(showSetupCode(in));
  in.savedWifi = false;
  in.hotspotUp = false;
  TEST_ASSERT_FALSE(showSetupCode(in));
}

void test_setup_code_when_the_saved_wifi_is_unreachable() {
  SetupCodeInputs in;
  in.hotspotUp = in.fallback = in.savedWifi = true;
  TEST_ASSERT_TRUE(showSetupCode(in));  // just switched on: the clock is not set, so the schedule cannot say
  in.savedWifi = false;                 // blank for a moment while the hotspot starts, or after a failed attempt
  TEST_ASSERT_TRUE(showSetupCode(in));
  in.clockSynced = true;
  TEST_ASSERT_FALSE(showSetupCode(in));  // off by the schedule or by hand: stay dark
  in.powerOn = true;
  TEST_ASSERT_TRUE(showSetupCode(in));
  in.online = true;  // back on the network: the cover, while the hotspot closes
  TEST_ASSERT_FALSE(showSetupCode(in));
}

void test_cover_retry_hold() {
  // No failure recorded: try.
  TEST_ASSERT_TRUE(coverRetryAllowed("", "abc", 0));
  TEST_ASSERT_TRUE(coverRetryAllowed("", "", 99999));
  // Same id inside the window: skip.
  TEST_ASSERT_FALSE(coverRetryAllowed("abc", "abc", 0));
  TEST_ASSERT_FALSE(coverRetryAllowed("abc", "abc", COVER_RETRY_MS - 1));
  // Same id once the window has passed: try.
  TEST_ASSERT_TRUE(coverRetryAllowed("abc", "abc", COVER_RETRY_MS));
  TEST_ASSERT_TRUE(coverRetryAllowed("abc", "abc", COVER_RETRY_MS + 1));
  // A different id is fetched at once.
  TEST_ASSERT_TRUE(coverRetryAllowed("abc", "xyz", 0));
}

void test_cover_retry_wrap_safe() {
  // The caller computes sinceFailureMs = now - failedAt in uint32 arithmetic; across the 49-day
  // wrap that still gives a small, correct number.
  const uint32_t failedAt = 0xFFFFFFF0u, now = 0x00000010u;  // 32 ms later
  TEST_ASSERT_EQUAL_UINT32(32, coverSinceMs(now, failedAt));
  TEST_ASSERT_FALSE(coverRetryAllowed("abc", "abc", coverSinceMs(now, failedAt)));
  TEST_ASSERT_TRUE(coverRetryAllowed("abc", "abc", coverSinceMs(failedAt + COVER_RETRY_MS, failedAt)));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_poll_failed);
  RUN_TEST(test_recent_due_once_at_start_even_with_a_cover);
  RUN_TEST(test_recent_boot_call_retried_after_failure);
  RUN_TEST(test_recent_once_per_transition_into_nothing);
  RUN_TEST(test_recent_not_triggered_by_failures);
  RUN_TEST(test_recent_reset_makes_it_due_again);
  RUN_TEST(test_should_fetch_cover);
  RUN_TEST(test_panel_target);
  RUN_TEST(test_setup_code_first_time);
  RUN_TEST(test_setup_code_when_the_saved_wifi_is_unreachable);
  RUN_TEST(test_cover_retry_hold);
  RUN_TEST(test_cover_retry_wrap_safe);
  return UNITY_END();
}
