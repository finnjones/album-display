# Self-checking display Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The display stays right when the phone goes quiet, says `paused` or repeats old news, because the phone must
earn the right to make it check Spotify less.

**Architecture:** `core/phone_link` gains three standings (trusted, watched, overruled), worked out from Spotify's
answers and the phone's messages. The choice of the next check moves out of `hw/spotify_task.cpp` into a new pure class,
`core/check_planner`, so a native test can replay 2026-12-22's timeline. The app adds two optional message fields and
asks Android to reconnect its listener.

**Tech Stack:** Arduino-ESP32 3.3 (ESP-IDF 5.5), ArduinoJson 7, Unity native tests; Kotlin, OkHttp,
kotlinx.serialization, JUnit, Paparazzi.

**Spec:** `docs/superpowers/specs/2026-12-22-self-checking-display-design.md`

## Global Constraints

- Backup while trusted: 120 000 ms, playing or paused. Full schedule = `PollSchedule` unchanged.
- Patience after a song end: 5 000 ms. Pause check: 5 000 ms. Overruled check: 2 000 ms after the newest message.
  Re-check: 3 000 ms. Hiding the album just left: 45 000 ms. Unchanged: live window 600 000 ms, no-picture check
  4 000 ms, confirming check 20 000 ms.
- Holds, floors, caps, ramp and error backoff apply to every request. Song-end, pause and overruled checks go out only
  while the limits allow extras.
