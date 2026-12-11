#include <unity.h>

#include <stdlib.h>

#include "core/display_policy.h"
#include "core/setup_show.h"

using namespace setup_show;

void setUp() {}
void tearDown() {}

static void run(Show& s, uint32_t from, uint32_t to) {
  for (uint32_t t = from; t <= to; t += 33) s.advance(t);
}

// Drives a show through the happy path with the events arriving early, so every drawing state is visited.
// Calls visit(show, now) after every advance.
template <typename F>
static void walkHappyPath(Show& s, F visit) {
  s.credsReceived(0);
  bool joined = false, linked = false, offered = false;
  for (uint32_t t = 0; t <= 12000; t += 33) {
    if (!joined && t >= 500) { s.joinOk(); joined = true; }
    if (!linked && t >= 6000) { s.setLink(Link::Linked); linked = true; }
    if (!offered && t >= 9000) { s.offerCover(t); offered = true; }
    s.advance(t);
    visit(s, t);
  }
}

void test_idle_until_creds() {
  Show s;
  TEST_ASSERT_EQUAL(State::Idle, s.state());
  TEST_ASSERT_FALSE(s.drawing());
  TEST_ASSERT_FALSE(s.forcesOn());
  s.advance(10000);
  TEST_ASSERT_EQUAL(State::Idle, s.state());
}

void test_happy_path_with_real_timing() {
  Show s;
  s.credsReceived(1000);
  s.advance(1000);  TEST_ASSERT_EQUAL(State::Swirl, s.state());
  s.advance(2000);  s.joinOk();
  s.advance(2990);  TEST_ASSERT_EQUAL(State::Swirl, s.state());
  s.advance(3000);  TEST_ASSERT_EQUAL(State::Joining, s.state());
  s.advance(3990);  TEST_ASSERT_EQUAL(State::Joining, s.state());
  s.advance(4000);  TEST_ASSERT_EQUAL(State::Online, s.state());
  s.advance(5100);  TEST_ASSERT_EQUAL(State::Waiting, s.state());
  s.advance(28990); TEST_ASSERT_EQUAL(State::Waiting, s.state());
  s.setLink(Link::Linked);
  s.advance(29000); TEST_ASSERT_EQUAL(State::NeedleDrop, s.state()); TEST_ASSERT_TRUE(s.forcesOn());
  s.advance(30400); TEST_ASSERT_EQUAL(State::Playing, s.state());
  TEST_ASSERT_TRUE(s.offerCover(33000));
  s.advance(33000); TEST_ASSERT_EQUAL(State::Sleeve, s.state());
  s.advance(35290); TEST_ASSERT_EQUAL(State::Sleeve, s.state());
  s.advance(35300); TEST_ASSERT_EQUAL(State::Lit, s.state());
  TEST_ASSERT_FALSE(s.drawing());
  TEST_ASSERT_TRUE(s.forcesOn());
  s.advance(155290); TEST_ASSERT_EQUAL(State::Lit, s.state());
  s.advance(155300); TEST_ASSERT_EQUAL(State::Done, s.state());
  TEST_ASSERT_FALSE(s.forcesOn());
}

void test_done_is_final() {
  Show s;
  s.credsReceived(0);
  s.joinOk();
  s.setLink(Link::Linked);
  s.advance(0);
  run(s, 33, 4300);
  TEST_ASSERT_EQUAL(State::NeedleDrop, s.state());
  TEST_ASSERT_TRUE(s.offerCover(4300));
  run(s, 4300, 12000);
  s.advance(200000);
  TEST_ASSERT_EQUAL(State::Done, s.state());
  s.credsReceived(200000);
  s.advance(200000);
  TEST_ASSERT_EQUAL(State::Done, s.state());
  s.joinOk();
  s.setLink(Link::Linked);
  TEST_ASSERT_FALSE(s.offerCover(200000));
  s.advance(210000);
  TEST_ASSERT_EQUAL(State::Done, s.state());
  TEST_ASSERT_FALSE(s.drawing());
}

