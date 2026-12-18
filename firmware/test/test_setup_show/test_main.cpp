#include <unity.h>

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
  TEST_ASSERT_FALSE(s.offerCover(100));  // Swirl: refused, and the show ends (Task 4 rule)
  s.advance(100);
  TEST_ASSERT_EQUAL(State::Done, s.state());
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
  // Task 4: Waiting now times out after 10 minutes (then Fade out, then Done), so the show can no longer
  // run for weeks; the steps are checked for as long as the show draws, which is a little over 10 minutes.
  for (uint64_t ms = 0; ms < 60ULL * 24 * 3600 * 1000; ms += 1000) {
    t = (uint32_t)ms;
    s.advance(t);
    if (!s.drawing()) break;
    uint16_t a = s.scene(t).angle;
    // 1000 ms at 65536/1800 per ms is 36408 (about 0.56 turn): the step must equal the expected one.
    uint16_t expect = (uint16_t)(36408);
    uint16_t d = (uint16_t)(a - prev);
    if (ms >= 5000) TEST_ASSERT_UINT16_WITHIN(3, expect, d);
    prev = a;
  }
  TEST_ASSERT_EQUAL(State::Done, s.state());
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

// Builds a show that has just reached `target`, with events arriving early; returns a time inside it
// (never earlier than it began). Used by the interruption tests.
static uint32_t buildTo(Show& s, State target) {
  s.credsReceived(0);
  switch (target) {
    case State::Swirl: s.advance(100); return 100;
    case State::Joining: s.advance(2500); return 2500;
    case State::Online: s.joinOk(); s.advance(0); s.advance(3500); return 3500;
    case State::Waiting: s.joinOk(); s.advance(0); s.advance(5000); return 5000;
    case State::NeedleDrop: s.joinOk(); s.setLink(Link::Linked); s.advance(0); s.advance(4500); return 4500;
    case State::Playing: s.joinOk(); s.setLink(Link::Linked); s.advance(0); s.advance(6000); return 6000;
    case State::Sleeve:
      s.joinOk(); s.setLink(Link::Linked); s.advance(0); s.advance(5500);
      s.offerCover(5500); s.advance(6000); return 6000;
    case State::Lit:
      s.joinOk(); s.setLink(Link::Linked); s.advance(0); s.advance(5500);
      s.offerCover(5500); s.advance(8000); return 8000;
    case State::WindDown: s.advance(2500); s.joinFailed(); s.advance(2600); return 2600;
    case State::FadeOut: s.joinOk(); s.advance(0); s.advance(5000); s.advance(4100 + 600000 + 100); return 4100 + 600000 + 100;
    default: return 0;
  }
}

static void failJoinAt2500(Show& s) {  // Joining since 2000; WindDown from 2500 (clock starts at 2500)
  s.credsReceived(0);
  run(s, 0, 2400);
  s.joinFailed();
  s.advance(2500);
}

void test_wrong_password_winds_down_to_idle() {
  Show s;
  failJoinAt2500(s);
  TEST_ASSERT_EQUAL(State::WindDown, s.state());
  TEST_ASSERT_TRUE(s.drawing());
  TEST_ASSERT_FALSE(s.forcesOn());
  s.advance(4990);
  TEST_ASSERT_EQUAL(State::WindDown, s.state());
  show_render::Scene a = s.scene(2500 + 1500);
  TEST_ASSERT_EQUAL_UINT16(256, a.swirl);
  TEST_ASSERT_EQUAL_UINT8(0, a.arc);
  TEST_ASSERT_EQUAL_UINT16(0, s.scene(2500 + 2500).swirl);
  TEST_ASSERT_INT_WITHIN(1, 128, s.scene(2500 + 2000).swirl);
  TEST_ASSERT_EQUAL_UINT8(0, s.scene(2500).arc);
  s.advance(5000);
  TEST_ASSERT_EQUAL(State::Idle, s.state());
  TEST_ASSERT_FALSE(s.drawing());
}

