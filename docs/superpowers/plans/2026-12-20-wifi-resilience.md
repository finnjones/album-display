# Wi-Fi Resilience Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or
> superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The display reports its Wi-Fi signal and health, re-joins Wi-Fi by itself when nothing gets through,
makes each Spotify check tolerate more loss, and the app waits about 20 s and says why before it gives up.

**Architecture:** All decisions are pure C++ in `firmware/src/core/` (signal bands, a 120-minute history, the
proof-of-life and re-join rules, JSON shapes, HTTP body framing), composed by one `WifiMonitor` and tested
natively. A thin device layer (`hw/wifi_link`) feeds it Wi-Fi events, signal samples, router probes and traffic
results, and acts on what it returns. The app gains optional fields, longer limits, one re-send of actions, a
20 s patience clock on Home and pure wording functions.

**Tech Stack:** ESP32 (no PSRAM), Arduino-ESP32 3.3.13 via pioarduino (ESP-IDF 5.5.6), FreeRTOS, C++17,
ArduinoJson 7, Unity native tests; Kotlin, Compose, OkHttp 4, kotlinx.serialization, coroutines-test,
MockWebServer, Paparazzi; PowerShell 5.1 for one tool.

**Spec:** `docs/superpowers/specs/2026-12-20-wifi-resilience-design.md` (approved by the owner 2026-12-20).
Read it before any task. Where this plan and the spec differ, the spec wins unless "Calls made in this plan"
names the difference.

## Global Constraints

- `<worktree>` is this branch's checkout (`claude/wifi-resilience`). The repo is public: never write a real home
  path into a committed file.
- `secrets.h`, `android/local.properties` and the key folder outside the repo are never opened, printed or
  searched; an exclusion pattern is not a reliable guard. Search firmware code only with `git grep` (tracked
  files only) or inside named subfolders (`firmware/src`, `firmware/test`, `tools`, `android/app/src`). Both
  files exist in `<worktree>` as build inputs; leave them alone.
- No Wi-Fi name, password, token or device key in any log line or response. Access point address and channel
  only behind the device key; the open `GET /info` gains `rssi` and nothing else.