void test_slow_join_waits_in_joining() {
  Show s;
  s.credsReceived(0);
  run(s, 0, 4999);
  TEST_ASSERT_EQUAL(State::Joining, s.state());
  s.joinOk();
  s.advance(5000);
  TEST_ASSERT_EQUAL(State::Online, s.state());
  s.advance(5000 + 1099);
  TEST_ASSERT_EQUAL(State::Online, s.state());
  s.advance(5000 + 1100);
  TEST_ASSERT_EQUAL(State::Waiting, s.state());
}

void test_cover_offered_in_needle_drop_is_held() {
  Show s;
  s.credsReceived(0);
  s.joinOk();
  s.setLink(Link::Linked);
  s.advance(0);
  s.advance(2000);  // Joining
  s.advance(3000);  // Online
  s.advance(4100);  // Waiting
  s.advance(4100);
  TEST_ASSERT_EQUAL(State::NeedleDrop, s.state());  // link was already there; no wait
  TEST_ASSERT_TRUE(s.offerCover(4300));
  s.advance(5499);
  TEST_ASSERT_EQUAL(State::NeedleDrop, s.state());
  s.advance(5500);
  TEST_ASSERT_EQUAL(State::Sleeve, s.state());
}

void test_offer_cover_refused_elsewhere() {
  Show s;
  TEST_ASSERT_FALSE(s.offerCover(0));
  s.credsReceived(0);
  s.advance(100);
  TEST_ASSERT_FALSE(s.offerCover(100));  // Swirl
  s.advance(100);
  TEST_ASSERT_EQUAL(State::Swirl, s.state());
}

void test_scene_swirl_ends() {
  Show s;
  s.credsReceived(1000);
  s.advance(1000);
  show_render::Scene a = s.scene(1000);
  TEST_ASSERT_EQUAL_UINT16(0, a.swirl);
  TEST_ASSERT_EQUAL_UINT8(0, a.arc);
  TEST_ASSERT_EQUAL_UINT8(255, a.fade);
  s.joinOk();
  s.advance(3000);
  TEST_ASSERT_EQUAL(State::Joining, s.state());
  TEST_ASSERT_EQUAL_UINT16(256, s.scene(3000).swirl);
}

void test_scene_arc_in_swirl_and_joining() {
  Show s;
  s.credsReceived(0);
  s.advance(900);
  TEST_ASSERT_EQUAL_UINT8(0, s.scene(900).arc);
  s.advance(1400);  // u = 1400: smooth(0.5) = 0.5
  TEST_ASSERT_INT_WITHIN(1, 127, s.scene(1400).arc);
  TEST_ASSERT_EQUAL_UINT16((uint16_t)(1400ULL * 54238 / 1000), s.scene(1400).arcHead);
  s.advance(2500);  // Joining, u = 2500: arc full
  TEST_ASSERT_EQUAL(State::Joining, s.state());
  TEST_ASSERT_EQUAL_UINT8(255, s.scene(2500).arc);
  TEST_ASSERT_EQUAL_UINT16((uint16_t)(2500ULL * 54238 / 1000), s.scene(2500).arcHead);
}

void test_scene_online_and_needle_values() {
  Show s;
  s.credsReceived(0);
  s.joinOk();
  s.setLink(Link::Linked);
  s.advance(0);
  s.advance(2000);
  s.advance(3000);
  TEST_ASSERT_EQUAL(State::Online, s.state());
  show_render::Scene o = s.scene(3550);
  TEST_ASSERT_INT_WITHIN(1, 127, o.ring);
  TEST_ASSERT_INT_WITHIN(1, 99, o.pulse);
  TEST_ASSERT_INT_WITHIN(1, 97, o.pulseR4);
  TEST_ASSERT_EQUAL_UINT8(0, o.arc);
  TEST_ASSERT_EQUAL_UINT16(256, o.swirl);
  s.advance(4100);  // Waiting
  s.advance(4100);  // NeedleDrop starts at 4100
  TEST_ASSERT_EQUAL(State::NeedleDrop, s.state());
  TEST_ASSERT_INT_WITHIN(1, 127, s.scene(4100 + 350).arm);
  show_render::Scene n = s.scene(4100 + 850);
  TEST_ASSERT_INT_WITHIN(1, 127, n.flash);
  TEST_ASSERT_INT_WITHIN(1, 175, n.tap);
  TEST_ASSERT_EQUAL_UINT8(26, n.tapR4);
  TEST_ASSERT_EQUAL_UINT8(0, s.scene(4100 + 1300).flash);
  TEST_ASSERT_EQUAL_UINT8(0, s.scene(4100 + 500).flash);
  TEST_ASSERT_EQUAL_UINT8(255, s.scene(4100 + 700).arm);
}

