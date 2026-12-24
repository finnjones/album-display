#include <unity.h>

#include "core/clock_policy.h"

void setUp() {}
void tearDown() {}

static ClockPanelInputs base() {
  ClockPanelInputs in;
  in.enabled = true;
  in.powerOn = false;
  in.clockSynced = true;
  in.bootCoverDone = true;
  return in;
}

static void test_wanted_truth_table() {
  TEST_ASSERT_TRUE(clockWanted(base()));
  ClockPanelInputs in = base();
  in.enabled = false;
  TEST_ASSERT_FALSE(clockWanted(in));
  in = base();
  in.powerOn = true;
  TEST_ASSERT_FALSE(clockWanted(in));
  in = base();
  in.clockSynced = false;
  TEST_ASSERT_FALSE(clockWanted(in));
  in = base();
  in.bootCoverDone = false;
  TEST_ASSERT_FALSE(clockWanted(in));
  in = base();
  in.setupMode = true;
  TEST_ASSERT_FALSE(clockWanted(in));
  TEST_ASSERT_TRUE(clockTaken(in));
  in = base();
  in.showOwns = true;
  TEST_ASSERT_FALSE(clockWanted(in));
  TEST_ASSERT_TRUE(clockTaken(in));
  in = base();
  in.updateActive = true;
  TEST_ASSERT_FALSE(clockWanted(in));
  TEST_ASSERT_TRUE(clockTaken(in));
  TEST_ASSERT_FALSE(clockTaken(base()));

  in = base();
  in.previewing = true;
  in.enabled = false;
  TEST_ASSERT_TRUE(clockWanted(in));
  in = base();
  in.previewing = true;
  in.powerOn = true;
  TEST_ASSERT_TRUE(clockWanted(in));
  in = base();
  in.previewing = true;
  in.clockSynced = false;
  TEST_ASSERT_FALSE(clockWanted(in));
  in = base();
  in.previewing = true;
  in.updateActive = true;
  TEST_ASSERT_FALSE(clockWanted(in));
}

// On and nothing playing: a second reason, whatever `enabled` (the clock when off) says.
static void test_wanted_when_idle() {
  for (int enabled = 0; enabled < 2; enabled++) {
    ClockPanelInputs in = base();
    in.enabled = enabled;
    in.powerOn = true;
    TEST_ASSERT_FALSE(clockWanted(in));
    in.idle = true;
    TEST_ASSERT_TRUE(clockWanted(in));
    in.clockSynced = false;
    TEST_ASSERT_FALSE(clockWanted(in));
    in.clockSynced = true;
    in.updateActive = true;
    TEST_ASSERT_FALSE(clockWanted(in));
    in.updateActive = false;
    in.powerOn = false;  // off stays black unless the clock when off is on
    TEST_ASSERT_EQUAL(enabled, clockWanted(in));
  }
}

// By day the display's own brightness, 0 included; off, or in a preview, the clock's.
static void test_panel_brightness() {
  ClockPanelInputs in = base();
  TEST_ASSERT_EQUAL_UINT8(8, clockPanelPct(in, 8, 60));
  in.idle = true;
  TEST_ASSERT_EQUAL_UINT8(8, clockPanelPct(in, 8, 60));
  in.powerOn = true;
  TEST_ASSERT_EQUAL_UINT8(60, clockPanelPct(in, 8, 60));
  TEST_ASSERT_EQUAL_UINT8(0, clockPanelPct(in, 8, 0));
  in.previewing = true;
  TEST_ASSERT_EQUAL_UINT8(8, clockPanelPct(in, 8, 60));
  TEST_ASSERT_EQUAL_UINT8(CLOCK_MIN_BRIGHTNESS_PCT, clockPanelPct(in, 0, 60));
}