void test_wind_down_record_stops_smoothly() {
  Show s;
  failJoinAt2500(s);
  const int before = (int)(uint16_t)(s.scene(2500).angle - s.scene(2500 - 33).angle);  // last ramp step
  TEST_ASSERT_TRUE(before > 500);
  int prev = before;
  for (uint32_t k = 1; 2500 + k * 33 < 5000; k++) {
    const uint32_t t = 2500 + k * 33;
    const int d = (int)(uint16_t)(s.scene(t).angle - s.scene(t - 33).angle);
    TEST_ASSERT_TRUE_MESSAGE(d <= prev, "step grew");
    if (t - 2500 >= 1500 + 33) TEST_ASSERT_EQUAL_INT(0, d);
    prev = d;
  }
  TEST_ASSERT_EQUAL_UINT16(s.scene(2500 + 1500).angle, s.scene(2500 + 2499).angle);
  // Continuous at the start: one millisecond into WindDown moves no more than a millisecond of ramp.
  TEST_ASSERT_TRUE((uint16_t)(s.scene(2501).angle - s.scene(2500).angle) <= 40);
}

void test_join_failed_during_swirl_waits_for_swirl() {
  Show s;
  s.credsReceived(0);
  s.advance(0);
  s.advance(500);
  s.joinFailed();
  for (uint32_t t = 533; t < 2000; t += 33) {
    s.advance(t);
    TEST_ASSERT_EQUAL(State::Swirl, s.state());
  }
  s.advance(1990);
  TEST_ASSERT_EQUAL(State::Swirl, s.state());
  s.advance(2000);
  TEST_ASSERT_EQUAL(State::WindDown, s.state());
  for (uint32_t t = 2033; t < 4500; t += 33) {
    s.advance(t);
    TEST_ASSERT_EQUAL(State::WindDown, s.state());
  }
  s.advance(4500);
  TEST_ASSERT_EQUAL(State::Idle, s.state());
}

void test_joining_times_out_after_60s() {
  Show s;
  s.credsReceived(0);
  s.advance(2000);
  TEST_ASSERT_EQUAL(State::Joining, s.state());
  s.advance(2000 + 59990);
  TEST_ASSERT_EQUAL(State::Joining, s.state());
  s.advance(2000 + 60000);
  TEST_ASSERT_EQUAL(State::WindDown, s.state());
}

void test_second_attempt_runs_the_show_again() {
  Show s;
  failJoinAt2500(s);
  s.advance(5000);
  TEST_ASSERT_EQUAL(State::Idle, s.state());
  s.credsReceived(9000);
  s.advance(9000);
  TEST_ASSERT_EQUAL(State::Swirl, s.state());
  TEST_ASSERT_EQUAL_UINT16(0, s.scene(9000).swirl);
  TEST_ASSERT_EQUAL_UINT16(0, s.scene(9000).angle);
  TEST_ASSERT_EQUAL_UINT8(10, s.brightnessPct(9000, 60));
  s.joinOk();
  s.advance(11000);
  TEST_ASSERT_EQUAL(State::Joining, s.state());
  s.advance(12000);
  TEST_ASSERT_EQUAL(State::Online, s.state());
}

void test_creds_during_wind_down_restart_show() {
  Show s;
  failJoinAt2500(s);
  s.credsReceived(3000);
  s.advance(3000);
  TEST_ASSERT_EQUAL(State::WindDown, s.state());
  s.advance(4990);
  TEST_ASSERT_EQUAL(State::WindDown, s.state());
  s.advance(5000);
  TEST_ASSERT_EQUAL(State::Swirl, s.state());
  TEST_ASSERT_EQUAL_UINT16(0, s.scene(5000).swirl);
  TEST_ASSERT_EQUAL_UINT16(0, s.scene(5000).angle);
  TEST_ASSERT_EQUAL_UINT8(10, s.brightnessPct(5000, 60));
  s.advance(6990);
  TEST_ASSERT_EQUAL(State::Swirl, s.state());
  s.advance(7000);
  TEST_ASSERT_EQUAL(State::Joining, s.state());
}