void test_scene_sleeve_values() {
  Show s;
  s.credsReceived(0);
  s.joinOk();
  s.setLink(Link::Linked);
  s.advance(0);
  s.advance(2000);
  s.advance(3000);
  s.advance(4100);
  s.advance(4100);
  s.advance(5500);  // Playing
  s.offerCover(5500);
  s.advance(5500);
  TEST_ASSERT_EQUAL(State::Sleeve, s.state());
  TEST_ASSERT_EQUAL_UINT8(0, s.scene(5500).sleeve);
  TEST_ASSERT_EQUAL_UINT8(255, s.scene(5500).arm);
  uint8_t mid = s.scene(5500 + 1150).sleeve;
  TEST_ASSERT_TRUE(mid == 32 || mid == 33);
  uint8_t end = s.scene(5500 + 2299).sleeve;
  TEST_ASSERT_TRUE(end == 64 || end == 65);
}

void test_angle_ramp_and_speed() {
  Show s;
  s.credsReceived(0);
  s.advance(0);
  TEST_ASSERT_INT_WITHIN(2, 13653, s.scene(1500).angle);
  TEST_ASSERT_INT_WITHIN(2, 54613, s.scene(3000).angle);
  TEST_ASSERT_INT_WITHIN(2, 54613, s.scene(4800).angle);
}

void test_angle_has_no_jump_over_ten_minutes() {
  Show s;
  s.credsReceived(0);
  s.joinOk();
  uint16_t prev = 0;
  bool first = true;
  const uint32_t end = 4100 + 599000;
  for (uint32_t t = 0; t <= end; t += 33) {
    s.advance(t);
    uint16_t a = s.scene(t).angle;
    if (!first) {
      uint16_t d = (uint16_t)(a - prev);
      TEST_ASSERT_TRUE_MESSAGE(d <= 1300, "angle jumped");
    }
    first = false;
    prev = a;
  }
  TEST_ASSERT_EQUAL(State::Waiting, s.state());
}

void test_angle_survives_millis_wrap() {
  Show s;
  const uint32_t start = 0xFFFFFFFFu - 5000;  // millis() wraps during the show
  s.credsReceived(start);
  s.joinOk();
  uint16_t prev = 0;
  bool first = true;
  for (uint32_t i = 0; i <= 600000; i += 33) {
    uint32_t t = start + i;  // wraps
    s.advance(t);
    uint16_t a = s.scene(t).angle;
    if (!first) TEST_ASSERT_TRUE_MESSAGE((uint16_t)(a - prev) <= 1300, "angle jumped at wrap");
    first = false;
    prev = a;
  }
  TEST_ASSERT_EQUAL(State::Waiting, s.state());
}

void test_angle_has_no_jump_over_weeks() {
  Show s;
  s.credsReceived(0);
  s.joinOk();
  uint32_t t = 0;
  s.advance(0);
  uint16_t prev = s.scene(0).angle;
  // 60 days at one frame per 33 ms is too many; step by 33 ms but skip ahead in big strides of whole
  // frames only where the angle is unaffected: use 1 s steps (angle moves < one turn per step).
  for (uint64_t ms = 0; ms < 60ULL * 24 * 3600 * 1000; ms += 1000) {
    t = (uint32_t)ms;
    s.advance(t);
    uint16_t a = s.scene(t).angle;
    // 1000 ms at 65536/1800 per ms is 36408 (about 0.56 turn): the step must equal the expected one.
    uint16_t expect = (uint16_t)(36408);
    uint16_t d = (uint16_t)(a - prev);
    if (ms >= 5000) TEST_ASSERT_UINT16_WITHIN(3, expect, d);
    prev = a;
  }
}