- The local API only gains fields and one route. `API_VERSION` stays 1. `FIRMWARE_VERSION`, `FIRMWARE_BUILD`,
  `versionCode` and `versionName` are not touched (the owner's, through `tools/release.sh`).
- New app with old firmware, and old app with new firmware, both keep working: every new field is optional in
  the app, and a missing `/wifi/history` is not an error.
- Panel code, colour depth (`PANEL_COLOR_DEPTH_BITS 8`), the double buffer and the one-frame cover swap are not
  touched. Nothing restarts the display or blanks the panel.
- Memory: never two outbound TCP connections at once; no new allocation above 1.5 KB on the main loop task while
  it serves a request; nothing new is held permanently above 512 bytes of heap.
- `firmware/src/core/` is pure C++17 with no Arduino or ESP-IDF headers and is written test-first with Unity.
  `firmware/src/hw/` has no host tests and is proven by device builds and by reading.
- Every unsigned millisecond comparison is written as a difference (`now - then >= limit`), never `now >= then +
  limit`, so it survives the 49.7-day wrap.
- Exact values: signal sample every 5000 ms, median of the last 5; bands `good` ≥ -65, `fair` -66..-75, `weak`
  -76..-85, `very_weak` < -85; history 120 one-minute entries; probe after 30 000 ms without proof of life, up to
  3 echoes 1000 ms apart, again every 30 000 ms; re-join trigger 120 000 ms without proof of life and ≥ 2 failed
  attempts; calm reset 30 min; poll wake after ≥ 30 000 ms quiet; transport limits 10 000 ms, 20 000 ms on `weak`
  or `very_weak`; `CONFIG_LWIP_TCP_RTO_TIME=1000`; held connection closed after 10 000 ms without a poll; app
  limits connect 8 s, read 10 s, call 20 s, re-sent actions call 10 s; Home patience 20 000 ms; Home poll 5000 ms;
  discovery 10 000 ms; weak-signal memory 24 h.
- Exact copy: "Reconnecting…"; "Can't reach the display"; "Can't reach the display. Its Wi-Fi signal was weak
  when last seen."; "The display's Wi-Fi signal is weak. Covers may be slow to change."; band words Good, Fair,
  Weak, Very weak; the five Settings lines in Task 8.
- Commands. Native tests, from `<worktree>/firmware`: `"~/.platformio/penv/Scripts/pio.exe" test -e native` (add
  `-f <test_dir>` for one suite). Device build (minutes; run in the background):
  `MSYS_NO_PATHCONV=1 wsl -d Debian -- bash "/mnt/c/<worktree>/tools/wsl_build.sh" run -e esp32dev` (and
  `-e release`). App, from `<worktree>/android`: `./gradlew.bat :app:testDebugUnitTest` and
  `./gradlew.bat :app:verifyPaparazziDebug`; new snapshots are recorded with `:app:recordPaparazziDebug`, after
  which `git status` must show added PNG files only, none modified.
- The display is sealed and cannot be flashed by the builder: there are no device steps. Anything that needs the
  display goes into `docs/acceptance-wifi-resilience.md` (Task 11) for the owner.
- Commit on this branch only; never push, merge, stash or switch branches. Messages follow the repo style
  (`feat(fw): …`, `feat(app): …`, `test(fw): …`, `docs: …`) and end with the implementing model's
  `Co-Authored-By` line.

## Review Focus

1. **The access point is down for hours.** The framework raises a "disconnected" event at every failed retry.
   `drops` must count one loss, `lastDrop` must keep the reason of the loss and not of the last retry, and a
   re-join the display started itself must not count as a drop. → Task 3,
   `test_drop_counted_once_per_loss`, `test_self_rejoin_is_not_a_drop`.
2. **Old firmware with the new app** (the display runs 0.2.1 today): no `wifi` object, no `/wifi/history`. Home
   and Settings look exactly as now, no error, and no request is made for the history. → Task 7,
   `oldStateParsesWithNullWifi`; Task 9, `oldFirmwareHasNoSignal`; Task 10,
   `oldFirmwareShowsNoHealthAndAsksNoHistory`; the existing snapshots must verify unchanged.
3. **A quiet link the display should leave alone**: panel off all night, a router that never answers pings, or a
   Spotify outage on a good link. No re-join, ever. → Task 2, `test_idle_display_never_rejoins`,
   `test_never_answered_router_does_not_count`, `test_probe_answers_prevent_rejoin_during_spotify_outage`.
4. **Clocks that jump.** `millis()` wraps during a quiet spell or a history minute; the phone's clock is set
   back so the remembered signal is "in the future". No spurious re-join, no lost minute, no weak-signal wording
   from a nonsense age. → Task 1, `test_tick_across_millis_wrap`; Task 2, `test_rules_hold_across_millis_wrap`;
   Task 8, `rememberedSignalFromTheFutureIsIgnored`.
5. **A slow failure on the phone.** A lost display costs up to 8 s per connect and 10 s of discovery, so a
   "20 s" rule driven by failed calls returning would show the error after about 40 s. The error must appear at
   20 s whatever is in flight. → Task 9, `slowLookupStillErrorsAt20s`.

## Calls made in this plan (for the owner to check)

- **Re-join waits.** Read as: the first re-join comes at the 2-minute trigger, the second no sooner than 5 min
  after the first, later ones no sooner than 15 min after the one before. This matches the spec's acceptance
  check ("re-joins after about 2 minutes, then waits 5 and 15").
- **A minute spent off the network is recorded as "nothing got through"** (`ok: false`), so the Settings line
  "longest gap" includes outages where the display fell off Wi-Fi entirely, not only joined-but-dead spells.
- `"minutes"` in `/wifi/history` is always 120 (the window); the arrays carry however many minutes exist.
- The signal pill is hidden while Home says "Reconnecting…" (the figure would be stale).
- The one re-send applies to power, settings (which carries brightness) and Spotify link. Unlink and reset are
  sent once.
- Settings wording not fixed by the spec: `software` reads "last start: restart", `other` "last start: unknown";
  a gap that reaches the newest minute reads "just now"; durations read "under a minute", "12 min",
  "3 h 12 min", "2 d 3 h".
- A failed action (after its re-send) still shows the error card at once; only background reads get the 20 s.

## File Map

| Path | Responsibility |
|---|---|
| `firmware/src/core/wifi_signal.{h,cpp}` | bands, median filter, drop-reason names, transport limit by band |
| `firmware/src/core/wifi_history.{h,cpp}` | 120 one-minute entries: weakest signal, got-through flag |
| `firmware/src/core/link_watch.{h,cpp}` | proof of life, when to probe, when to re-join, when to wake the poll |
| `firmware/src/core/wifi_monitor.{h,cpp}` | composes the three; counts drops; produces the readout |
| `firmware/src/core/api_json.{h,cpp}` | new `/state` fields, `rssi` in `/info`, history JSON |
| `firmware/src/core/http_framing.{h,cpp}` | 3c: which framing a reply uses; chunked decoding as a `BodySource` |
| `firmware/src/hw/wifi_link.{h,cpp}` | device glue: events, sampling, router probe, re-join, one lock |
| `firmware/src/hw/sys_stats.{h,cpp}` | restart reason, heap low-water mark, Spotify check counters |
| `firmware/src/hw/{provisioning,https_transport,spotify_task,web_api}.cpp`, `main.cpp` | wiring |
| `android/.../api/{ApiModels,DisplayApi}.kt`, `data/{DeviceStore,DisplayRepository}.kt` | fields, limits, re-send, memory keys |
| `android/.../domain/{SignalText,HealthLines}.kt` | every new string, as pure functions |
| `android/.../home/*`, `settings/*`, `nav/AppNav.kt` | patience, pill, notices, Settings lines |
| `tools/wifi_probe.ps1`, `docs/api.md`, `docs/acceptance-wifi-resilience.md` | tool column, API doc, owner's checks |

`android/...` is `android/app/src/main/java/com/albumdisplay/app`; tests mirror it under `android/app/src/test/java/...`.

---

### Task 1: Signal bands, smoothing, names and the minute history (core)

**Files:**
- Create: `firmware/src/core/wifi_signal.h`, `wifi_signal.cpp`, `wifi_history.h`, `wifi_history.cpp`
- Test: `firmware/test/test_wifi_signal/test_main.cpp`, `firmware/test/test_wifi_history/test_main.cpp`

**Interfaces:**
- Consumes: nothing.
- Produces:

```cpp
// core/wifi_signal.h
enum class SignalBand : uint8_t { None, Good, Fair, Weak, VeryWeak };
SignalBand bandFor(int rssi);
const char* bandName(SignalBand b);          // "", "good", "fair", "weak", "very_weak"
uint32_t transportLimitMs(SignalBand b);     // 20000 for Weak and VeryWeak, otherwise 10000
std::string dropReasonName(uint8_t code);
class SignalFilter {                         // the last 5 samples
 public:
  void add(int8_t rssi);
  void clear();
  size_t count() const;
  int8_t median() const;                     // even count: the weaker of the two middle values; 0 when empty
};

// core/wifi_history.h
class WifiHistory {
 public:
  static constexpr size_t CAPACITY = 120;
  static constexpr int8_t NO_RSSI = 127;     // no sample in that minute: not joined
  void noteSample(int8_t rssi);
  void noteOk();                             // something got through
  void noteFailed();                         // something was tried and failed
  void tick(uint32_t nowMs);                 // first call opens a minute; closes one per 60000 ms elapsed
  size_t size() const;                       // closed minutes, at most CAPACITY
  int8_t rssiMin(size_t i) const;            // i = 0 is the oldest
  int8_t ok(size_t i) const;                 // 1, 0, or -1 when nothing was tried
};
```

Named drop reasons (every other code is `reason_<number>`): 1 `unspecified`, 2 `auth_expire`, 3 `auth_leave`,
4 `assoc_expire`, 5 `assoc_toomany`, 6 `not_authed`, 7 `not_assoced`, 8 `assoc_leave`,
15 `4way_handshake_timeout`, 200 `beacon_timeout`, 201 `no_ap_found`, 202 `auth_fail`, 203 `assoc_fail`,
204 `handshake_timeout`, 205 `connection_fail`, 206 `ap_tsf_reset`, 207 `roaming`.

- [ ] **Step 1: Write the failing tests** (Unity, same layout as `firmware/test/test_poll_policy/test_main.cpp`).

```cpp
// test_wifi_signal
void test_band_edges() {
  TEST_ASSERT_EQUAL((int)SignalBand::Good, (int)bandFor(-30));
  TEST_ASSERT_EQUAL((int)SignalBand::Good, (int)bandFor(-65));
  TEST_ASSERT_EQUAL((int)SignalBand::Fair, (int)bandFor(-66));
  TEST_ASSERT_EQUAL((int)SignalBand::Fair, (int)bandFor(-75));
  TEST_ASSERT_EQUAL((int)SignalBand::Weak, (int)bandFor(-76));
  TEST_ASSERT_EQUAL((int)SignalBand::Weak, (int)bandFor(-85));
  TEST_ASSERT_EQUAL((int)SignalBand::VeryWeak, (int)bandFor(-86));
}
void test_band_names();                 // "", "good", "fair", "weak", "very_weak" for the five values
void test_limit_is_20s_only_when_weak();// None, Good, Fair -> 10000; Weak, VeryWeak -> 20000
void test_median_of_last_five();        // add -70,-90,-71,-72,-73 -> -72; then add -60 -> -72 (the -70 has left)
void test_median_with_fewer_samples();  // {-80} -> -80; {-70,-80} -> -80; {-70,-80,-75} -> -75; clear() -> count 0
void test_drop_reason_names();          // 200 beacon_timeout, 2 auth_expire, 8 assoc_leave, 15 4way_handshake_timeout,
                                        // 99 -> "reason_99", 0 -> "reason_0"
// test_wifi_history (m(n) = n * 60000)
void test_minute_keeps_weakest_sample_and_ok();   // tick(0); samples -70,-88,-75; noteOk(); tick(m(1)) -> size 1, -88, 1
void test_failed_minute_is_false_and_ok_wins();   // minute A: noteFailed -> 0; minute B: failed, ok, failed -> 1
void test_untried_minute_is_null();               // samples only -> ok -1
void test_minute_without_sample_has_no_rssi();    // noteFailed only -> rssiMin NO_RSSI, ok 0
void test_open_minute_is_not_reported();          // tick(0); noteSample; tick(59999) -> size 0
void test_fewer_than_120_then_oldest_dropped();   // 5 minutes -> size 5 in order; 125 minutes -> size 120, [0] is minute 5's
void test_tick_across_millis_wrap();              // tick(0xFFFFFFFFu - 29999); noteSample(-70); tick(30000) -> size 1, -70
void test_late_tick_closes_every_elapsed_minute();// tick(0); noteSample(-70); tick(m(3)) -> size 3; [0] -70, [1],[2] NO_RSSI and -1
```

- [ ] **Step 2: Run** `pio test -e native -f test_wifi_signal -f test_wifi_history`. Expected: fails to compile
  (headers not found).
- [ ] **Step 3: Implement** the two modules. `WifiHistory` stores two `int8_t` arrays of 120 as a ring (240
  bytes); no heap.
- [ ] **Step 4: Run** the two suites (all pass), then `pio test -e native` (every existing suite still passes).
- [ ] **Step 5: Commit** `feat(fw): signal bands, median filter and minute history`.

### Task 2: Proof of life, probe, re-join and poll-wake rules (core)

**Files:**
- Create: `firmware/src/core/link_watch.h`, `link_watch.cpp`
- Modify: `firmware/src/core/poll_policy.h`, `poll_policy.cpp`
- Test: `firmware/test/test_link_watch/test_main.cpp`; modify `firmware/test/test_poll_policy/test_main.cpp`

**Interfaces:**
- Consumes: nothing.
- Produces:

```cpp
// core/link_watch.h
constexpr uint32_t PROBE_QUIET_MS = 30000, PROBE_GAP_MS = 30000, WAKE_QUIET_MS = 30000;
constexpr uint32_t REJOIN_QUIET_MS = 120000, REJOIN_CALM_MS = 1800000;
constexpr uint8_t REJOIN_MIN_FAILURES = 2;
constexpr uint32_t REJOIN_GAP_MS[3] = {0, 300000, 900000};  // least time since the previous re-join, by level
enum class LinkAction : uint8_t { None, Probe, Rejoin };
class LinkWatch {
 public:
  void onJoined(uint32_t nowMs);                    // the station got an address
  void onProof(uint32_t nowMs);                     // proof of life
  void onFailure(uint32_t nowMs);                   // an outbound request failed in transport
  void onProbeDone(uint32_t nowMs, bool answered);  // a probe round ended
  void onProbeSkipped();                            // a round step() asked for could not be started
  LinkAction step(uint32_t nowMs, bool joined, bool blocked);
  bool takeWakePoll();                              // true once per wake
  bool everProof() const;
  uint32_t sinceProofMs(uint32_t nowMs) const;      // meaningful only when everProof()
  bool probeEverOk() const;
  uint32_t rejoins() const;
};
// core/poll_policy.h
bool wakeCutsWait(uint8_t consecutiveErrors, bool rateHold);  // consecutiveErrors > 0 && !rateHold
```

Rules (the algorithm the signatures do not fix):

- *Quiet start* is the time of the latest of: a proof of life, `onJoined`, or a `step` with `blocked`. The
  failure count is reset whenever quiet start moves.
- `onProof`: if `nowMs - quietStart >= WAKE_QUIET_MS`, raise the wake flag; then move quiet start.
  `onJoined` always raises the wake flag.
- `onProbeDone(answered = true)`: the router has answered (remembered for good) and it is a proof of life.
  `answered = false`: counts as one failure only if the router has ever answered. Either way no round is in
  flight any more.
- `step` returns `None` when not joined. When `blocked` it moves quiet start to now and returns `None`.
- Otherwise, in this order. *Trigger met* = `now - quietStart >= REJOIN_QUIET_MS` and failures ≥
  `REJOIN_MIN_FAILURES`. If the level is above 0 and the trigger has not been met for `REJOIN_CALM_MS`, the
  level returns to 0. If the trigger is met and (no re-join yet, or `now - lastRejoin >= REJOIN_GAP_MS[level]`):
  count the re-join, remember its time, raise the level (at most 2), move quiet start, return `Rejoin`.
- Otherwise, if no round is in flight, `now - quietStart >= PROBE_QUIET_MS` and (no round yet, or
  `now - lastProbeStart >= PROBE_GAP_MS`): mark a round in flight, return `Probe`.

- [ ] **Step 1: Write the failing tests.** Use a helper that advances time in 1000 ms steps calling `step` and
  returns the first non-`None` action with its time.

```cpp
void test_probe_after_30s_quiet_then_every_30s();  // onJoined(0): Probe at 30000; onProbeDone(31000,false); next Probe at 60000
void test_no_probe_while_traffic_flows();          // onProof every 5000 for 10 min -> only None
void test_rejoin_after_120s_and_two_failures();    // router answered once; failures at 50 s and 90 s after the last proof -> Rejoin at +120000, rejoins() == 1
void test_one_failure_is_not_enough();             // one failure, 10 min -> never Rejoin
void test_idle_display_never_rejoins();            // no failures, probes never answered, 60 min -> never Rejoin
void test_never_answered_router_does_not_count();  // onProbeDone(false) x many, never true -> never Rejoin; probeEverOk() false
void test_outbound_failures_alone_trigger();       // router never answered; two onFailure -> Rejoin at +120000
void test_probe_answers_prevent_rejoin_during_spotify_outage(); // onFailure every 30 s, onProbeDone(true) every 30 s, 30 min -> never Rejoin
void test_waits_grow_2_5_15_and_stay();            // constant failures, onJoined 3 s after each Rejoin:
                                                   // gaps between Rejoins are >= 300000, then >= 900000, >= 900000
void test_wait_returns_to_first_after_30_calm_minutes(); // after two Rejoins, 30 min of onProof every 10 s; then failures -> Rejoin 120 s after the last proof
void test_never_when_blocked_and_clock_restarts(); // trigger met but blocked for 10 min -> None; unblocked -> not before another 120000 and 2 new failures
void test_never_when_not_joined();                 // joined = false for 10 min with failures -> None
void test_probe_skipped_is_not_a_failure();        // Probe, onProbeSkipped -> next Probe after PROBE_GAP_MS; failures unchanged
void test_wake_after_30s_quiet_proof();            // proof at 0, proof at 31000 -> takeWakePoll() true once, then false
void test_no_wake_for_steady_traffic();            // onJoined, take the wake; proofs every 5 s -> never true
void test_wake_on_join();
void test_since_proof();                           // everProof() false at first; after onProof(1000): sinceProofMs(4000) == 3000
void test_rules_hold_across_millis_wrap();         // same as rejoin_after_120s with onJoined at 0xFFFFFFFFu - 60000
// test_poll_policy, added
void test_wake_cuts_backoff_only() {
  TEST_ASSERT_TRUE(wakeCutsWait(1, false));
  TEST_ASSERT_FALSE(wakeCutsWait(0, false));
  TEST_ASSERT_FALSE(wakeCutsWait(3, true));
}
```

- [ ] **Step 2: Run** `pio test -e native -f test_link_watch -f test_poll_policy`. Expected: fails to compile.
- [ ] **Step 3: Implement** `LinkWatch` and `wakeCutsWait` to the rules above.
- [ ] **Step 4: Run** both suites, then `pio test -e native`. All pass.
- [ ] **Step 5: Commit** `feat(fw): proof-of-life, probe and re-join rules`.

### Task 3: The monitor and the JSON shapes (core)

**Files:**
- Create: `firmware/src/core/wifi_monitor.h`, `wifi_monitor.cpp`
- Modify: `firmware/src/core/api_json.h`, `api_json.cpp`
- Test: `firmware/test/test_wifi_monitor/test_main.cpp`; modify `firmware/test/test_api_json/test_main.cpp`

**Interfaces:**
- Consumes: Task 1 (`SignalBand`, `bandFor`, `bandName`, `SignalFilter`, `dropReasonName`, `WifiHistory`),
  Task 2 (`LinkWatch`, `LinkAction`).
- Produces:

```cpp
// core/wifi_monitor.h
struct WifiReadout {
  bool hasRssi = false; int8_t rssi = 0; SignalBand band = SignalBand::None;
  std::string bssid; uint8_t channel = 0;
  uint32_t drops = 0, rejoins = 0; std::string lastDrop;
  bool hasSinceOk = false; uint32_t sinceOkS = 0; bool probeOk = false;
};
class WifiMonitor {            // not thread-safe: the caller holds one lock around every call
 public:
  void onJoined(uint32_t nowMs, const std::string& bssid, uint8_t channel);
  void onDropped(uint32_t nowMs, uint8_t reason);   // every "disconnected" event may be passed in
  void onSample(uint32_t nowMs, int8_t rssi);
  void onOutbound(uint32_t nowMs, bool gotStatus);
  void onServed(uint32_t nowMs);
  void onProbeDone(uint32_t nowMs, bool answered);
  void onProbeSkipped();
  LinkAction step(uint32_t nowMs, bool joined, bool blocked);
  bool takeWakePoll();
  SignalBand band() const;
  WifiReadout readout(uint32_t nowMs) const;
  const WifiHistory& history() const;
};
// core/api_json.h
struct HeapReadout { uint32_t free = 0, largest = 0, minFree = 0; };
struct PollReadout { uint32_t ok = 0, failed = 0, opened = 0, reused = 0; };
// DisplayState gains: WifiReadout wifi; uint32_t uptimeS = 0; std::string lastReset; HeapReadout heap; PollReadout poll;
constexpr int INFO_NO_RSSI = 0;
std::string infoToJson(const std::string& name, bool setUp, int rssi = INFO_NO_RSSI);
std::string wifiHistoryToJson(const WifiHistory& h);
```

Behaviour: `onJoined` marks the station joined, clears the filter, stores address and channel. `onDropped` does
nothing unless joined; it then marks not joined and clears the filter, address and channel; if the previous
`step` returned `Rejoin` and no join has happened since, that is all, otherwise `drops` goes up and `lastDrop`
is `dropReasonName(reason)`. `onSample` feeds the filter and the history. Proof of life (`onOutbound(true)`,
`onServed`, answered probe) marks the history minute ok; `onOutbound(false)` marks it failed; an unanswered
probe marks it failed only if the router has answered before. `step` ticks the history, marks the minute failed
when not joined, and returns the watch's action. `readout`: `rssi` is the filter's median and `band` its band
when there is a sample; `sinceOkS` is whole seconds.

JSON: `stateToJson` appends, after `lastError` and in this order, `"wifi":{"rssi","quality","bssid","channel",
"drops","rejoins","lastDrop","sinceOkS","probeOk"}`, `"uptimeS"`, `"lastReset"`, `"heap":{"free","largest",
"minFree"}`, `"poll":{"ok","failed","opened","reused"}`. `rssi` is `null` and `quality` `""` without a sample;
`sinceOkS` is `null` without a proof of life. `infoToJson` adds `"rssi"` as the last key, and only when `rssi !=
INFO_NO_RSSI`. `wifiHistoryToJson` is built by appending to one `std::string` reserved at 1500 bytes, with no
`JsonDocument` (it runs on the main loop task while a TLS session may be open).

- [ ] **Step 1: Write the failing tests.**

```cpp
// test_wifi_monitor
void test_readout_after_join_and_samples();   // onJoined(0,"aa:bb:cc:dd:ee:ff",6); samples -70,-72,-71 -> rssi -71, band Fair, bssid, channel 6
void test_band_from_first_sample();           // one sample -80 -> band() Weak; none -> None
void test_drop_counted_once_per_loss();       // join; onDropped(200); onDropped(201) x 50 -> drops 1, lastDrop "beacon_timeout"
void test_self_rejoin_is_not_a_drop();        // drive to Rejoin; onDropped(8) -> drops 0, lastDrop "", rejoins 1
void test_drop_after_self_rejoin_completes_counts(); // Rejoin, onDropped(8), onJoined, onDropped(200) -> drops 1
void test_drop_clears_signal();               // hasRssi false, band None, bssid "", channel 0
void test_since_ok_null_until_first_proof();  // hasSinceOk false; onServed(1000); readout(4500).sinceOkS == 3
void test_not_joined_minute_is_recorded();    // step(joined=false) across a minute -> history rssiMin NO_RSSI, ok 0
void test_history_ok_from_served_and_outbound();
void test_unanswered_probe_of_silent_router_leaves_minute_untried(); // ok -1
// test_api_json, added (existing tests must pass unmodified)
void test_state_wifi_block();    // parse the output; re-serialise doc["wifi"]; expect exactly
  // {"rssi":-71,"quality":"fair","bssid":"aa:bb:cc:dd:ee:ff","channel":6,"drops":2,"rejoins":1,"lastDrop":"beacon_timeout","sinceOkS":3,"probeOk":true}
void test_state_wifi_unknowns(); // default readout -> wifi.rssi is null, quality "", sinceOkS is null, lastDrop ""
void test_state_restart_heap_poll(); // uptimeS 11520, lastReset "brownout", heap {41000,30000,21000}, poll {5123,17,5140,0}
void test_info_rssi_is_last_and_optional();
  // infoToJson("AlbumDisplay-4254", true) is unchanged from today;
  // with -71 it is the same string ending ,"rssi":-71}
void test_history_json() {
  // four closed minutes: (-70, ok), (-71, ok), (no sample, failed), (-88, untried)
  TEST_ASSERT_EQUAL_STRING("{\"minutes\":120,\"rssiMin\":[-70,-71,null,-88],\"ok\":[true,true,false,null]}",
                           wifiHistoryToJson(h).c_str());
}
void test_history_json_empty_and_full(); // empty -> {"minutes":120,"rssiMin":[],"ok":[]}; 120 minutes -> length < 1500
```

- [ ] **Step 2: Run** `pio test -e native -f test_wifi_monitor -f test_api_json`. Expected: fails to compile.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** both suites, then `pio test -e native`. All pass.
- [ ] **Step 5: Commit** `feat(fw): Wi-Fi monitor and readout JSON`.

### Task 4: The watcher on the device, and the API (hw)

**Files:**
- Create: `firmware/src/hw/wifi_link.h`, `wifi_link.cpp`, `firmware/src/hw/sys_stats.h`, `sys_stats.cpp`
- Modify: `firmware/src/hw/provisioning.h`, `provisioning.cpp`, `https_transport.cpp`, `web_api.cpp`,
  `firmware/src/main.cpp`, `docs/api.md`

**Interfaces:**
- Consumes: Task 3 (`WifiMonitor`, `WifiReadout`, `HeapReadout`, `PollReadout`, the JSON functions).
- Produces:

```cpp
// hw/wifi_link.h
namespace wifi_link {
void begin();                                          // setup(), before prov::begin()
void loop(uint32_t nowMs, bool joined, bool blocked);  // main loop task, every iteration
void noteOutbound(bool gotStatus);                     // Spotify task
void noteServed();                                     // main loop task
bool takeWakePoll();                                   // Spotify task
SignalBand band();                                     // any task
WifiReadout readout();                                 // any task
int rssiForInfo();                                     // any task: the median, or INFO_NO_RSSI
std::string historyJson();                             // any task
}
// hw/sys_stats.h
namespace sys_stats {
void begin();                                          // setup(): reads the restart reason once
const char* lastResetName();   // power_on | brownout | panic | watchdog | software | other
void noteHeapLow(uint32_t freeBytes);                  // any task
HeapReadout heap();            // 8-bit heap free and largest block now; lowest figure noted since start
void countPoll(bool gotStatus, bool reusedConnection); // Spotify task
PollReadout poll();
}
// hw/provisioning.h
namespace prov { bool rejoin(); }  // leaves the saved network and joins it again; false (and nothing done)
                                   // when the hotspot is up or no network is saved
```

- [ ] **Step 1: `sys_stats`.** Restart reason from `esp_reset_reason()`: `ESP_RST_POWERON` power_on,
  `ESP_RST_BROWNOUT` brownout, `ESP_RST_PANIC` panic, `ESP_RST_INT_WDT`/`TASK_WDT`/`WDT` watchdog, `ESP_RST_SW`
  software, anything else other. Counters and the low-water mark are `std::atomic<uint32_t>`.
  `countPoll(gotStatus, reused)`: `ok` or `failed` by `gotStatus`; `reused` or `opened` by `reused`.
- [ ] **Step 2: `wifi_link`.** One `WifiMonitor` behind one FreeRTOS mutex; every public function takes it
  briefly and builds strings outside it. Rules:
  - The Wi-Fi event callback (`WiFi.onEvent`, for `ARDUINO_EVENT_WIFI_STA_GOT_IP` and
    `ARDUINO_EVENT_WIFI_STA_DISCONNECTED`) and the ping callbacks run on other tasks: they only store into
    atomics. `loop()` drains them, calls the monitor and writes the log lines.
  - `loop()`: on a drained join, read `WiFi.BSSIDstr()` (lower-cased) and `WiFi.channel()`, call `onJoined`, and
    take a first sample at once. While `joined`, every 5000 ms call `onSample(WiFi.RSSI())`, skipping a reading
    of 0. Then `step(nowMs, joined, blocked)`.
  - `Probe`: one round with the framework's ping component (`ping/ping_sock.h`): target `WiFi.gatewayIP()`,
    `count` 3, `interval_ms` 1000, `timeout_ms` 1000, `data_size` 32. `on_ping_success` records the answer and
    calls `esp_ping_stop`; `on_ping_end` records the end and calls `esp_ping_delete_session`. If the gateway
    address is unset or the session cannot be created, call `onProbeSkipped()`. Never more than one session.
  - `Rejoin`: log one line and call `prov::rejoin()`.
  - Log lines, through `DEV_LOGF`, on the main loop task only: `wifi: joined <bssid> ch <n> rssi <n>`,
    `wifi: dropped <reason> (was <bssid> ch <n> rssi <n>)`, `wifi: re-joining (quiet <s> s)`. No network name.
- [ ] **Step 3: `prov::rejoin()`** in `provisioning.cpp`: `WiFi.disconnect(false, false)` (never erase the saved
  network, never turn the radio off) then `WiFi.begin()`. Nothing else in that file changes: `online()` falls
  to false and the existing 5-minute hotspot rule runs on unchanged.
- [ ] **Step 4: Transport hooks** in `https_transport.cpp`, behaviour otherwise unchanged. In `exchange`, once
  the request has run: `wifi_link::noteOutbound(code > 0)` (not when the URL was refused or `begin` failed), and
  `sys_stats::noteHeapLow(minFree)` when the low-water figure was measured. In `HttpsTransport::get` only:
  `sys_stats::countPoll(ex.status != 0, false)`; nothing is counted when the update guard returned early.
- [ ] **Step 5: API** in `web_api.cpp`. `handleInfo` passes `wifi_link::rssiForInfo()`. `handleState` fills
  `ds.wifi`, `ds.uptimeS` (the existing uptime helper), `ds.lastReset`, `ds.heap`, `ds.poll`. New keyed route
  `GET /wifi/history` returning `wifi_link::historyJson()`, refused with 401 exactly as `/state` is. Every
  handler calls `wifi_link::noteServed()` after its reply is sent; put the call in the shared send helpers and
  add it by hand where a handler sends another way (`/cover.raw`, `/update`).
- [ ] **Step 6: `main.cpp`.** `sys_stats::begin()` and `wifi_link::begin()` in `setup()`. In `loop()`, after
  `setup_show_hw::loop(now)` has returned `showOwns`: `wifi_link::loop(now, prov::online(), ota::uploading() ||
  prov::hotspotUp() || showOwns)`. In `tick()`: `sys_stats::noteHeapLow(heap8Free())`.
- [ ] **Step 7: `docs/api.md`.** Add the new `/state` fields with the spec's example and meanings, `rssi` on
  `/info`, and the `GET /wifi/history` row with its example and the meaning of `null` in each array.
- [ ] **Step 8: Verify.** `pio test -e native`: all pass. Device builds for `esp32dev` and `release`: both
  succeed. `git grep -n -i -E "ssid|psk|passw" -- firmware/src/hw/wifi_link.cpp firmware/src/hw/sys_stats.cpp`:
  no matches. Read `wifi_link.cpp` once more and write, in the commit body, one sentence per task (main loop,
  Spotify, Wi-Fi events, ping) saying what it may touch.
- [ ] **Step 9: Commit** `feat(fw): Wi-Fi readout, self-recovery and history over the local API`.

### Task 5: Lighter checks and resuming Spotify (3a, 3b, the wake)

**Files:**
- Modify: `firmware/platformio.ini`, `firmware/src/hw/https_transport.cpp`, `firmware/src/hw/spotify_task.cpp`

**Interfaces:**
- Consumes: `transportLimitMs` (Task 1), `wakeCutsWait` (Task 2), `wifi_link::band()` and
  `wifi_link::takeWakePoll()` (Task 4).
- Produces: nothing new.

- [ ] **Step 1: 3a.** Add `CONFIG_LWIP_TCP_RTO_TIME=1000` to the `custom_sdkconfig` block in `platformio.ini`
  (every environment that inherits the block gets it). This rebuilds the framework libraries (about 15 minutes
  per environment): start the builds in the background.
- [ ] **Step 2: 3b.** In `exchange`, read `const uint32_t limitMs = transportLimitMs(wifi_link::band());` once
  per request and use it wherever `kTimeoutMs` is used (handshake seconds, stream, HTTP, connect and body
  limits). Remove `kTimeoutMs`.
- [ ] **Step 3: The wake.** In `taskMain`, where the task is ready and about to wait out `nextPollAt`: `if
  (wifi_link::takeWakePoll() && wakeCutsWait(gErrors, rateHold)) nextPollAt = now;`. The flag is taken on every
  pass so a stale wake is never kept, and a `Retry-After` hold is never cut.
- [ ] **Step 4: Verify.** `pio test -e native`: all pass. Device builds for `esp32dev` and `release` succeed.
  In WSL, `grep -h LWIP_TCP_RTO_TIME ~/album-display/firmware/sdkconfig.esp32dev
  ~/album-display/firmware/sdkconfig.release` prints `CONFIG_LWIP_TCP_RTO_TIME=1000` twice.
  `git grep -n kTimeoutMs -- firmware/src`: no matches.
- [ ] **Step 5: Commit** `feat(fw): faster TCP re-send, longer limits on a weak link, poll resumes at once`.

### Task 6: Held Spotify connection, switched off (3c)

**Files:**
- Create: `firmware/src/core/http_framing.h`, `http_framing.cpp`
- Modify: `firmware/include/config.h`, `firmware/src/hw/https_transport.h`, `https_transport.cpp`,
  `firmware/src/hw/spotify_task.cpp`, `firmware/src/main.cpp` (only if needed to tell the task the show runs)
- Test: `firmware/test/test_http_framing/test_main.cpp`

**Interfaces:**
- Consumes: `BodySource`, `readBody`, `expectedBodyLength` (`core/http_body.h`); `sys_stats::countPoll` (Task 4).
- Produces:

```cpp
// include/config.h
#ifndef HOLD_SPOTIFY_CONNECTION
#define HOLD_SPOTIFY_CONNECTION 0
#endif
// core/http_framing.h
enum class Framing : uint8_t { None, Length, Chunked, ToClose };
bool transferIsChunked(const std::string& transferEncodingValue);   // token "chunked", any case, last coding
Framing framingFor(int status, int32_t contentLength, bool chunked);
// None: 1xx, 204, 304, or Content-Length 0. Chunked wins over a Content-Length. ToClose: neither given.
class ChunkedSource : public BodySource {    // decodes a chunked body read from inner
 public:
  explicit ChunkedSource(BodySource& inner);
  int read(uint8_t* buf, size_t n) override; // decoded bytes; 0 nothing yet; -1 body ended or inner closed
  uint32_t nowMs() override;
  void idle() override;
  bool complete() const;                     // last chunk, trailers and final CRLF all consumed
  bool malformed() const;
};
// hw/https_transport.h, on HttpsTransport (no-ops when the switch is 0)
void closeHeld();
void closeHeldIfIdle(uint32_t nowMs);
```

- [ ] **Step 1: Write the failing tests** with a scripted `BodySource` fake like the one in
  `firmware/test/test_http_body`, delivering the wire bytes in pieces of 1, 3 and 512 bytes.

```cpp
void test_framing_choice();           // (204,-1,false) None; (304,10,false) None; (200,0,false) None; (200,2600,false) Length;
                                      // (200,2600,true) Chunked; (200,-1,true) Chunked; (200,-1,false) ToClose
void test_transfer_is_chunked();      // "chunked", "Chunked", "gzip, chunked" true; "", "gzip", "chunkedx" false
void test_decodes_two_chunks();       // "5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n" -> "hello world", complete()
void test_chunk_extensions_and_trailers(); // "5;x=1\r\nhello\r\n0\r\nX-T: 1\r\n\r\n" -> "hello", complete()
void test_hex_sizes_any_case();       // "A\r\n0123456789\r\n0\r\n\r\n" and "a\r\n..." -> 10 bytes
void test_split_at_every_byte();      // 1-byte pieces give the same result as one piece
void test_closed_mid_body_is_not_complete(); // inner closes after "5\r\nhel" -> read gives "hel" then -1; !complete()
void test_bad_size_line_is_malformed();      // "zz\r\n" -> -1, malformed()
void test_read_body_through_chunked_source(); // readBody(src, -1, 16384, 10000, out) == Ok, out == "hello world"
void test_over_cap_is_refused();      // a 20000-byte chunk with cap 16384 -> readBody returns TooLarge
```

- [ ] **Step 2: Run** `pio test -e native -f test_http_framing`. Expected: fails to compile.
- [ ] **Step 3: Implement** `http_framing`. Run the suite, then `pio test -e native`. All pass. Commit
  `feat(fw): HTTP body framing for a kept-open connection`.
- [ ] **Step 4: The held connection**, all of it inside `#if HOLD_SPOTIFY_CONNECTION`, so the default build's
  request path is byte-for-byte the code Task 5 left. With the switch on:
  - `get()` uses one kept `NetworkClientSecure` and one kept `HTTPClient` (HTTP/1.1, `setReuse(true)`,
    `Transfer-Encoding` collected beside `Retry-After`), created on first use and owned by the transport. The
    body is read by `framingFor`: `None` nothing; `Length` as today; `Chunked` through `ChunkedSource` and
    `readBody(…, -1, …)`, a transport failure unless `complete()`; `ToClose` as today and then closed.
  - `countPoll(gotStatus, reused)` with `reused` true when the request went out on a connection that was
    already open.
  - A request on a reused connection that fails before any status arrives is repeated once on a new connection;
    the first failure is not reported, not counted and not passed to `wifi_link::noteOutbound`.
  - Closed: at the start of `postForm` and `download`; after any transport failure; by `closeHeld()`; by
    `closeHeldIfIdle(now)` when 10 000 ms have passed since the last `get()`.
  - `spotify_task.cpp` calls `gTransport.closeHeldIfIdle(millis())` on every pass of its loop, and
    `gTransport.closeHeld()` whenever an update is being received, the task is not ready to poll (panel off,
    not linked, offline) or the setup show is running. The task must learn within 1 s that a show has started:
    use an atomic set from the main loop where `setup_show_hw::loop` returns true.
- [ ] **Step 5: Verify.** `pio test -e native`: all pass. Default device builds for `esp32dev` and `release`
  succeed. One more `esp32dev` build with the switch on compiles: `MSYS_NO_PATHCONV=1 wsl -d Debian -- env
  PLATFORMIO_BUILD_FLAGS=-DHOLD_SPOTIFY_CONNECTION=1 bash "/mnt/c/<worktree>/tools/wsl_build.sh" run -e
  esp32dev`; then rebuild `esp32dev` without it so the build folder is left in its default state.
- [ ] **Step 6: Commit** `feat(fw): hold the Spotify connection between polls, switched off`.

### Task 7: App: fields, limits, one re-send, memory keys

**Files:**
- Modify: `android/.../api/ApiModels.kt`, `api/DisplayApi.kt`, `data/DeviceStore.kt`, `data/DisplayRepository.kt`
- Test: modify `api/ApiModelsTest.kt`, `api/DisplayApiTest.kt`, `data/DisplayRepositoryTest.kt`

**Interfaces:**
- Consumes: nothing.
- Produces:

```kotlin
@Serializable data class WifiState(
    val rssi: Int? = null, val quality: String = "", val bssid: String = "", val channel: Int = 0,
    val drops: Int = 0, val rejoins: Int = 0, val lastDrop: String = "", val sinceOkS: Long? = null,
    val probeOk: Boolean = false,
)
@Serializable data class HeapState(val free: Long = 0, val largest: Long = 0, val minFree: Long = 0)
@Serializable data class PollStats(val ok: Long = 0, val failed: Long = 0, val opened: Long = 0, val reused: Long = 0)
@Serializable data class WifiHistory(
    val minutes: Int = 0, val rssiMin: List<Int?> = emptyList(), val ok: List<Boolean?> = emptyList(),
)
// DisplayState gains, last, all defaulted to null:
//   wifi: WifiState?, uptimeS: Long?, lastReset: String?, heap: HeapState?, poll: PollStats?
// Info gains, last: rssi: Int? = null
suspend fun DisplayApi.wifiHistory(): ApiResult<WifiHistory>      // GET /wifi/history, keyed (a member function)
data class SeenSignal(val band: String, val atMs: Long)           // data/DeviceStore.kt
// DeviceStore gains, with defaults so existing fakes still compile:
//   val lastSignal: Flow<SeenSignal?> get() = flowOf(null)
//   suspend fun saveSignal(s: SeenSignal) {}
```

Decisions: limits become connect 8 s, read 10 s, call 20 s. `putSettings`, `power` and `linkSpotify` use a
client with a 10 s call limit and, when the result is `Unreachable`, are sent once more; `unlinkSpotify` and
`reset` are sent once with the 20 s limit; `updateFirmware` is untouched. `wifi/history` has two path segments:
build it with `addPathSegments`, not `addPathSegment`. `DataStoreDeviceStore` stores the signal under two new
keys, `last_band` and `last_band_at`; `clear()` already removes everything. `DisplayRepository.DISCOVERY_MS`
becomes `10000L`; `DisplayFinder.find`'s default stays 5000 (first-time setup is unchanged). Update the comment
on `linkDisplay`: the token may be re-sent once inside the same call and is still never kept after it.

- [ ] **Step 1: Write the failing tests.**

```kotlin
// ApiModelsTest
@Test fun parsesStateWithWifiHealth()   // the spec's wifi, uptimeS, lastReset, heap and poll examples -> equal data objects
@Test fun oldStateParsesWithNullWifi()  // today's state JSON -> wifi, uptimeS, lastReset, heap, poll all null
@Test fun wifiWithNullRssiAndSinceOk()  // {"rssi":null,"quality":"","sinceOkS":null,...} -> rssi null, sinceOkS null
@Test fun parsesInfoWithRssi()          // ...,"rssi":-71} -> Info.rssi == -71; without it -> null
@Test fun parsesHistoryWithNulls()      // the spec's example -> rssiMin [-70,-71,null,-88], ok [true,true,false,null]
// DisplayApiTest
@Test fun wifiHistoryIsKeyedAndParsed() // request path "/wifi/history", X-Device-Key sent, body parsed
@Test fun wifiHistoryMissingIsNotOk()   // 404 -> ApiResult.UnexpectedStatus(404)
@Test fun slowReplyWithinNewLimitIsOk() // headers delayed 6 s -> state() is Ok
@Test fun powerIsSentOnceMoreWhenUnreachable()   // first reply SocketPolicy.DISCONNECT_AFTER_REQUEST, second 204 -> Ok, requestCount 2
@Test fun settingsAndLinkAreSentOnceMore()       // same for putSettings and linkSpotify
@Test fun secondFailureIsUnreachable()           // two disconnects -> Unreachable, requestCount 2
@Test fun resetAndUnlinkAreNeverResent()         // one disconnect each -> Unreachable, requestCount 1 each
@Test fun refusalIsNotResent()                   // 401 on power -> Unauthorized, requestCount 1
// DisplayRepositoryTest
@Test fun lostDisplayIsSearchedFor10s()          // the fake finder records timeoutMs == 10000
```

- [ ] **Step 2: Run** `./gradlew.bat :app:testDebugUnitTest --tests "*ApiModelsTest" --tests "*DisplayApiTest"
  --tests "*DisplayRepositoryTest"`. Expected: compile errors for the missing names.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** the same command (all pass), then `./gradlew.bat :app:testDebugUnitTest` (every existing
  test still passes).
- [ ] **Step 5: Commit** `feat(app): Wi-Fi health fields, longer limits and one re-send of actions`.

### Task 8: App: every new string as a pure function

**Files:**
- Create: `android/.../domain/SignalText.kt`, `domain/HealthLines.kt`
- Test: `domain/SignalTextTest.kt`, `domain/HealthLinesTest.kt`

**Interfaces:**
- Consumes: `DisplayState`, `WifiState`, `HeapState`, `PollStats`, `WifiHistory`, `SeenSignal` (Task 7).
- Produces:

```kotlin
object SignalMessages {
    const val RECONNECTING = "Reconnecting…"
    const val UNREACHABLE = "Can't reach the display"
    const val UNREACHABLE_WEAK = "Can't reach the display. Its Wi-Fi signal was weak when last seen."
    const val WEAK_NOTICE = "The display's Wi-Fi signal is weak. Covers may be slow to change."
    const val WEAK_MEMORY_MS = 24 * 60 * 60 * 1000L
}
fun bandLabel(quality: String): String?   // good, fair, weak, very_weak -> Good, Fair, Weak, Very weak; else null
fun bandBars(quality: String): Int        // 4, 3, 2, 1; 0 for anything else
fun showWeakNotice(quality: String, lastError: String): Boolean
fun unreachableText(last: SeenSignal?, nowMs: Long): String
data class HealthLine(val text: String, val error: Boolean = false)
fun healthLines(s: DisplayState, h: WifiHistory?): List<HealthLine>
```

Rules. `showWeakNotice`: `very_weak`, or `weak` with `lastError` `spotify_unreachable` or
`cover_download_failed`. `unreachableText`: the weak wording only when `last.band` is `weak` or `very_weak` and
`nowMs - last.atMs` is in `0..WEAK_MEMORY_MS`. `healthLines`, in this order, each left out when its data is
missing:

1. `Wi-Fi signal -71 dBm (fair) · channel 6`: needs `wifi.rssi`; quality with `_` shown as a space; the
   channel part is left out when `channel` is 0.
2. `Dropped 2 times since power-on` (`Dropped 1 time since power-on`); left out at 0.
3. `Last 2 hours: weakest -88 dBm · longest gap 6 min, 20 min ago`: needs `h`. Weakest is the lowest non-null
   `rssiMin`. A gap is a run of consecutive `ok == false`; take the longest, the most recent on a tie; "ago" is
   the number of entries after the run, and 0 reads `just now`. Either part is left out when it has no data,
   the line when both have none.
4. `Running for 3 h 12 min · last start: power on`: needs `uptimeS`. Duration: under 60 s `under a minute`;
   under an hour `12 min`; under a day `3 h 12 min`; else `2 d 3 h`. Last start: `power_on` power on;
   `brownout` `power dip, Wi-Fi on reduced power until restarted` (error); `panic` and `watchdog` `crash`
   (error); `software` restart; anything else unknown.
5. `Memory free 41 KB, lowest 21 KB · Spotify checks 5123 ok, 17 failed, 0 reused`: needs `heap` and `poll`;
   KB is bytes divided by 1000, rounded down.

- [ ] **Step 1: Write the failing tests.**

```kotlin
// SignalTextTest
@Test fun bandLabelsAndBars()            // good/Good/4, fair/Fair/3, weak/Weak/2, very_weak/Very weak/1, ""/null/0, "odd"/null/0
@Test fun weakNoticeRule()               // very_weak+"" true; weak+spotify_unreachable true; weak+cover_download_failed true;
                                         // weak+"" false; weak+out_of_memory false; fair+spotify_unreachable false
@Test fun weakWithinADayChangesTheError()// SeenSignal("weak", now - 23 h) -> UNREACHABLE_WEAK; very_weak likewise
@Test fun olderThanADayIsPlain()         // now - 25 h -> UNREACHABLE
@Test fun goodOrUnknownIsPlain()         // SeenSignal("good", now - 1 min) and null -> UNREACHABLE
@Test fun rememberedSignalFromTheFutureIsIgnored() // SeenSignal("weak", now + 1 h) -> UNREACHABLE
// HealthLinesTest
@Test fun allFiveLinesAsInTheSpec() {
    // rssi -71 fair channel 6, drops 2, uptimeS 11520, power_on, heap 41000/30000/21000, poll 5123/17/5140/0;
    // history of 120 with a lowest figure of -88 and ok == false at indexes 94..99
    assertEquals(listOf(
        HealthLine("Wi-Fi signal -71 dBm (fair) · channel 6"),
        HealthLine("Dropped 2 times since power-on"),
        HealthLine("Last 2 hours: weakest -88 dBm · longest gap 6 min, 20 min ago"),
        HealthLine("Running for 3 h 12 min · last start: power on"),
        HealthLine("Memory free 41 KB, lowest 21 KB · Spotify checks 5123 ok, 17 failed, 0 reused"),
    ), healthLines(state, history))
}
@Test fun noDropsLineAtZeroAndSingular() // 0 -> no line starting "Dropped"; 1 -> "Dropped 1 time since power-on"
@Test fun historyWithoutGapOrFigure()    // no false -> "Last 2 hours: weakest -88 dBm"; all rssiMin null with a gap ->
                                         // "Last 2 hours: longest gap 3 min, just now"; neither -> no line; h == null -> no line
@Test fun nullMinutesBreakAGap()         // false,false,null,false -> longest gap 2 min
@Test fun brownoutAndCrashAreErrors()    // "Running for 5 min · last start: power dip, Wi-Fi on reduced power until restarted", error;
                                         // panic and watchdog -> "… · last start: crash", error
@Test fun durations()                    // 59 -> under a minute; 720 -> 12 min; 11520 -> 3 h 12 min; 183600 -> 2 d 3 h
@Test fun veryWeakReadsWithASpace()      // "Wi-Fi signal -90 dBm (very weak) · channel 11"
@Test fun oldFirmwareGivesNoLines()      // DisplayState without the new fields, h null -> emptyList()
```

- [ ] **Step 2: Run** `./gradlew.bat :app:testDebugUnitTest --tests "*SignalTextTest" --tests "*HealthLinesTest"`.
  Expected: compile errors.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** the same command. All pass.
- [ ] **Step 5: Commit** `feat(app): Wi-Fi signal and health wording`.

### Task 9: App: patient Home with the signal pill

**Files:**
- Modify: `android/.../home/HomeViewModel.kt`, `home/HomeScreen.kt`, `nav/AppNav.kt`
- Test: modify `home/HomeViewModelTest.kt`, `home/HomeSnapshotTest.kt`; new PNGs under
  `android/app/src/test/snapshots/images/`

**Interfaces:**
- Consumes: Task 7 (`DisplayState.wifi`, `SeenSignal`, `DeviceStore.lastSignal`, `saveSignal`), Task 8
  (`SignalMessages`, `bandLabel`, `bandBars`, `showWeakNotice`, `unreachableText`).
- Produces:

```kotlin
// HomeUi gains (constructor, copy() and fields() all three):
//   reconnecting: Boolean = false, signal: String = "", weakNotice: Boolean = false,
//   unreachableText: String = SignalMessages.UNREACHABLE
class HomeViewModel(
    apiProvider: suspend () -> HomeApi?, dispatcher: CoroutineDispatcher = Dispatchers.Main.immediate,
    clock: () -> Long = System::currentTimeMillis, updateAvailable: suspend () -> Boolean = { false },
    loadSignal: suspend () -> SeenSignal? = { null }, saveSignal: suspend (SeenSignal) -> Unit = {},
)
constructor(repo: DisplayRepository, store: DeviceStore, updateAvailable: suspend () -> Boolean = { false })
```

Rules:

- **Patience clock.** Started by `start()`, restarted by every successful state read, cancelled by `stop()`.
  When it reaches 20 000 ms (a `delay` on the view model's dispatcher, independent of any call in flight):
  `loading = false`, `unreachable = true`, `reconnecting = false`, `unreachableText = unreachableText(remembered,
  clock())`.
- **A failed state read** while the error is not showing sets `reconnecting = true` and changes nothing else:
  the cover, title, status and `loading` stay. The cached api is dropped as today.
- **A successful read** clears `reconnecting` and `unreachable`, sets `signal` to `wifi.quality` when
  `bandLabel` knows it (else `""`) and `weakNotice = showWeakNotice(signal, lastError)`.
- **Remembering.** `start()` loads the remembered signal in its own coroutine. After a read with a known band,
  `saveSignal(SeenSignal(band, clock()))` runs when the band differs from the last one saved or 600 000 ms have
  passed since that save.
- **At once, as today:** no saved display (`apiProvider()` is null) and a failed power or brightness action
  show the error card immediately, with the same choice of text.
- **Screen.** While `reconnecting`, the status pill reads `SignalMessages.RECONNECTING` with a hollow lamp. The
  signal pill sits after the status pill in the same row: "Wi-Fi", four bars of rising height with `bandBars`
  of them lit, and the band word; absent when `bandLabel(signal)` is null or while reconnecting; one
  content description, `Wi-Fi signal <word>`. The weak notice is a `NoticeCard` in the secondary text colour, no
  action, below the update notice. The error card shows `ui.unreachableText`.

- [ ] **Step 1: Write the failing view-model tests** (virtual time, as the file does now; `FakeApi.stateResult`
  switches between `Ok` and `Unreachable`).

```kotlin
@Test fun failedReadShowsReconnectingNotError() // Ok, then Unreachable, advance 5 s -> reconnecting, !unreachable, cover and status kept
@Test fun errorOnlyAfter20sWithoutARead()       // last Ok at T: at T+19_999 !unreachable; at T+20_000 unreachable, !reconnecting
@Test fun firstLoadSpinsUpTo20s()               // never Ok: loading until 20_000; then !loading, unreachable
@Test fun slowLookupStillErrorsAt20s()          // apiProvider = { delay(60_000); null } -> unreachable at 20_000
@Test fun recoversByItself()                    // after the error, Ok on the next poll -> !unreachable, !reconnecting
@Test fun stopCancelsPatience()                 // stop() at 10 s; advance 60 s -> !unreachable
@Test fun signalShownAndRemembered()            // wifi.quality "weak" -> ui.signal "weak"; one save; none on the next poll;
                                                // again after 600_000 ms; again at once when the band becomes "good"
@Test fun weakNoticeFollowsTheRule()            // weak + spotify_unreachable -> weakNotice; weak + "" -> not
@Test fun errorTextUsesRememberedSignal()       // loadSignal = SeenSignal("very_weak", now - 1 h), never Ok -> UNREACHABLE_WEAK at 20 s
@Test fun oldFirmwareHasNoSignal()              // wifi == null -> signal "", weakNotice false, nothing saved
@Test fun failedPowerShowsErrorAtOnce()         // power() Unreachable -> unreachable without waiting
```

- [ ] **Step 2: Run** `./gradlew.bat :app:testDebugUnitTest --tests "*HomeViewModelTest"`. Expected: compile
  errors, then failures.
- [ ] **Step 3: Implement** the view model and the `AppNav.kt` call (`HomeViewModel(graph.repository,
  graph.store, graph::updateAvailable)`). Run the suite: all pass, including every test that was there before
  (adjust an old test only where it asserted the error after a single failed read, and say so in the commit).
- [ ] **Step 4: Screen and snapshots.** Add to `HomeSnapshotTest`, light and dark each: `signalGood`
  (`on.copy(signal = "good")`), `weakNotice` (`on.copy(signal = "weak", weakNotice = true)`), `reconnecting`
  (`on.copy(reconnecting = true)`), `unreachableWeak` (`HomeUi(loading = false, unreachable = true,
  unreachableText = SignalMessages.UNREACHABLE_WEAK)`). Record them, look at each PNG, then
  `./gradlew.bat :app:verifyPaparazziDebug`: passes, and `git status` shows the eight new PNGs and no modified
  one.
- [ ] **Step 5: Commit** `feat(app): Home waits 20 s, says Reconnecting and shows the Wi-Fi signal`.

### Task 10: App: Settings health lines

**Files:**
- Modify: `android/.../settings/SettingsViewModel.kt`, `settings/SettingsScreen.kt`
- Test: modify `settings/SettingsViewModelTest.kt`, `settings/SettingsSnapshotTest.kt`; new PNGs

**Interfaces:**
- Consumes: `DisplayApi.wifiHistory()` (Task 7), `healthLines`, `HealthLine` (Task 8).
- Produces: `SettingsViewModel.health: StateFlow<List<HealthLine>>`; `SettingsContent` gains
  `health: List<HealthLine>` as its third parameter, after `info`.

Rules: `refresh()`, after a successful state read, fetches the history only when `state.wifi != null`, then
sets `health = healthLines(state, historyOrNull)`. A failed history read leaves the other lines. The lines are
drawn in the first card under "Firmware …", one `Text` each in the firmware line's style, in the error colour
when `error`.

- [ ] **Step 1: Write the failing tests.**

```kotlin
@Test fun healthLinesFromStateAndHistory()          // state with the new fields + history -> health has the five spec lines
@Test fun oldFirmwareShowsNoHealthAndAsksNoHistory()// today's state JSON -> health empty; no request for /wifi/history
@Test fun historyFailureKeepsTheOtherLines()        // history 404 -> four lines, none starting "Last 2 hours"
```

- [ ] **Step 2: Run** `./gradlew.bat :app:testDebugUnitTest --tests "*SettingsViewModelTest"`. Expected: compile
  errors.
- [ ] **Step 3: Implement** the view model and the screen; pass `health` at the `SettingsScreen` call.
- [ ] **Step 4: Snapshots.** Add `healthLight`, `healthDark` (the five spec lines) and `healthBrownoutLight`
  (the brownout line in the error colour). Record, look at each PNG, then `:app:verifyPaparazziDebug`: passes
  with three new PNGs and none modified. Run `./gradlew.bat :app:testDebugUnitTest`: all pass.
- [ ] **Step 5: Commit** `feat(app): Wi-Fi and health lines on Settings`.

### Task 11: Probe tool, acceptance notes, final check

**Files:**
- Modify: `tools/wifi_probe.ps1`
- Create: `docs/acceptance-wifi-resilience.md`

**Interfaces:**
- Consumes: `GET /info` with `rssi` (Task 4).
- Produces: nothing.

- [ ] **Step 1: `tools/wifi_probe.ps1`** (Windows PowerShell 5.1: no `&&`, no ternary). Once per printed line,
  read `http://<display ip>/info` with a 2 s limit and add a `signal` column: `-71 dBm`, or `-` when the reply
  fails or has no `rssi`. The per-label summary gains the typical (median) signal. A failed read must not stop
  or delay the ping loop by more than that 2 s. Update the header comment. Check: `powershell -NoProfile
  -Command "$null = [scriptblock]::Create((Get-Content -Raw tools\wifi_probe.ps1)); 'parsed'"` prints `parsed`,
  and a 10 s run against an address with no display prints lines with `-` in the column and exits cleanly.
- [ ] **Step 2: `docs/acceptance-wifi-resilience.md`**, in the layout of `docs/acceptance-setup-show.md`: how a
  build reaches the sealed display (a signed update through the app, sent while the link is good); where each
  figure is read (the Settings lines, `GET /state`, `GET /wifi/history`, the probe tool); the spec's six checks,
  each with its steps, what to record and an empty result; the 3c measurement with its pass marks (`heap.minFree`
  ≥ 20 KB, `heap.free` ≥ 30 KB, no `out_of_memory`, no failed local request, a successful update) and the
  build flag that turns it on; and a table for the "calls to check" (band edges, 120 s, 2/5/15 min, 20 s).
- [ ] **Step 3: Final check.** `pio test -e native`: all pass. Device builds for `esp32dev` and `release`
  succeed. `./gradlew.bat :app:testDebugUnitTest` and `:app:verifyPaparazziDebug` pass.
  `git status --short` prints nothing; `git log --oneline master..HEAD` lists this plan's commits.
- [ ] **Step 4: Commit** `docs: Wi-Fi resilience acceptance notes and probe tool signal column`.