void test_join_ok_during_wind_down_carries_into_restart() {
  Show s;
  failJoinAt2500(s);
  s.credsReceived(3000);
  s.advance(3000);
  s.joinOk();
  s.advance(3500);
  TEST_ASSERT_EQUAL(State::WindDown, s.state());
  s.advance(5000);
  TEST_ASSERT_EQUAL(State::Swirl, s.state());
  s.advance(6990);
  TEST_ASSERT_EQUAL(State::Swirl, s.state());
  s.advance(7000);
  TEST_ASSERT_EQUAL(State::Joining, s.state());
  s.advance(7990);
  TEST_ASSERT_EQUAL(State::Joining, s.state());
  s.advance(8000);
  TEST_ASSERT_EQUAL(State::Online, s.state());
}

void test_join_failed_during_wind_down_carries_into_restart() {
  Show s;
  failJoinAt2500(s);
  s.credsReceived(3000);
  s.advance(3000);
  s.joinFailed();
  s.advance(3500);
  s.advance(5000);
  TEST_ASSERT_EQUAL(State::Swirl, s.state());
  s.advance(6990);
  TEST_ASSERT_EQUAL(State::Swirl, s.state());
  s.advance(7000);
  TEST_ASSERT_EQUAL(State::WindDown, s.state());
}

void test_join_result_during_wind_down_without_creds_is_ignored() {
  Show s;
  failJoinAt2500(s);
  s.joinOk();
  s.advance(3500);
  s.advance(5000);
  TEST_ASSERT_EQUAL(State::Idle, s.state());
  s.credsReceived(6000);
  s.advance(6000);
  s.advance(8000);
  TEST_ASSERT_EQUAL(State::Joining, s.state());
  s.advance(20000);
  TEST_ASSERT_EQUAL(State::Joining, s.state());
}

void test_first_join_result_during_wind_down_wins() {
  Show s;
  failJoinAt2500(s);
  s.credsReceived(3000);
  s.advance(3000);
  s.joinOk();
  s.joinFailed();
  s.advance(5000);
  s.advance(7000);
  TEST_ASSERT_EQUAL(State::Joining, s.state());
  s.advance(8000);
  TEST_ASSERT_EQUAL(State::Online, s.state());

  Show t;
  failJoinAt2500(t);
  t.credsReceived(3000);
  t.advance(3000);
  t.joinFailed();
  t.joinOk();
  t.advance(5000);
  t.advance(7000);
  TEST_ASSERT_EQUAL(State::WindDown, t.state());
}

void test_brightness_returns_to_ten_in_wind_down() {
  Show s;
  failJoinAt2500(s);
  uint8_t prev = 60;
  for (uint32_t t = 2500; t <= 5000; t += 33) {
    const uint8_t b = s.brightnessPct(t, 60);
    if (t - 2500 <= 1500) TEST_ASSERT_EQUAL_UINT8(60, b);
    TEST_ASSERT_TRUE(b <= prev);
    prev = b;
  }
  TEST_ASSERT_EQUAL_UINT8(10, s.brightnessPct(5000, 60));
}

void test_brightness_floor_in_wind_down_and_fade_out() {
  Show w;
  failJoinAt2500(w);
  Show f;
  buildTo(f, State::FadeOut);
  for (uint32_t k = 0; k <= 2500; k += 50) {
    TEST_ASSERT_EQUAL_UINT8(10, w.brightnessPct(2500 + k, 0));
    TEST_ASSERT_EQUAL_UINT8(10, w.brightnessPct(2500 + k, 4));
  }
  for (uint32_t k = 0; k <= 1000; k += 50) {
    TEST_ASSERT_EQUAL_UINT8(10, f.brightnessPct(604100 + k, 0));
    TEST_ASSERT_EQUAL_UINT8(10, f.brightnessPct(604100 + k, 4));
    TEST_ASSERT_EQUAL_UINT8(60, f.brightnessPct(604100 + k, 60));  // the fade is the Scene's, not brightness
  }
}

void test_join_result_first_one_wins() {
  Show a;
  a.credsReceived(0);
  a.joinOk();
  a.joinFailed();
  a.advance(0);
  a.advance(3000);
  TEST_ASSERT_EQUAL(State::Online, a.state());
  Show b;
  b.credsReceived(0);
  b.joinFailed();
  b.joinOk();
  b.advance(0);
  b.advance(2000);
  TEST_ASSERT_EQUAL(State::WindDown, b.state());
}