static void test_fade_in() {
  ClockRun r;
  TEST_ASSERT_FALSE(r.owns());
  TEST_ASSERT_EQUAL_UINT8(0, r.fade(500));
  TEST_ASSERT_TRUE(r.step(1000, true, false) == ClockRun::Event::Started);
  TEST_ASSERT_TRUE(r.owns());
  TEST_ASSERT_EQUAL_UINT8(0, r.fade(1000));
  TEST_ASSERT_TRUE(r.fading(1400));
  uint8_t mid = r.fade(1400);
  TEST_ASSERT_TRUE(mid == 127 || mid == 128);
  TEST_ASSERT_EQUAL_UINT8(255, r.fade(1800));
  TEST_ASSERT_FALSE(r.fading(1800));
  TEST_ASSERT_EQUAL_UINT8(255, r.fade(5000));
  TEST_ASSERT_TRUE(r.owns());
  TEST_ASSERT_TRUE(r.step(5000, true, false) == ClockRun::Event::None);
  TEST_ASSERT_TRUE(r.owns());
  TEST_ASSERT_EQUAL_UINT8(255, r.fade(5001));
}

static ClockRun showing(uint32_t t0) {
  ClockRun r;
  r.step(t0, true, false);
  r.step(t0 + CLOCK_FADE_IN_MS, true, false);
  return r;
}

static void test_fade_out_then_ended() {
  ClockRun r = showing(1000);
  TEST_ASSERT_TRUE(r.step(10000, false, false) == ClockRun::Event::None);
  TEST_ASSERT_TRUE(r.owns());
  TEST_ASSERT_TRUE(r.fading(10200));
  uint8_t mid = r.fade(10200);
  TEST_ASSERT_TRUE(mid == 127 || mid == 128);
  TEST_ASSERT_TRUE(r.step(10399, false, false) == ClockRun::Event::None);
  TEST_ASSERT_TRUE(r.owns());
  TEST_ASSERT_TRUE(r.step(10400, false, false) == ClockRun::Event::Ended);
  TEST_ASSERT_FALSE(r.owns());
  TEST_ASSERT_EQUAL_UINT8(0, r.fade(10400));
  TEST_ASSERT_TRUE(r.step(10401, false, false) == ClockRun::Event::None);
}

static void test_taken_leaves_at_once() {
  ClockRun r = showing(1000);
  TEST_ASSERT_TRUE(r.step(5000, true, true) == ClockRun::Event::None);
  TEST_ASSERT_FALSE(r.owns());
  TEST_ASSERT_EQUAL_UINT8(0, r.fade(5000));
  TEST_ASSERT_TRUE(r.step(5001, false, false) == ClockRun::Event::None);
  // Taken while idle: nothing starts.
  ClockRun idle;
  TEST_ASSERT_TRUE(idle.step(100, true, true) == ClockRun::Event::None);
  TEST_ASSERT_FALSE(idle.owns());
  // Taken mid fade-out also leaves without an Ended.
  ClockRun o = showing(1000);
  o.step(10000, false, false);
  TEST_ASSERT_TRUE(o.step(10100, false, true) == ClockRun::Event::None);
  TEST_ASSERT_FALSE(o.owns());
  TEST_ASSERT_TRUE(o.step(10500, false, false) == ClockRun::Event::None);
}

static void test_wanted_again_during_fade_out() {
  ClockRun r = showing(1000);
  r.step(10000, false, false);
  uint8_t before = r.fade(10200);
  TEST_ASSERT_TRUE(before == 127 || before == 128);
  TEST_ASSERT_TRUE(r.step(10200, true, false) == ClockRun::Event::None);
  TEST_ASSERT_TRUE(r.owns());
  TEST_ASSERT_EQUAL_UINT8(before, r.fade(10200));
  TEST_ASSERT_TRUE(r.fade(10300) > before);
  // Reaches full within one full fade-in time from the restart (about half of it from mid level).
  TEST_ASSERT_EQUAL_UINT8(255, r.fade(10200 + CLOCK_FADE_IN_MS));
  TEST_ASSERT_TRUE(r.fade(10200 + 400) >= 250);
}

static void test_drop() {
  ClockRun r = showing(1000);
  r.drop();
  TEST_ASSERT_FALSE(r.owns());
  TEST_ASSERT_EQUAL_UINT8(0, r.fade(5000));
  TEST_ASSERT_TRUE(r.step(5000, false, false) == ClockRun::Event::None);
}

