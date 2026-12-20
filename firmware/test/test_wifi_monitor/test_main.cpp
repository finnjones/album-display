#include <unity.h>
#include "core/wifi_monitor.h"

void setUp() {}
void tearDown() {}

// Drives a joined monitor to its first Rejoin: two failed requests, then 120 s of quiet.
static LinkAction driveToRejoin(WifiMonitor& m) {
  m.onJoined(0, "aa:bb:cc:dd:ee:ff", 6);
  m.onOutbound(1000, false);
  m.onOutbound(2000, false);
  return m.step(122000, true, false);
}

void test_readout_after_join_and_samples() {
  WifiMonitor m;
  m.onJoined(0, "aa:bb:cc:dd:ee:ff", 6);
  m.onSample(5000, -70);
  m.onSample(10000, -72);
  m.onSample(15000, -71);
  WifiReadout r = m.readout(16000);
  TEST_ASSERT_TRUE(r.hasRssi);
  TEST_ASSERT_EQUAL_INT8(-71, r.rssi);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)SignalBand::Fair, (uint8_t)r.band);
  TEST_ASSERT_EQUAL_STRING("aa:bb:cc:dd:ee:ff", r.bssid.c_str());
  TEST_ASSERT_EQUAL_UINT8(6, r.channel);
}

void test_band_from_first_sample() {
  WifiMonitor m;
  TEST_ASSERT_EQUAL_UINT8((uint8_t)SignalBand::None, (uint8_t)m.band());
  m.onJoined(0, "aa:bb:cc:dd:ee:ff", 6);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)SignalBand::None, (uint8_t)m.band());
  m.onSample(5000, -80);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)SignalBand::Weak, (uint8_t)m.band());
}

void test_drop_counted_once_per_loss() {
  WifiMonitor m;
  m.onJoined(0, "aa:bb:cc:dd:ee:ff", 6);
  m.onDropped(1000, 200);
  for (int i = 0; i < 50; i++) m.onDropped(2000 + i, 201);
  WifiReadout r = m.readout(5000);
  TEST_ASSERT_EQUAL_UINT32(1, r.drops);
  TEST_ASSERT_EQUAL_STRING("beacon_timeout", r.lastDrop.c_str());
}

void test_self_rejoin_is_not_a_drop() {
  WifiMonitor m;
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)driveToRejoin(m));
  m.onDropped(122500, 8);
  WifiReadout r = m.readout(123000);
  TEST_ASSERT_EQUAL_UINT32(0, r.drops);
  TEST_ASSERT_EQUAL_STRING("", r.lastDrop.c_str());
  TEST_ASSERT_EQUAL_UINT32(1, r.rejoins);
}

void test_rejoins_again_while_waiting_for_an_address() {
  WifiMonitor m;
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)driveToRejoin(m));
  m.onDropped(122500, 8);
  uint32_t t = 123000;
  while (m.step(t, false, false, true) != LinkAction::Rejoin && t < 1000000) t += 1000;
  TEST_ASSERT_UINT32_WITHIN(5000, 420000, t);  // 5 minutes after the first
  m.onDropped(t + 500, 8);
  WifiReadout r = m.readout(t + 1000);
  TEST_ASSERT_EQUAL_UINT32(0, r.drops);
  TEST_ASSERT_EQUAL_UINT32(2, r.rejoins);
}

void test_drop_after_self_rejoin_completes_counts() {
  WifiMonitor m;
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Rejoin, (uint8_t)driveToRejoin(m));
  m.onDropped(122500, 8);
  m.onJoined(125000, "aa:bb:cc:dd:ee:ff", 6);
  m.onDropped(130000, 200);
  WifiReadout r = m.readout(131000);
  TEST_ASSERT_EQUAL_UINT32(1, r.drops);
  TEST_ASSERT_EQUAL_STRING("beacon_timeout", r.lastDrop.c_str());
}

void test_drop_clears_signal() {
  WifiMonitor m;
  m.onJoined(0, "aa:bb:cc:dd:ee:ff", 6);
  m.onSample(5000, -70);
  m.onDropped(6000, 200);
  WifiReadout r = m.readout(7000);
  TEST_ASSERT_FALSE(r.hasRssi);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)SignalBand::None, (uint8_t)r.band);
  TEST_ASSERT_EQUAL_STRING("", r.bssid.c_str());
  TEST_ASSERT_EQUAL_UINT8(0, r.channel);
}