void test_waiting_times_out_to_fade_then_done() {
  Show s;
  s.credsReceived(0);
  s.joinOk();
  s.advance(0);
  s.advance(4100);
  TEST_ASSERT_EQUAL(State::Waiting, s.state());
  TEST_ASSERT_FALSE(s.forcesOn());
  s.advance(4100 + 599990);
  TEST_ASSERT_EQUAL(State::Waiting, s.state());
  s.advance(4100 + 600000);
  TEST_ASSERT_EQUAL(State::FadeOut, s.state());
  TEST_ASSERT_TRUE(s.drawing());
  TEST_ASSERT_FALSE(s.forcesOn());
  TEST_ASSERT_EQUAL_UINT8(255, s.scene(4100 + 600000).fade);
  TEST_ASSERT_INT_WITHIN(2, 127, s.scene(4100 + 600500).fade);
  TEST_ASSERT_EQUAL_UINT8(0, s.scene(4100 + 600000).arm);
  TEST_ASSERT_EQUAL_UINT16(256, s.scene(4100 + 600500).swirl);
  s.advance(4100 + 600999);
  TEST_ASSERT_EQUAL(State::FadeOut, s.state());
  s.advance(4100 + 601000);
  TEST_ASSERT_EQUAL(State::Done, s.state());
  TEST_ASSERT_FALSE(s.drawing());
  TEST_ASSERT_FALSE(s.forcesOn());
}

void test_waiting_times_out_across_millis_wrap() {
  Show s;
  const uint32_t t0 = 0xFFFF0000u;
  s.credsReceived(t0);
  s.joinOk();
  s.advance(t0);
  s.advance(t0 + 4100);
  TEST_ASSERT_EQUAL(State::Waiting, s.state());
  s.advance(t0 + 4100 + 599990);
  TEST_ASSERT_EQUAL(State::Waiting, s.state());
  s.advance(t0 + 4100 + 600000);
  TEST_ASSERT_EQUAL(State::FadeOut, s.state());
  TEST_ASSERT_INT_WITHIN(2, 127, s.scene(t0 + 4100 + 600500).fade);
  s.advance(t0 + 4100 + 601000);
  TEST_ASSERT_EQUAL(State::Done, s.state());
}

void test_playing_times_out_after_30s() {
  Show s;
  buildTo(s, State::Playing);  // Playing since 5500
  TEST_ASSERT_TRUE(s.forcesOn());
  s.advance(5500 + 29990);
  TEST_ASSERT_EQUAL(State::Playing, s.state());
  TEST_ASSERT_TRUE(s.forcesOn());
  s.advance(5500 + 30000);
  TEST_ASSERT_EQUAL(State::FadeOut, s.state());
  TEST_ASSERT_FALSE(s.forcesOn());
  TEST_ASSERT_EQUAL_UINT8(255, s.scene(5500 + 30000).arm);  // arm stays where it was
  s.advance(5500 + 30999);
  TEST_ASSERT_EQUAL(State::FadeOut, s.state());
  s.advance(5500 + 31000);
  TEST_ASSERT_EQUAL(State::Done, s.state());
}

void test_rejected_link_in_playing_fades_at_once() {
  Show s;
  buildTo(s, State::Playing);
  s.setLink(Link::Rejected);
  s.advance(6033);
  TEST_ASSERT_EQUAL(State::FadeOut, s.state());
  TEST_ASSERT_EQUAL_UINT8(255, s.scene(6033).fade);
  TEST_ASSERT_EQUAL_UINT8(255, s.scene(6033).arm);
  s.advance(6033 + 1000);
  TEST_ASSERT_EQUAL(State::Done, s.state());
}

void test_rejected_link_in_needle_drop_waits() {
  Show s;
  s.credsReceived(0);
  s.joinOk();
  s.setLink(Link::Linked);
  s.advance(0);
  s.advance(4100);  // NeedleDrop since 4100
  TEST_ASSERT_EQUAL(State::NeedleDrop, s.state());
  s.advance(4400);
  s.setLink(Link::Rejected);
  s.advance(4433);
  TEST_ASSERT_EQUAL(State::NeedleDrop, s.state());
  s.advance(5499);
  TEST_ASSERT_EQUAL(State::NeedleDrop, s.state());
  s.advance(5500);
  TEST_ASSERT_EQUAL(State::FadeOut, s.state());
  s.advance(6499);
  TEST_ASSERT_EQUAL(State::FadeOut, s.state());
  s.advance(6500);
  TEST_ASSERT_EQUAL(State::Done, s.state());
}