- A new message never resets the verdict. A repeated message (state, album, artist, title and `remote` all equal the
  last message's) renews nothing.
- `POST /nowplaying` gains optional `remote` (bool, absent = false) and `leftMs` (integer, absent = unknown). Old app
  with new display and the reverse both keep working.
- The clean one-frame cover swap and full colour depth stay as they are.
- `secrets.h`, `android/local.properties` and the key folder outside the repo are never opened, printed or searched; an
  exclusion pattern is not a reliable guard. Search firmware code only with `git grep` (tracked files only) or inside
  named subfolders (`firmware/src`, `firmware/test`, `tools`, `android/app/src`).
- Work on branch `claude/self-checking`. Commits end with `Co-Authored-By: Claude Code <noreply@anthropic.com>`.
  Nothing is pushed, merged or released by this plan.

## Review Focus

1. Skipping at random for minutes on the phone while trusted: no 15 s schedule, request count as in release 13.
   (Task 3 `test_skips_while_trusted_cost_what_they_did`.)
2. The contradicted message sent again by the app's follow-up after a network error: the answer is `no`, the old cover
   does not come back. (Task 2 `test_a_contradicted_message_never_gets_its_picture`.)
3. A new song's message built from the old song's position (Android reports metadata first, position later): the end
   must not come out seconds away. (Task 5 `positionFromBeforeTheSongIsIgnored`.)
4. A message delivered late, after its song has ended: `leftMs` is 0, and the display finds out 5 s later. (Task 5
   `aLateSendCountsTheTimeThatPassed`.)
5. Spotify a few seconds behind at a song end: asked again after 3 s and 6 s, not 15 s. (Task 3
   `test_song_end_with_spotify_behind`.)

---

### Task 1: What a message and an answer carry

`firmware/src/hw` does not compile again until Task 4; Tasks 1 to 3 are proved by native tests only.

**Files:**
- Modify: `firmware/src/core/phone_link.h`, `firmware/src/core/phone_link.cpp`, `firmware/src/core/spotify_parse.h`,
  `firmware/src/core/spotify_parse.cpp`
- Test: `firmware/test/test_phone_link/test_main.cpp`, `firmware/test/test_spotify_parse/test_main.cpp`

**Interfaces — Produces:**
- `PhoneMessage` gains `bool remote = false; int64_t leftMs = -1;` (-1: not given).
- `NowPlaying` gains `std::string song;` (the track's or episode's own `name`; `title` stays the album or show).
- `bool PhoneLink::onMessage(int64_t nowMs, const PhoneMessage& m, bool spotifyFree);` (`spotifyFree`: Spotify can be
  asked now; used in Task 2.)
- `static constexpr int64_t PhoneLink::LEFT_HIDE_MS = 45000;`

- [ ] **Step 1: Failing tests**

```cpp
// test_spotify_parse: with fixtures/track_playing.json and episode.json, np.song equals item.name;
// "" for ad.json and for a body without item.
void test_song_name_is_read();

// test_phone_link
void test_parse_remote_and_left() {
  PhoneMessage m;
  TEST_ASSERT_TRUE(parsePhoneMessage(R"({"state":"playing","album":"A","remote":true,"leftMs":90000})", m));
  TEST_ASSERT_TRUE(m.remote);
  TEST_ASSERT_EQUAL_INT64(90000, m.leftMs);
  PhoneMessage old;
  TEST_ASSERT_TRUE(parsePhoneMessage(R"({"state":"playing","album":"A"})", old));
  TEST_ASSERT_FALSE(old.remote);
  TEST_ASSERT_EQUAL_INT64(-1, old.leftMs);
  PhoneMessage odd;  // wrong types and out-of-range times count as not given
  TEST_ASSERT_TRUE(parsePhoneMessage(R"({"state":"playing","remote":"yes","leftMs":-5})", odd));
  TEST_ASSERT_FALSE(odd.remote);
  TEST_ASSERT_EQUAL_INT64(-1, odd.leftMs);
  TEST_ASSERT_TRUE(parsePhoneMessage(R"({"state":"playing","leftMs":86400001})", odd));
  TEST_ASSERT_EQUAL_INT64(-1, odd.leftMs);
}

void test_a_repeated_message_does_not_renew_the_link() {
  PhoneLink l;
  l.onMessage(T0, playing("A"), true);
  TEST_ASSERT_TRUE(l.onMessage(T0 + 400000, playing("A"), true));  // still without a cover: asked for
  TEST_ASSERT_FALSE(l.live(T0 + 600000));
  TEST_ASSERT_FALSE(l.onMessage(T0 + 700000, playing("A"), true));  // and does not start it again
  TEST_ASSERT_FALSE(l.live(T0 + 700000));
  TEST_ASSERT_TRUE(l.onMessage(T0 + 701000, playing("A", "Artist", "Next"), true));
  TEST_ASSERT_TRUE(l.live(T0 + 701000));
}

void test_only_remote_changed_is_a_new_message();  // live window renewed; same album, so no new album check
```

Existing tests: pass `true` as the third argument. Where one relied on an equal message starting or renewing the link
(`test_live_window_lapses_after_10_min`, `test_an_album_whose_original_is_on_the_panel_needs_no_picture`), send a
different title. In `test_a_recheck_that_still_finds_the_album_just_left_is_not_shown` the limits become `T0 + 244999`
(hidden) and `T0 + 245000` (shown).

- [ ] **Step 2:** Run `pio test -e native -f test_phone_link -f test_spotify_parse` from `firmware/`. Expected: does not
  compile, or the new tests fail.
- [ ] **Step 3:** Implement. Equality is on the raw strings. `messages` and `lastS` still count repeated messages.
  `song` is added to the JSON filter, so the parse stays bounded.
- [ ] **Step 4:** Same command. Expected: all pass.
- [ ] **Step 5:** Commit `feat(firmware): phone messages carry remote and time left; repeats renew nothing`.

### Task 2: The three standings

**Files:**
- Modify: `firmware/src/core/phone_link.h`, `firmware/src/core/phone_link.cpp`
- Test: `firmware/test/test_phone_link/test_main.cpp`

**Interfaces — Consumes:** Task 1. **Produces:**

```cpp
enum class Standing : uint8_t { Off, Trusted, Watched, Overruled };
const char* standingName(Standing s);  // "off", "trusted", "watched", "overruled"

struct SpotifyAnswer {  // what the phone link needs of a currently-playing answer
  PlayState state = PlayState::Nothing;
  bool hasCover = false;
  std::string_view album, song;
  int64_t progressMs = -1, durationMs = -1;
};
SpotifyAnswer answerOf(const NowPlaying& np);  // views into np

// PhoneLink, new or changed:
static constexpr uint32_t BACKUP_MS = 120000;  // replaces BACKUP_PLAYING_MS and BACKUP_PAUSED_MS
static constexpr int64_t SONG_END_WAIT_MS = 5000, PAUSE_CHECK_MS = 5000, OVERRULED_CHECK_MS = 2000;
Standing standing(int64_t nowMs) const;
const char* why() const;                    // short reason for the log: "agrees", "another device", "song end missed", ...
uint32_t backupMs(int64_t nowMs) const;     // BACKUP_MS while trusted, else 0
bool matches(const SpotifyAnswer& a) const; // album or song title, normalised; false when not linked. Replaces albumIs
bool lateAnswer(int64_t nowMs, const SpotifyAnswer& a) const;
void spotifyAnswered(int64_t nowMs, const SpotifyAnswer& a, bool shown);  // call before checkDone()
void spotifyFailed();                       // a check got an error or a 429
bool takeMissedEnd(int64_t nowMs);          // true once, when a song end was missed while trusted: check now
void resetTrust();                          // verdict unknown, no missed end, no song end
// PhoneLinkReadout gains: Standing standing; bool remote; uint32_t missedEnds, overruled;
```

Private facts: `verdict_` {Unknown, Agrees, StateDiffers, AlbumDiffers}, `missedEnd_`, `last_` (the last message),
`contradicted_`, `songEndMs_`, `endFromPhone_`.

Rules that names and tests do not settle:
- `lateAnswer` is false while overruled. `spotifyAnswered` works out `lateAnswer` itself: a late answer changes nothing,
  except that when no album check is waiting or under way (the re-check, or a backup) the verdict becomes Unknown.
- `contradicted_` is set, and the cover marked settled so nothing is wanted, only when the verdict becomes AlbumDiffers
  with no check waiting or under way. A new message clears it. The `overruled` count rises only when the verdict was
  not AlbumDiffers before.
- `onMessage` while overruled with a new message: counts as a new album; returns false; check due at
  `now + OVERRULED_CHECK_MS`. With `spotifyFree` false the verdict becomes Unknown first and the message is handled
  as when watched.
- `spotifyFailed` while overruled and not `contradicted_`: verdict Unknown, the cover is open (the next follow-up is
  answered `send`). Otherwise nothing.
- The pause check uses the album check's slot, and only when that slot is empty; a new message for the same album
  empties it again if the check has not gone out.
- `songEndMs_` from an answer: only when the answer agrees, its song title matches the message's, it is playing with
  `0 <= progress <= duration`, and `endFromPhone_` is false.
- `takeMissedEnd` marks the end missed whatever the standing; it returns true only if the standing was trusted.

- [ ] **Step 1: Failing tests** (helper `answer(state, album, song = "Song", progress = -1, duration = -1)`; helper
  `trust(l, t, album)` = message, `pictureTaken`, `checkStarted` when due, agreeing answer, `checkDone`)

```cpp
void test_a_new_link_is_watched_until_spotify_agrees();   // backupMs 0, then Trusted and 120000
void test_the_title_alone_agrees();                        // "Abbey Road (Remastered)" / "Abbey Road", same song: Trusted
void test_skips_keep_trust();                              // five new albums after trust(): Trusted throughout
void test_paused_backup_is_2_min();
void test_another_device_is_watched();                     // remote: true -> Watched; agreeing answers keep it Watched;
                                                           // remote: false and an agreeing answer -> Trusted
void test_missed_song_end() {
  PhoneLink l;
  PhoneMessage m = playing("A", "Artist", "One");
  m.leftMs = 100000;
  trust(l, T0, m);
  TEST_ASSERT_FALSE(l.takeMissedEnd(T0 + 104999));
  TEST_ASSERT_TRUE(l.takeMissedEnd(T0 + 105000));
  TEST_ASSERT_FALSE(l.takeMissedEnd(T0 + 105001));         // once
  TEST_ASSERT_TRUE(l.standing(T0 + 105001) == Standing::Watched);
  l.spotifyAnswered(T0 + 106000, answer(PlayState::Playing, "A", "Two"), true);
  TEST_ASSERT_TRUE(l.standing(T0 + 106000) == Standing::Watched);  // agreeing is not enough: the phone is silent
  l.onMessage(T0 + 107000, playing("A", "Artist", "Two"), true);
  l.spotifyAnswered(T0 + 108000, answer(PlayState::Playing, "A", "Two"), true);
  TEST_ASSERT_TRUE(l.standing(T0 + 108000) == Standing::Trusted);
}
void test_song_end_from_spotify_when_the_phone_gives_none();   // and never over the phone's own
void test_pause_and_the_next_song_clear_the_song_end();
void test_pause_check_after_5_s();                         // due T0+5000; "still playing" -> Watched; play before it: none
void test_pause_with_a_new_album_keeps_the_albums_check();
void test_another_album_overrules_after_the_recheck();     // first answer late, the re-check's stands: Overruled, count 1
void test_while_overruled_spotify_comes_first();           // new album: false, due +2000, moved by the next message;
                                                           // no answer is late; the first agreeing answer: Trusted
void test_a_contradicted_message_never_gets_its_picture(); // repeats after contradiction: false, also after
                                                           // spotifyFailed() and with spotifyFree false
void test_overruled_and_spotify_cannot_be_asked();         // new message, spotifyFree false: true (picture), Watched;
                                                           // spotifyFree true then spotifyFailed(): next repeat is true
void test_a_recheck_that_finds_the_album_left_makes_it_watched();  // hidden, Unknown, not Overruled
void test_nothing_playing_or_no_cover_is_not_agreement();  // from Trusted: Watched
void test_reset_trust();                                   // Trusted -> Watched, song end forgotten
void test_leaving_the_link_is_off();                       // gone, stopped, 10 quiet min: Off, facts cleared
```

Existing tests: replace `albumIs(x)` with `matches(answer(…, x, ""))`, `lateAnswer(t, x)` and `spotifyAnswered(x, shown)`
with their new forms, and `300000` for paused with trust earned first and `120000`.

- [ ] **Step 2:** `pio test -e native -f test_phone_link`. Expected: does not compile, or the new tests fail.
- [ ] **Step 3:** Implement; rewrite the header comment to the three standings.
- [ ] **Step 4:** Same command. Expected: all pass.
- [ ] **Step 5:** Commit `feat(firmware): the phone link earns trust: trusted, watched, overruled`.

### Task 3: The check planner and the replay

**Files:**
- Create: `firmware/src/core/check_planner.h`, `firmware/src/core/check_planner.cpp`,
  `firmware/test/test_check_planner/test_main.cpp`
- Modify: `firmware/src/core/poll_schedule.h`, `firmware/src/core/poll_schedule.cpp`
- Test: also `firmware/test/test_poll_schedule/test_main.cpp`

**Interfaces — Consumes:** Task 2, `PhoneRecheck`, `notBeforeFloor`, `errorBackoffMs`. **Produces:**

```cpp
// PollSchedule: the next check is a song-end check planned by someone else, so its answer starts the 3 s / 6 s steps.
void expectSongEnd(int64_t atMs);

struct LimitNow { uint32_t floorMs = 0; bool extras = true; uint32_t heldMs = 0; };  // from SpotifyLimit
struct CheckDone {
  bool answered = false;                   // a currently-playing answer came
  int64_t startMs = -1, endMs = -1;        // that request
  int64_t lastRequestMs = -1;              // the cycle's last request, recently-played included
  bool shown = false;                      // the answer's cover is on the panel
  uint8_t errors = 0;                      // network failures in a row
};
class CheckPlanner {  // owns PollSchedule, PhoneRecheck, the next time and the backoff flag. Called under StateLock.
 public:
  void restart(int64_t nowMs, PhoneLink& phone, const LimitNow& lim);  // can check again: at once, trust reset
  void notReady();                                                     // forgets a pending re-check
  void cutBackoff(int64_t nowMs, const LimitNow& lim);                 // Wi-Fi is back
  int64_t dueAtMs(int64_t nowMs, PhoneLink& phone, const LimitNow& lim);  // on every pass
  void started(int64_t nowMs, PhoneLink& phone);                       // the check goes out now
  void finished(int64_t nowMs, const CheckDone& c, const NowPlaying& np, PhoneLink& phone, const LimitNow& lim);
  void failed(int64_t nowMs, uint8_t errors, const LimitNow& lim);     // an exception in the cycle
  bool inBackoff() const;
  const char* why() const;   // "phone backup", "song end", "re-check", "follow-up", "rhythm", "backoff",
                             // "phone re-check", "phone missed a song end", "none"
};
```

`finished` and `dueAtMs` take over, unchanged in effect, what `taskMain` does today between `phoneWasLive` and
`MIN_GAP_MS` (order: `spotifyAnswered`, `checkDone`, plan, re-check, floor, minimum gap), plus:
- the backup interval applies only while trusted; otherwise `PollSchedule::plan`;
- `dueAtMs` calls `takeMissedEnd`; on true, with extras allowed and no backoff, the check is due now (never before the
  floor) and `expectSongEnd` is called for that time; without extras, due at the floor;
- leaving Trusted for Watched by a message: due no later than 15 000 ms after the last request (now, if that has
  passed); a live link ending: due now, as today; neither cuts a backoff;
- not answered (errors, or `lim.heldMs > 0`): `spotifyFailed()`;
- the phone's own check pulls the time forward only when `coverMissing()` or extras are allowed, as today.

- [ ] **Step 1: Failing tests.** `test_poll_schedule`: `test_an_expected_song_end_starts_the_recheck_steps` (same song
  answered: next plan 3 000 ms, then 6 000 ms after the answers). `test_check_planner`: a harness with a list of songs
  `{startMs, album, song, lengthMs}`, a `lagMs` for Spotify, phone messages at given times, and a loop in 250 ms steps
  (picture taken 1 s after `send`) that records when the panel's album changes and counts requests.

```cpp
// 2026-12-22, ms after 10:26:26: Rain 0 (183000), Lovely Day / Menagerie 183000 (257000), Poison 440000 (261000).
// The phone sends Rain and Lovely Day normally; then:
void test_replay_phone_goes_quiet();           // with leftMs: Poison shown by 440000 + 6000
void test_replay_quiet_old_app();              // no leftMs: the same limit (the end comes from Spotify's answer)
void test_replay_phone_says_paused();          // paused at 200000: Watched by 206000; Poison by 440000 + 3000
void test_replay_phone_repeats_old_news();     // Lovely Day again every 120000 with pictures offered: Poison by
                                               // 440000 + 6000 and Menagerie never comes back
void test_replay_another_device_phone_silent();// remote: true: Poison by 440000 + 3000; a skip mid-song within 16000
void test_song_end_with_spotify_behind();      // lagMs 9000, phone quiet: third try, Poison by 440000 + 16000
void test_skip_on_the_hub_while_trusted_and_quiet();  // within 121000; the next one within 16000
void test_skips_while_trusted_cost_what_they_did();   // 1 h, a new album every 3 min from the phone: <= 55 requests
                                                      // and never Watched after the first agreement
void test_an_hour_on_another_device();         // 200 s songs: <= 290 requests
void test_a_burst_while_overruled_gets_one_check();   // 6 messages 1 s apart: the regular checks plus at most 2
void test_limits_are_kept();                   // floor 60000, no extras: requests never closer than 60000, in every
                                               // standing and after a missed end; heldMs > 0: none
void test_errors_back_off();                   // 30 s doubling; a missed song end or remote does not cut it;
                                               // cutBackoff does
```

- [ ] **Step 2:** `pio test -e native -f test_check_planner -f test_poll_schedule`. Expected: fails (no such class).
- [ ] **Step 3:** Implement. If a limit in a test cannot be met by the rules, stop and compare with the spec; do not
  loosen the number.
- [ ] **Step 4:** Same command. Expected: all pass.
- [ ] **Step 5:** Commit `feat(firmware): the next check is planned in core, replayed against 22 December`.

### Task 4: The display uses it

**Files:**
- Modify: `firmware/src/hw/spotify_task.cpp`, `firmware/src/hw/web_api.cpp`, `firmware/src/hw/shared_state.h`,
  `firmware/src/core/api_json.cpp`, `docs/api.md`
- Test: `firmware/test/test_api_json/test_main.cpp`

**Interfaces — Consumes:** Tasks 1 to 3. **Produces:** `SharedState::spotifyFree` (bool, written on every pass by the
Spotify task: ready and not in backoff); `/state`: `"phoneLink":{"live":true,"lastS":12,"messages":34,"pictures":1,
"standing":"watched","remote":true,"missedEnds":2,"overruled":1}` in this order.

- [ ] **Step 1: Failing test:** extend the two `phoneLink` assertions in `test_api_json` to the JSON above, and
  `"standing":"off","remote":false,"missedEnds":0,"overruled":0` for the quiet one. Run
  `pio test -e native -f test_api_json`; expected: fails. Implement; expected: passes.
- [ ] **Step 2:** `spotify_task.cpp`: replace the loop's own planning with `CheckPlanner`; keep the last answer as a
  `NowPlaying` in place of `gAnswerAlbum`; `handle()` uses `lateAnswer(now, answerOf(r.np))`. After `finished`, if the
  phone is overruled, or matched with Spotify's cover shown, drop a waiting `phoneJpeg` (freed outside the lock). Keep
  the existing log lines; add `phone: <standing> (<why>)` once per change of standing.
- [ ] **Step 3:** `web_api.cpp`: `onMessage(nowMs64(), msg, gState->spotifyFree)`, and wake the Spotify task when the
  message changed the standing, so a move to another device is acted on at once.
- [ ] **Step 4:** Compile the release build: `MSYS_NO_PATHCONV=1 wsl -d Debian -- bash "<worktree>/tools/wsl_build.sh" run
  -e release`. Expected: SUCCESS; note RAM and flash (before: 18.5 %, 79.3 %).
- [ ] **Step 5:** `docs/api.md`: "Phone link" and the `phoneLink` and "How often it checks" notes describe the standings,
  the two fields, repeated messages, 2-minute paused backup and 45 s.
- [ ] **Step 6:** All native tests: `bash /tmp/fwtests.sh "<worktree>"`. Expected: every group passes, 1 case skipped as
  before. Commit `feat(firmware): the display checks itself while the phone link is live`.

### Task 5: The app says where and how long

**Files:**
- Modify: `android/app/src/main/java/com/albumdisplay/app/api/ApiModels.kt`, and in `…/phonelink/`:
  `PlaybackMapping.kt`, `NowPlayingTracker.kt`, `PhoneLinkSender.kt`, `PhoneLinkService.kt`
- Test: `DisplayApiTest.kt`, `PlaybackMappingTest.kt`, `NowPlayingTrackerTest.kt`, `PhoneLinkSenderTest.kt`

**Interfaces — Produces:**

```kotlin
data class PhoneMessage(val state: String, val album: String, val artist: String, val title: String,
                        val remote: Boolean = false, val leftMs: Long? = null)
data class TrackSnapshot(val state: String, val album: String, val artist: String, val title: String,
                         val remote: Boolean = false)

/** ms until the song ends, or null when it cannot be known. Times are elapsedRealtime. */
fun songLeftMs(state: Int, positionMs: Long, positionAtMs: Long, speed: Float, durationMs: Long,
               songSinceMs: Long?, nowMs: Long): Long?

fun PhoneLinkSender.send(m: PhoneMessage, endsAtMs: Long? = null, cover: () -> ByteArray?)  // member; endsAtMs on [clock]
```

`ApiJson` writes defaults and nulls, so both new `PhoneMessage` fields need `@EncodeDefault(EncodeDefault.Mode.NEVER)`.

`songLeftMs`: null unless `playbackStateName(state) == "playing"` and `durationMs > 0`. The position moves on by
`(nowMs - positionAtMs) * speed` only in `STATE_PLAYING` (speed 0 counts as 1). A `positionAtMs` more than 1 000 ms before
`songSinceMs` belongs to the song before: the position is then `nowMs - songSinceMs`. A negative position gives null.
The result is kept within `0..durationMs`. `songSinceMs` is when the service first saw the current title and album
(null for the first song after it connects). `leftMs` is worked out from `endsAtMs` at each send, never below 0, and
only for `playing`. `remote` = `playbackInfo?.playbackType == PLAYBACK_TYPE_REMOTE`; always false in `gone`. The callback also
takes `onAudioInfoChanged`.

- [ ] **Step 1: Failing tests**

```kotlin
// DisplayApiTest: the existing body stays exactly as it is for defaults (neither field written); with both set it ends
// ,"remote":true,"leftMs":90000}
@Test fun remoteAndTimeLeftAreSentWhenKnown()
// PlaybackMappingTest
@Test fun leftIsLengthMinusTheMovedOnPosition()    // pos 60000 at 1000, speed 1, length 257000, now 11000 -> 187000
@Test fun positionFromBeforeTheSongIsIgnored()     // pos 250000 at 1000, song since 5000, now 5500, length 261000 -> 260500
@Test fun bufferingDoesNotMoveThePosition()
@Test fun unknownLengthPositionOrPausedGiveNull()
@Test fun leftIsNeverBelowZero()
// NowPlayingTrackerTest
@Test fun onlyRemoteChangedIsSent()
// PhoneLinkSenderTest
@Test fun timeLeftIsWorkedOutWhenSent()            // ends at now + 60000, sent at once: leftMs 60000
@Test fun aLateSendCountsTheTimeThatPassed()       // off Wi-Fi first; nowMs + 90000 at the follow-up: leftMs 0
@Test fun pausedCarriesNoTimeLeft()
```

- [ ] **Step 2:** From `android/`: `JAVA_HOME="/c/Program Files/Android/Android Studio/jbr" ./gradlew.bat
  :app:testDebugUnitTest --tests "*phonelink*" --tests "*DisplayApiTest*"`. Expected: does not compile.
- [ ] **Step 3:** Implement. **Step 4:** same command; expected: all pass.
- [ ] **Step 5:** Commit `feat(android): phone messages say another device and time left`.

### Task 6: The app reconnects its listener

**Files:**
- Create: `…/phonelink/ListenerReconnect.kt`, test `ListenerReconnectTest.kt`
- Modify: `PhoneLinkService.kt`, `AlbumApp` (in `AppGraph.kt`), `android/app/src/main/AndroidManifest.xml`

**Interfaces — Produces:**

```kotlin
object ListenerReconnect {
    @Volatile var connected: Boolean                    // set by PhoneLinkService
    fun wanted(switchOn: Boolean, accessGranted: Boolean, connected: Boolean): Boolean  // on && granted && !connected
    suspend fun check(context: Context, store: DeviceStore)  // requestRebind when wanted; never throws
}
class AppUpdatedReceiver : BroadcastReceiver()          // MY_PACKAGE_REPLACED, not exported; check() inside goAsync()
```

- [ ] **Step 1:** Failing test `wantedOnlyWhenOnGrantedAndDisconnected` (all eight combinations). Run with
  `--tests "*ListenerReconnectTest*"`; expected: does not compile.
- [ ] **Step 2:** Implement. `connected` is true in `onListenerConnected`, false in `onListenerDisconnected` and
  `onDestroy`; `onListenerDisconnected` then calls `check` from a scope that outlives the service's own. `AlbumApp`
  calls `check` 10 s after the process starts (Android has normally connected it by then).
- [ ] **Step 3:** Test passes; `:app:assembleDebug` succeeds. Commit `feat(android): ask for the listener back when
  Android drops it`.

### Task 7: Developer settings shows the standing

**Files:** Modify `ApiModels.kt` (`PhoneLinkStats`), `…/domain/HealthLines.kt`; test `HealthLinesTest.kt`

**Interfaces — Produces:** `PhoneLinkStats` gains `standing: String = ""`, `remote: Boolean = false`,
`missedEnds: Long = 0`, `overruled: Long = 0`.

- [ ] **Step 1: Failing tests** for these exact lines:
  - `Phone link live, watched, playing on another device, last message 12 s ago · 34 messages, 1 picture since start · song ends missed 2, overruled 1`
  - `Phone link live, trusted, last message 12 s ago · 34 messages, 1 picture since start` (both counts 0: left out)
  - older firmware (`standing` empty): today's line, unchanged; not live: `Phone link not live · …`, unchanged.
- [ ] **Step 2:** Run `--tests "*HealthLinesTest*"`, see it fail, implement, see it pass.
- [ ] **Step 3:** Commit `feat(android): developer settings show how far the display trusts the phone`.

### Task 8: Acceptance check, record and full runs

**Files:** Modify `docs/acceptance-wifi-resilience.md` (check 11), `docs/superpowers/plans/2026-12-21-phone-link-record.md`
(section "Self-checking display": rulings, parked points), the note at the top of
`docs/superpowers/specs/2026-12-21-phone-link-design.md`

- [ ] **Step 1:** Check 11 step 4 becomes the casting check, with a results table: play on the phone; move to the hub;
  let two songs end; skip from the phone; skip on the hub; pause for a minute; move back to the phone. For each: seconds
  until the cover was right, and the standing shown in Developer settings. Expected: song end 5 to 15 s; skip on the hub
  within about 20 s; "playing on another device" shown (not verified before this check).
- [ ] **Step 2:** All native tests and, from `android/`, `./gradlew.bat --parallel :app:testDebugUnitTest
  :app:verifyPaparazziDebug` with `JAVA_HOME` as above. Expected: all pass, no snapshot changed. Release firmware
  compiled again from the final commit.
- [ ] **Step 3:** Commit `docs: casting check and record for the self-checking display`.

Version numbers, merging to master and releasing are left for the owner's word.