void test_since_ok_null_until_first_proof() {
  WifiMonitor m;
  m.onJoined(0, "aa:bb:cc:dd:ee:ff", 6);
  TEST_ASSERT_FALSE(m.readout(1000).hasSinceOk);
  m.onServed(1000);
  WifiReadout r = m.readout(4500);
  TEST_ASSERT_TRUE(r.hasSinceOk);
  TEST_ASSERT_EQUAL_UINT32(3, r.sinceOkS);
}

void test_not_joined_minute_is_recorded() {
  WifiMonitor m;
  m.step(0, false, false);
  m.step(30000, false, false);
  m.step(60000, false, false);
  TEST_ASSERT_EQUAL_UINT32(1, (uint32_t)m.history().size());
  TEST_ASSERT_EQUAL_INT8(WifiHistory::NO_RSSI, m.history().rssiMin(0));
  TEST_ASSERT_EQUAL_INT8(0, m.history().ok(0));
}

void test_history_ok_from_served_and_outbound() {
  WifiMonitor m;
  m.onJoined(0, "aa:bb:cc:dd:ee:ff", 6);
  m.step(0, true, false);
  m.onSample(1000, -70);
  m.onServed(2000);
  m.step(60000, true, false);       // closes minute 0: served -> ok
  m.onOutbound(61000, false);
  m.step(120000, true, false);      // closes minute 1: failed
  m.onOutbound(121000, true);
  m.step(180000, true, false);      // closes minute 2: got a status -> ok
  TEST_ASSERT_EQUAL_UINT32(3, (uint32_t)m.history().size());
  TEST_ASSERT_EQUAL_INT8(1, m.history().ok(0));
  TEST_ASSERT_EQUAL_INT8(0, m.history().ok(1));
  TEST_ASSERT_EQUAL_INT8(1, m.history().ok(2));
  TEST_ASSERT_EQUAL_INT8(-70, m.history().rssiMin(0));
}

void test_unanswered_probe_of_silent_router_leaves_minute_untried() {
  WifiMonitor m;
  m.onJoined(0, "aa:bb:cc:dd:ee:ff", 6);
  m.step(0, true, false);
  m.onProbeDone(30000, false);      // the router has never answered: not a failure
  m.step(60000, true, false);
  TEST_ASSERT_EQUAL_INT8(-1, m.history().ok(0));
}

void test_unanswered_probe_of_known_router_marks_minute_failed() {
  WifiMonitor m;
  m.onJoined(0, "aa:bb:cc:dd:ee:ff", 6);
  m.step(0, true, false);
  m.onProbeDone(10000, true);       // the router answers once: it is known
  m.step(60000, true, false);       // closes minute 0 as ok
  m.onProbeDone(70000, false);
  m.step(120000, true, false);      // closes minute 1 as failed
  TEST_ASSERT_EQUAL_INT8(1, m.history().ok(0));
  TEST_ASSERT_EQUAL_INT8(0, m.history().ok(1));
}

void test_probe_in_flight_is_cleared_by_done_and_skipped() {
  WifiMonitor m;
  m.onJoined(0, "aa:bb:cc:dd:ee:ff", 6);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Probe, (uint8_t)m.step(30000, true, false));
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::None, (uint8_t)m.step(60000, true, false));
  m.onProbeSkipped();
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Probe, (uint8_t)m.step(60000, true, false));
  m.onProbeDone(61000, false);
  TEST_ASSERT_EQUAL_UINT8((uint8_t)LinkAction::Probe, (uint8_t)m.step(90000, true, false));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_readout_after_join_and_samples);
  RUN_TEST(test_band_from_first_sample);
  RUN_TEST(test_drop_counted_once_per_loss);
  RUN_TEST(test_self_rejoin_is_not_a_drop);
  RUN_TEST(test_rejoins_again_while_waiting_for_an_address);
  RUN_TEST(test_drop_after_self_rejoin_completes_counts);
  RUN_TEST(test_drop_clears_signal);
  RUN_TEST(test_since_ok_null_until_first_proof);
  RUN_TEST(test_not_joined_minute_is_recorded);
  RUN_TEST(test_history_ok_from_served_and_outbound);
  RUN_TEST(test_unanswered_probe_of_silent_router_leaves_minute_untried);
  RUN_TEST(test_unanswered_probe_of_known_router_marks_minute_failed);
  RUN_TEST(test_probe_in_flight_is_cleared_by_done_and_skipped);
  return UNITY_END();
}