void test_cover_before_link_ends_show() {
  Show s;
  buildTo(s, State::Waiting);
  TEST_ASSERT_FALSE(s.offerCover(5000));
  TEST_ASSERT_EQUAL(State::Done, s.state());
  TEST_ASSERT_FALSE(s.holdsCover());
  for (State st : {State::Swirl, State::Joining, State::Online}) {
    Show e;
    const uint32_t t = buildTo(e, st);
    TEST_ASSERT_FALSE(e.offerCover(t));
    TEST_ASSERT_EQUAL(State::Done, e.state());
  }
}

void test_cover_in_wind_down_or_fade_ends_show() {
  Show w;
  uint32_t t = buildTo(w, State::WindDown);
  TEST_ASSERT_FALSE(w.offerCover(t));
  TEST_ASSERT_EQUAL(State::Done, w.state());
  Show f;
  t = buildTo(f, State::FadeOut);
  TEST_ASSERT_FALSE(f.offerCover(t));
  TEST_ASSERT_EQUAL(State::Done, f.state());
}

void test_cover_in_idle_sleeve_lit_changes_nothing() {
  Show i;
  TEST_ASSERT_FALSE(i.offerCover(0));
  TEST_ASSERT_EQUAL(State::Idle, i.state());
  Show s;
  uint32_t t = buildTo(s, State::Sleeve);
  TEST_ASSERT_FALSE(s.offerCover(t));
  TEST_ASSERT_EQUAL(State::Sleeve, s.state());
  TEST_ASSERT_TRUE(s.holdsCover());
  Show l;
  t = buildTo(l, State::Lit);
  TEST_ASSERT_FALSE(l.offerCover(t));
  TEST_ASSERT_EQUAL(State::Lit, l.state());
}

void test_cover_offered_after_playing_timeout_is_not_swallowed() {
  Show s;
  buildTo(s, State::Playing);  // Playing since 5500; the frame loop has not yet run past 35500
  TEST_ASSERT_FALSE(s.offerCover(5500 + 30010));
  TEST_ASSERT_EQUAL(State::Done, s.state());
  TEST_ASSERT_FALSE(s.holdsCover());
}

void test_abandon_cover_in_sleeve_goes_lit() {
  Show s;
  buildTo(s, State::Sleeve);  // Sleeve since 5500
  TEST_ASSERT_TRUE(s.holdsCover());
  s.abandonCover(6500);
  TEST_ASSERT_EQUAL(State::Lit, s.state());
  TEST_ASSERT_FALSE(s.holdsCover());
  TEST_ASSERT_TRUE(s.forcesOn());
  s.advance(6500 + 119990);
  TEST_ASSERT_EQUAL(State::Lit, s.state());
  s.advance(6500 + 120000);
  TEST_ASSERT_EQUAL(State::Done, s.state());
}

void test_abandon_cover_in_playing_goes_lit() {
  Show s;  // cover held while Needle drop is still playing
  s.credsReceived(0);
  s.joinOk();
  s.setLink(Link::Linked);
  s.advance(0);
  s.advance(4300);
  TEST_ASSERT_EQUAL(State::NeedleDrop, s.state());
  TEST_ASSERT_TRUE(s.offerCover(4300));
  s.abandonCover(4500);
  TEST_ASSERT_EQUAL(State::Lit, s.state());
  TEST_ASSERT_FALSE(s.holdsCover());
  s.advance(4500 + 120000);
  TEST_ASSERT_EQUAL(State::Done, s.state());

  Show p;  // no cover held in Playing: nothing happens
  buildTo(p, State::Playing);
  p.abandonCover(6000);
  TEST_ASSERT_EQUAL(State::Playing, p.state());
  Show q;  // Playing, cover accepted at once: abandon before the Sleeve frame
  buildTo(q, State::Playing);
  TEST_ASSERT_TRUE(q.offerCover(6010));
  q.abandonCover(6010);
  TEST_ASSERT_EQUAL(State::Lit, q.state());
}