static void test_millis_wrap() {
  ClockRun r;
  TEST_ASSERT_TRUE(r.step(0xFFFFFF00u, true, false) == ClockRun::Event::Started);
  uint8_t mid = r.fade(0xFFFFFF00u + 400);
  TEST_ASSERT_TRUE(mid == 127 || mid == 128);
  TEST_ASSERT_EQUAL_UINT8(255, r.fade(0xFFFFFF00u + 800));
  // Fade-out across the wrap.
  r.step(0xFFFFFF00u + 800, true, false);
  TEST_ASSERT_TRUE(r.step(0xFFFFFF00u + 1000, false, false) == ClockRun::Event::None);
  uint8_t o = r.fade(0xFFFFFF00u + 1200);
  TEST_ASSERT_TRUE(o == 127 || o == 128);
  TEST_ASSERT_TRUE(r.step(0xFFFFFF00u + 1400, false, false) == ClockRun::Event::Ended);
}

static void test_frame_pacing() {
  TEST_ASSERT_EQUAL_UINT32(33, clockFrameMs(0, false));
  TEST_ASSERT_EQUAL_UINT32(33, clockFrameMs(2, false));
  TEST_ASSERT_EQUAL_UINT32(66, clockFrameMs(3, false));
  TEST_ASSERT_EQUAL_UINT32(33, clockFrameMs(30, true));
}

static void test_brightness_floor() {
  TEST_ASSERT_EQUAL_UINT8(CLOCK_MIN_BRIGHTNESS_PCT, clockBrightnessPct(0));
  TEST_ASSERT_EQUAL_UINT8(8, clockBrightnessPct(8));
  TEST_ASSERT_EQUAL_UINT8(100, clockBrightnessPct(200));
}

static void test_cover_gate() {
  for (int p = 0; p < 2; p++)
    for (int o = 0; o < 2; o++)
      for (int i = 0; i < 2; i++) TEST_ASSERT_TRUE(coverGate(false, p, o, i) == CoverGate::Free);
  TEST_ASSERT_TRUE(coverGate(true, true, true, false) == CoverGate::EndsPreview);
  TEST_ASSERT_TRUE(coverGate(true, false, false, false) == CoverGate::Hidden);
  TEST_ASSERT_TRUE(coverGate(true, true, false, false) == CoverGate::Hidden);
  TEST_ASSERT_TRUE(coverGate(true, false, true, false) == CoverGate::Hidden);
  // Nothing plays: the cover is only stored, preview or not.
  TEST_ASSERT_TRUE(coverGate(true, false, true, true) == CoverGate::Hidden);
  TEST_ASSERT_TRUE(coverGate(true, true, true, true) == CoverGate::Hidden);
}

// Switched on while the clock still shows: it is on its way out. A preview with the display on is not.
void test_clock_leaving() {
  TEST_ASSERT_TRUE(clockLeaving(true, false, true, false));
  TEST_ASSERT_FALSE(clockLeaving(true, true, true, false));
  TEST_ASSERT_FALSE(clockLeaving(true, false, false, false));
  TEST_ASSERT_FALSE(clockLeaving(true, true, false, false));
  for (int p = 0; p < 2; p++)
    for (int o = 0; o < 2; o++) TEST_ASSERT_FALSE(clockLeaving(false, p, o, false));
  // The idle clock stays: the Spotify checks must go on under it, or the music starting would not be noticed.
  TEST_ASSERT_FALSE(clockLeaving(true, false, true, true));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_wanted_truth_table);
  RUN_TEST(test_wanted_when_idle);
  RUN_TEST(test_panel_brightness);
  RUN_TEST(test_fade_in);
  RUN_TEST(test_fade_out_then_ended);
  RUN_TEST(test_taken_leaves_at_once);
  RUN_TEST(test_wanted_again_during_fade_out);
  RUN_TEST(test_drop);
  RUN_TEST(test_millis_wrap);
  RUN_TEST(test_frame_pacing);
  RUN_TEST(test_brightness_floor);
  RUN_TEST(test_cover_gate);
  RUN_TEST(test_clock_leaving);
  return UNITY_END();
}