void test_brightness_ramp() {
  Show s;
  s.credsReceived(0);
  s.advance(0);
  TEST_ASSERT_EQUAL_UINT8(10, s.brightnessPct(0, 60));
  uint8_t prev = 10;
  for (uint32_t t = 0; t < 2000; t += 33) {
    s.advance(t);
    uint8_t b = s.brightnessPct(t, 60);
    TEST_ASSERT_TRUE(b >= prev);
    prev = b;
  }
  s.joinOk();
  s.advance(2000);
  TEST_ASSERT_EQUAL(State::Joining, s.state());
  TEST_ASSERT_EQUAL_UINT8(60, s.brightnessPct(2000, 60));
  s.advance(3000);
  TEST_ASSERT_EQUAL_UINT8(60, s.brightnessPct(3000, 60));
}

void test_brightness_floor_and_follow() {
  uint32_t seen = 0;
  Show s;
  walkHappyPath(s, [&](Show& sh, uint32_t t) {
    if (!sh.drawing()) return;
    seen |= 1u << (uint8_t)sh.state();
    TEST_ASSERT_EQUAL_UINT8(SETUP_BRIGHTNESS_PCT, sh.brightnessPct(t, 0));
    TEST_ASSERT_EQUAL_UINT8(SETUP_BRIGHTNESS_PCT, sh.brightnessPct(t, 4));
  });
  const State drawingStates[] = {State::Swirl, State::Joining, State::Online, State::Waiting,
                                 State::NeedleDrop, State::Playing, State::Sleeve};
  for (State st : drawingStates) TEST_ASSERT_TRUE((seen >> (uint8_t)st) & 1u);

  Show w;
  w.credsReceived(0);
  w.joinOk();
  run(w, 0, 5000);
  TEST_ASSERT_EQUAL(State::Waiting, w.state());
  TEST_ASSERT_EQUAL_UINT8(60, w.brightnessPct(5000, 60));
  TEST_ASSERT_EQUAL_UINT8(30, w.brightnessPct(5000, 30));
}

void test_names_and_size() {
  TEST_ASSERT_EQUAL_STRING("idle", name(State::Idle));
  TEST_ASSERT_EQUAL_STRING("swirl", name(State::Swirl));
  TEST_ASSERT_EQUAL_STRING("joining", name(State::Joining));
  TEST_ASSERT_EQUAL_STRING("online", name(State::Online));
  TEST_ASSERT_EQUAL_STRING("waiting", name(State::Waiting));
  TEST_ASSERT_EQUAL_STRING("needle_drop", name(State::NeedleDrop));
  TEST_ASSERT_EQUAL_STRING("playing", name(State::Playing));
  TEST_ASSERT_EQUAL_STRING("sleeve", name(State::Sleeve));
  TEST_ASSERT_EQUAL_STRING("lit", name(State::Lit));
  TEST_ASSERT_EQUAL_STRING("wind_down", name(State::WindDown));
  TEST_ASSERT_EQUAL_STRING("fade_out", name(State::FadeOut));
  TEST_ASSERT_EQUAL_STRING("done", name(State::Done));
  TEST_ASSERT_TRUE(sizeof(Show) <= 64);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_idle_until_creds);
  RUN_TEST(test_happy_path_with_real_timing);
  RUN_TEST(test_done_is_final);
  RUN_TEST(test_slow_join_waits_in_joining);
  RUN_TEST(test_cover_offered_in_needle_drop_is_held);
  RUN_TEST(test_offer_cover_refused_elsewhere);
  RUN_TEST(test_scene_swirl_ends);
  RUN_TEST(test_scene_arc_in_swirl_and_joining);
  RUN_TEST(test_scene_online_and_needle_values);
  RUN_TEST(test_scene_sleeve_values);
  RUN_TEST(test_angle_ramp_and_speed);
  RUN_TEST(test_angle_has_no_jump_over_ten_minutes);
  RUN_TEST(test_angle_survives_millis_wrap);
  RUN_TEST(test_angle_has_no_jump_over_weeks);
  RUN_TEST(test_brightness_ramp);
  RUN_TEST(test_brightness_floor_and_follow);
  RUN_TEST(test_names_and_size);
  return UNITY_END();
}