void test_abandon_cover_does_nothing_elsewhere() {
  for (State st : {State::Idle, State::Swirl, State::Waiting, State::Lit, State::WindDown, State::FadeOut}) {
    Show s;
    uint32_t t = 0;
    if (st != State::Idle) t = buildTo(s, st);
    s.abandonCover(t);
    TEST_ASSERT_EQUAL(st, s.state());
  }
}

void test_power_command_ends_lit_only() {
  Show w;
  uint32_t t = buildTo(w, State::Waiting);
  w.powerCommand(t);
  TEST_ASSERT_EQUAL(State::Waiting, w.state());
  Show l;
  t = buildTo(l, State::Lit);
  l.powerCommand(t);
  TEST_ASSERT_EQUAL(State::Done, l.state());
  TEST_ASSERT_FALSE(l.forcesOn());
  for (State st : {State::Idle, State::Swirl, State::Playing, State::Sleeve, State::WindDown, State::FadeOut}) {
    Show s;
    t = 0;
    if (st != State::Idle) t = buildTo(s, st);
    s.powerCommand(t);
    TEST_ASSERT_EQUAL(st, s.state());
  }
}

void test_update_ends_show_from_every_state() {
  const State all[] = {State::Swirl, State::Joining, State::Online, State::Waiting, State::NeedleDrop,
                       State::Playing, State::Sleeve, State::Lit, State::WindDown, State::FadeOut};
  for (State st : all) {
    Show s;
    buildTo(s, st);
    TEST_ASSERT_EQUAL(st, s.state());
    s.updateStarted();
    TEST_ASSERT_EQUAL(State::Done, s.state());
    TEST_ASSERT_FALSE(s.drawing());
    TEST_ASSERT_FALSE(s.forcesOn());
    s.advance(900000);
    TEST_ASSERT_EQUAL(State::Done, s.state());
  }
  Show i;
  i.updateStarted();
  TEST_ASSERT_EQUAL(State::Idle, i.state());
  i.credsReceived(0);
  TEST_ASSERT_EQUAL(State::Swirl, i.state());
}

void test_update_in_sleeve_drops_cover() {
  Show s;
  buildTo(s, State::Sleeve);
  TEST_ASSERT_TRUE(s.holdsCover());
  s.updateStarted();
  TEST_ASSERT_EQUAL(State::Done, s.state());
  TEST_ASSERT_FALSE(s.holdsCover());
}

void test_update_forgets_remembered_creds() {
  Show s;
  buildTo(s, State::WindDown);
  s.credsReceived(2700);
  s.updateStarted();
  s.advance(9000);
  TEST_ASSERT_EQUAL(State::Done, s.state());
}

void test_done_ignores_new_events() {
  Show s;
  buildTo(s, State::Lit);
  s.powerCommand(8000);
  TEST_ASSERT_EQUAL(State::Done, s.state());
  s.abandonCover(8100);
  s.powerCommand(8100);
  s.updateStarted();
  s.credsReceived(8200);
  TEST_ASSERT_FALSE(s.offerCover(8200));
  s.advance(9000);
  TEST_ASSERT_EQUAL(State::Done, s.state());
  TEST_ASSERT_FALSE(s.holdsCover());
}

void test_holds_cover_ends_with_sleeve() {
  Show s;
  TEST_ASSERT_FALSE(s.holdsCover());
  s.credsReceived(0);
  s.joinOk();
  s.setLink(Link::Linked);
  s.advance(0);
  s.advance(4300);
  TEST_ASSERT_FALSE(s.holdsCover());
  TEST_ASSERT_TRUE(s.offerCover(4300));
  TEST_ASSERT_TRUE(s.holdsCover());
  s.advance(5500);
  TEST_ASSERT_EQUAL(State::Sleeve, s.state());
  TEST_ASSERT_TRUE(s.holdsCover());
  s.advance(5500 + 2299);
  TEST_ASSERT_TRUE(s.holdsCover());
  s.advance(5500 + 2300);
  TEST_ASSERT_EQUAL(State::Lit, s.state());
  TEST_ASSERT_FALSE(s.holdsCover());
}

void test_one_late_advance_lands_in_the_right_place() {
  Show a;  // Lit from 7800: one call far past its end
  a.credsReceived(0);
  a.joinOk();
  a.setLink(Link::Linked);
  a.advance(0);
  a.advance(5500);
  a.offerCover(5500);
  a.advance(7800);
  TEST_ASSERT_EQUAL(State::Lit, a.state());
  a.advance(7800 + 500000);
  TEST_ASSERT_EQUAL(State::Done, a.state());

  Show b;  // Swirl with joinOk set: one call 10 s later is Waiting, and its clock began at 5100 + 1000
  b.credsReceived(1000);
  b.joinOk();
  b.advance(1000);
  b.advance(11000);
  TEST_ASSERT_EQUAL(State::Waiting, b.state());
  b.advance(1000 + 4100 + 599990);
  TEST_ASSERT_EQUAL(State::Waiting, b.state());
  b.advance(1000 + 4100 + 600000);
  TEST_ASSERT_EQUAL(State::FadeOut, b.state());
}

void test_fade_out_keeps_record_turning() {
  Show s;
  buildTo(s, State::FadeOut);  // from Waiting at 4100, fade since 604100
  uint16_t prev = s.scene(604100).angle;
  for (uint32_t t = 604133; t < 605000; t += 33) {
    const uint16_t a = s.scene(t).angle;
    const uint16_t d = (uint16_t)(a - prev);
    TEST_ASSERT_TRUE(d > 1000 && d <= 1300);
    prev = a;
  }
  TEST_ASSERT_EQUAL_UINT8(0, s.scene(604500).arm);
  TEST_ASSERT_EQUAL_UINT16(256, s.scene(604500).swirl);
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
  RUN_TEST(test_wrong_password_winds_down_to_idle);
  RUN_TEST(test_wind_down_record_stops_smoothly);
  RUN_TEST(test_join_failed_during_swirl_waits_for_swirl);
  RUN_TEST(test_joining_times_out_after_60s);
  RUN_TEST(test_second_attempt_runs_the_show_again);
  RUN_TEST(test_creds_during_wind_down_restart_show);
  RUN_TEST(test_join_ok_during_wind_down_carries_into_restart);
  RUN_TEST(test_join_failed_during_wind_down_carries_into_restart);
  RUN_TEST(test_join_result_during_wind_down_without_creds_is_ignored);
  RUN_TEST(test_first_join_result_during_wind_down_wins);
  RUN_TEST(test_brightness_returns_to_ten_in_wind_down);
  RUN_TEST(test_brightness_floor_in_wind_down_and_fade_out);
  RUN_TEST(test_join_result_first_one_wins);
  RUN_TEST(test_waiting_times_out_to_fade_then_done);
  RUN_TEST(test_waiting_times_out_across_millis_wrap);
  RUN_TEST(test_playing_times_out_after_30s);
  RUN_TEST(test_rejected_link_in_playing_fades_at_once);
  RUN_TEST(test_rejected_link_in_needle_drop_waits);
  RUN_TEST(test_cover_before_link_ends_show);
  RUN_TEST(test_cover_in_wind_down_or_fade_ends_show);
  RUN_TEST(test_cover_in_idle_sleeve_lit_changes_nothing);
  RUN_TEST(test_cover_offered_after_playing_timeout_is_not_swallowed);
  RUN_TEST(test_abandon_cover_in_sleeve_goes_lit);
  RUN_TEST(test_abandon_cover_in_playing_goes_lit);
  RUN_TEST(test_abandon_cover_does_nothing_elsewhere);
  RUN_TEST(test_power_command_ends_lit_only);
  RUN_TEST(test_update_ends_show_from_every_state);
  RUN_TEST(test_update_in_sleeve_drops_cover);
  RUN_TEST(test_update_forgets_remembered_creds);
  RUN_TEST(test_done_ignores_new_events);
  RUN_TEST(test_holds_cover_ends_with_sleeve);
  RUN_TEST(test_one_late_advance_lands_in_the_right_place);
  RUN_TEST(test_fade_out_keeps_record_turning);
  return UNITY_END();
}
