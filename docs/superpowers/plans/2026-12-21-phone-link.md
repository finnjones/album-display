# Phone link Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The Android app tells the display about Spotify track changes over the home Wi-Fi, so the display checks
Spotify only when the album changes, and sends the album picture itself while the display cannot ask Spotify.

**Architecture:** Firmware: a pure `core/phone_link` state machine (live window, per-message decision, backup
interval, picture matching) shared under `StateLock`; the web task answers `/nowplaying` from it synchronously using a
"Spotify free at" time the Spotify task publishes each pass; the Spotify task runs the checks and shows phone pictures
through the existing decode/show/save path. App: a `NotificationListenerService` follows Spotify's media session,
merges changes, and posts them with the saved device key.

**Tech Stack:** Arduino-ESP32 3.3 (pioarduino, ESP-IDF 5.5), ArduinoJson 7, Unity native tests; Kotlin, Jetpack
Compose, OkHttp, kotlinx.serialization, JUnit, Paparazzi.

**Spec:** `docs/superpowers/specs/2026-12-21-phone-link-design.md`

## Global Constraints

- Spotify package only: `com.spotify.music`. Wi-Fi (unmetered network) only. Phone link off until switched on.
- Live window 10 min after the last `playing`/`paused` message; `stopped`, `gone` or 10 quiet min end it.
- While live: backup check every 120 000 ms while playing, 300 000 ms while paused; no song-end, re-check or
  follow-up checks. Not live: release 10 behaviour unchanged.
- "Spotify can be asked within 5 s" means the earliest allowed check (hold end, error backoff, `notBeforeFloor`) is
  at most 5000 ms away. Otherwise the display asks the phone for the picture (`{"cover":"send"}`).
- Album change is judged against the phone's previous message only, comparing album and artist with case ignored
  and leading, trailing and repeated spaces collapsed.
- Phone picture: baseline JPEG, longer side at most 300 px (never upscaled), quality 92 stepping down by 6 to no
  lower than 74 until it fits 20 480 bytes, then 200 px at 92…74; else nothing. Display: over 20 480 bytes → 413;
  not asked for / album mismatch → 409; largest free 8-bit block < body + 8192 → 503; whole upload over 5000 ms →
  408; width read from the JPEG header (SOF0 only; anything else → 415).
- Phone cover id: `phone:` + 8 lowercase hex digits of FNV-1a 32 of `normAlbum + "\n" + normArtist`.
- Every new route needs `X-Device-Key`. Every Spotify request a phone message causes goes through the limit keeper
  and counts like any other; the phone can never cause a request during a hold.
- The owner will not trade the clean one-frame cover swap or full colour depth for memory.
- Secrets: `secrets.h`, `android/local.properties` and the key folder outside the repo are never opened, printed or
  searched; search firmware code only with `git grep` or inside `firmware/src`, `firmware/test`, `tools`,
  `android/app/src`.
- Commits end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. A burst of phone messages during a hold (skipping through a playlist) must never send a Spotify request; only
   pictures. (Task 1 test `test_no_check_while_spotify_cannot_be_asked`; Task 4 wiring reads `spotifyFreeAtMs`.)
2. A picture arriving for an album the phone has since moved past must be refused, not shown. (Task 1
   `test_picture_for_an_old_album_is_refused`.)
3. Phone sends identical metadata repeatedly (Spotify re-publishes metadata on seek or art load): no checks, no
   messages beyond the first. (Task 1 `test_same_album_twice_is_nothing`; Task 6 `repeatsAreNotSent`.)
4. Phone link lapses mid-song: the display must fall back to release 10's schedule, not stall. (Task 1
   `test_live_window_lapses_after_10_min`; Task 4 schedule branch.)
5. A non-baseline or truncated JPEG from the phone keeps the old cover and replies 415/400, never crashes.
   (Task 2 `test_progressive_and_truncated_are_rejected`.)

---

### Task 1: Phone link state (pure firmware logic)

**Files:**
- Create: `firmware/src/core/phone_link.h`, `firmware/src/core/phone_link.cpp`
- Test: `firmware/test/test_phone_link/test_main.cpp`

**Interfaces:**
- Produces:
  ```cpp
  enum class PhoneState : uint8_t { Playing, Paused, Stopped, Gone };
  struct PhoneMessage { PhoneState state; std::string album, artist, title; };
  bool parsePhoneMessage(std::string_view json, PhoneMessage& out);  // false: bad JSON or unknown state
  std::string normalizeText(std::string_view s);                        // lower-case ASCII, spaces collapsed, trimmed
  std::string phoneCoverId(std::string_view album, std::string_view artist);
  enum class PhoneAction : uint8_t { Nothing, CheckNow, SendPicture };
  struct PhoneLinkReadout { bool live; bool hasLast; uint32_t lastS; uint32_t messages; uint32_t pictures; };
  class PhoneLink {
   public:
    static constexpr int64_t LIVE_MS = 600000;
    static constexpr uint32_t BACKUP_PLAYING_MS = 120000, BACKUP_PAUSED_MS = 300000;
    static constexpr int64_t SOON_MS = 5000;
    // spotifyFreeAtMs: earliest moment a Spotify check may go out (INT64_MAX: not at all).
    PhoneAction onMessage(int64_t nowMs, const PhoneMessage& m, int64_t spotifyFreeAtMs);
    bool live(int64_t nowMs) const;
    uint32_t backupMs(int64_t nowMs) const;  // 0 when not live
    // A picture is acceptable only for the album last answered with SendPicture and still the phone's latest.
    bool pictureWanted(std::string_view album, std::string_view artist) const;
    void pictureTaken();                     // counts it; no more wanted until the next SendPicture
    PhoneLinkReadout readout(int64_t nowMs) const;
  };
  ```

- [ ] **Step 1: Write the failing tests** (times in ms from `T0 = 5000000`):
  - `test_parse_message`: `{"state":"playing","album":"A","artist":"B","title":"C"}` parses; `"state":"loud"` and
    `not json` return false; missing `title` parses as "".
  - `test_normalize_and_id`: `normalizeText("  The  Album ")` == `"the album"`; `phoneCoverId("The Album","X")` ==
    `phoneCoverId("the album ","x")`, starts with `"phone:"`, length 14.
  - `test_first_message_checks_now`: free at T0 → `CheckNow`.
  - `test_same_album_twice_is_nothing`: second message, same album/artist, different title → `Nothing`; with
    `"  a "` vs `"A"` → `Nothing`.
  - `test_new_album_checks_now_when_spotify_free_within_5_s`: free at T0+5000 → `CheckNow`; free at T0+5001 →
    `SendPicture`.
  - `test_no_check_while_spotify_cannot_be_asked`: free = INT64_MAX, ten different albums → all `SendPicture`,
    never `CheckNow`.
  - `test_state_change_alone_is_nothing`: same album playing→paused → `Nothing`, and `backupMs` becomes 300000.
  - `test_live_window_lapses_after_10_min`: playing at T0 → `backupMs(T0+599999)` 120000, `backupMs(T0+600000)` 0,
    `live` false.
  - `test_stopped_and_gone_end_the_link`: after `Stopped` or `Gone` → `live` false at once; a later `Playing` with
    the same album → `CheckNow` (the link restarted, the album is "new" to it).
  - `test_picture_for_an_old_album_is_refused`: SendPicture for A, then message for B (SendPicture) →
    `pictureWanted(A)` false, `pictureWanted(B)` true; after `pictureTaken()` → false; readout pictures 1.
  - `test_readout`: messages counted; `lastS` = whole seconds since last message; `hasLast` false before any.
- [ ] **Step 2: Run** `"$HOME/.platformio/penv/Scripts/pio.exe" test -e native -f test_phone_link` from `firmware/`.
  Expected: build fails (no `core/phone_link.h`).
- [ ] **Step 3: Implement** in `core/phone_link.{h,cpp}`. JSON with ArduinoJson (strings may be absent → "");
  FNV-1a 32 (offset 2166136261, prime 16777619) over the normalised bytes. The phone's last album key is the
  normalised pair; `Stopped`/`Gone` clear it.
- [ ] **Step 4: Run** the suite again. Expected: all pass.
- [ ] **Step 5: Commit** `feat: phone link state — live window, album changes, picture matching`.

### Task 2: JPEG size from its header (pure)

**Files:**
- Modify: `firmware/src/core/image.h`, `firmware/src/core/image.cpp`
- Test: `firmware/test/test_image/test_main.cpp` (existing suite; add cases)

**Interfaces:**
- Produces: `bool jpegBaselineSize(const uint8_t* data, size_t len, uint16_t& w, uint16_t& h);` — walks markers from
  SOI to the first SOF; true only for SOF0 (0xFFC0) with both sides 1…4096.

- [ ] **Step 1: Write the failing tests:** `test_baseline_size_read` (hand-built bytes: SOI, APP0 of length 16,
  SOF0 with height 300 width 300 → true, 300×300); `test_progressive_and_truncated_are_rejected` (SOF2 → false;
  the same bytes cut inside SOF0 → false; no SOI → false; width 0 → false).
- [ ] **Step 2: Run** `pio test -e native -f test_image`. Expected: compile error (undeclared).
- [ ] **Step 3: Implement** `jpegBaselineSize`.
- [ ] **Step 4: Run** again. Expected: pass.
- [ ] **Step 5: Commit** `feat: read a JPEG's size from its header`.

### Task 3: `/state` reports the phone link

**Files:**
- Modify: `firmware/src/core/api_json.h`, `firmware/src/core/api_json.cpp`
- Test: `firmware/test/test_api_json/test_main.cpp`

**Interfaces:**
- Consumes: `PhoneLinkReadout` (Task 1).
- Produces: `DisplayState::phone` (`PhoneLinkReadout`); `stateToJson` writes, after `"spotifyLimit"`:
  `"phoneLink":{"live":bool,"lastS":n|null,"messages":n,"pictures":n}`.

- [ ] **Step 1: Write the failing test** `test_state_phone_link`: readout `{true,true,12,34,1}` →
  `"phoneLink":{"live":true,"lastS":12,"messages":34,"pictures":1}`; `hasLast` false → `"lastS":null`. Extend the
  key-order test with `phoneLink` last.
- [ ] **Step 2–4:** run `-f test_api_json` (fails), implement, run (passes).
- [ ] **Step 5: Commit** `feat: GET /state reports the phone link`.

### Task 4: Display wiring — routes, Spotify task, dev hold switch

**Files:**
- Modify: `firmware/src/hw/shared_state.h`, `firmware/src/hw/web_api.cpp`, `firmware/src/hw/spotify_task.cpp`
- Test: native suites above stay green; both device builds compile without warnings.

**Interfaces:**
- Consumes: Tasks 1–3; release 10's `notBeforeFloor`, `SpotifyLimit`, `PollSchedule`.
- Produces (in `SharedState`, all under `StateLock`): `PhoneLink phone;` `int64_t spotifyFreeAtMs = INT64_MAX;`
  (written by the Spotify task every pass) `bool phoneCheckPending = false;`
  `std::vector<uint8_t> phoneJpeg; std::string phoneJpegId, phoneJpegAlbum;` (one pending picture)
  and, development builds only, `uint32_t devHoldS = 0;`.

- [ ] **Step 1: Shared state** fields above.
- [ ] **Step 2: `POST /nowplaying`** (key; existing `readBody`, 2048-byte limit): parse (400 `invalid body` on
  failure); under lock `a = phone.onMessage(nowMs64, msg, spotifyFreeAtMs)`; `CheckNow` → `phoneCheckPending =
  true` and `wakeWorker`; reply 200 `{"cover":"send"}` for `SendPicture`, else `{"cover":"no"}`. When the panel is
  off (`lastPower.on` false and no setup show) answer `{"cover":"no"}` and do not set `phoneCheckPending`.
- [ ] **Step 3: `POST /nowplaying/cover`** with a raw handler like `/update`: add `X-Album` and `X-Artist` to
  `collectHeaders` (5 keys). At `RAW_START`: authorise; URL-decode headers; check `Content-Length` ≤ 20480 (413),
  `phone.pictureWanted(album, artist)` (409), `heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >= len + 8192`
  (503); then `reserve(len)`. `RAW_WRITE`: append; past 5000 ms since start → drop the buffer, verdict 408.
  Completion handler: `jpegBaselineSize` (415 on false); under lock re-check `pictureWanted`, move the buffer into
  `phoneJpeg`, set `phoneJpegId = phoneCoverId(album, artist)`, `phoneJpegAlbum = album`, call `pictureTaken()`,
  `wakeWorker`; reply 204.
- [ ] **Step 4: Spotify task — publish `spotifyFreeAtMs`** each pass: `INT64_MAX` when not linked, offline or held
  (`holdRemainingMs > 0` → `now + holdRemainingMs`); during an error backoff `nextPollAt`; otherwise
  `notBeforeFloor(now, gLastRequestMs, gLimit.floorMs(now))`.
- [ ] **Step 5: Spotify task — act on the phone:** taking `phoneCheckPending` sets `nextPollAt =
  notBeforeFloor(now, gLastRequestMs, floor)`. Taking a `phoneJpeg` (swap out under lock): refactor the decode →
  resample → `showCover` → save tail of `fetchCover` into `bool showJpeg(std::vector<uint8_t>& jpeg, uint16_t width,
  const std::string& id, const std::string& title, int64_t historyAtMs)` used by both; for a phone picture call it
  with `title = phoneJpegAlbum`, `historyAtMs = 0`, then `gRecency.seenPlaying(wallclock::epochMs(), 0)`. Decode or
  memory failure keeps the old cover and logs it (no error code shown to the owner).
- [ ] **Step 6: Spotify task — schedule while live:** after a cycle, if `backup = phone.backupMs(after)` is non-zero
  and there was no error, `nextPollAt = gLastRequestMs + backup` (then the existing `notBeforeFloor` and
  `MIN_GAP_MS`), why `"phone backup"`; else release 10's branches unchanged. Read `phone` under lock.
- [ ] **Step 7: Dev hold switch** (inside `#ifdef DEV_LOG_KEY` only): `POST /dev/hold` body `{"s":N}` (1…3600) sets
  `devHoldS`; the Spotify task applies it with `gLimit.on429(now, epochS(), false, N)`, saves and logs
  `spotify: dev hold N s`. Absent from release builds (check with `git grep` after the release build).
- [ ] **Step 8: Verify:** full native run (`pio test -e native`, in the background, about 2.5 min) passes; WSL
  builds `release` then `esp32dev` compile with no warnings in `src/`.
- [ ] **Step 9: Commit** `feat: the display takes phone messages and pictures; backup checks while the link is live`.

### Task 5: App — models, API calls, health line

**Files:**
- Modify: `android/app/src/main/java/com/albumdisplay/app/api/ApiModels.kt`, `api/DisplayApi.kt`,
  `domain/HealthLines.kt`
- Test: `android/app/src/test/java/com/albumdisplay/app/api/ApiModelsTest.kt`, `api/DisplayApiTest.kt`,
  `domain/HealthLinesTest.kt`

**Interfaces:**
- Produces:
  ```kotlin
  @Serializable data class PhoneLinkStats(val live: Boolean = false, val lastS: Long? = null,
      val messages: Long = 0, val pictures: Long = 0)            // DisplayState.phoneLink: PhoneLinkStats? = null
  @Serializable data class PhoneMessage(val state: String, val album: String, val artist: String, val title: String)
  suspend fun DisplayApi.nowPlaying(m: PhoneMessage): ApiResult<Boolean>   // true = display wants the picture
  suspend fun DisplayApi.phoneCover(jpeg: ByteArray, album: String, artist: String): ApiResult<Unit>  // 204
  ```
  `phoneCover` sends `X-Album`/`X-Artist` URL-encoded (UTF-8) and `application/octet-stream`; 503 maps to
  `ApiResult.Refused(503, …)` through the existing mapping.
- [ ] **Step 1: Failing tests:** parse `phoneLink` (and its absence → null); MockWebServer: `nowPlaying` posts the
  JSON to `/nowplaying` with the key and maps `{"cover":"send"}` → true, `{"cover":"no"}` → false;
  `phoneCover` sends the headers and body, 204 → Ok, 409 → Refused. HealthLines:
  `"Phone link live, last message 12 s ago · 34 messages, 1 picture since start"`; not live:
  `"Phone link not live · 34 messages, 0 pictures since start"`; `lastS` null and 0 messages → line left out.
- [ ] **Step 2–4:** run `JAVA_HOME="/c/Program Files/Android/Android Studio/jbr" ./gradlew.bat :app:testDebugUnitTest`
  from `android/` (fails), implement, run (passes).
- [ ] **Step 5: Commit** `feat(app): phone link calls and the Developer line`.

### Task 6: App — change tracking and the picture encoder (pure Kotlin)

**Files:**
- Create: `android/app/src/main/java/com/albumdisplay/app/phonelink/NowPlayingTracker.kt`,
  `phonelink/CoverJpeg.kt`
- Test: `android/app/src/test/java/com/albumdisplay/app/phonelink/NowPlayingTrackerTest.kt`, `CoverJpegTest.kt`

**Interfaces:**
- Produces:
  ```kotlin
  data class TrackSnapshot(val state: String, val album: String, val artist: String, val title: String)
  class NowPlayingTracker { fun next(s: TrackSnapshot): PhoneMessage? }   // null when nothing changed
  /** encode(side, quality) returns JPEG bytes at that longer side; picks per the Global Constraints. */
  fun pickCoverJpeg(srcLongSide: Int, encode: (side: Int, quality: Int) -> ByteArray): ByteArray?
  fun encodeCover(bitmap: android.graphics.Bitmap): ByteArray?   // wraps pickCoverJpeg with Bitmap.compress
  ```
- [ ] **Step 1: Failing tests:** `repeatsAreNotSent` (same snapshot twice → second null); title-only change → a
  message; state change → a message; `gone` after `playing` → message with state `gone`.
  `pickCoverJpeg`: src 640 → first call (300, 92); a fake encoder returning 25 000 bytes at 92 and 19 000 at 86
  picks 86; all 300-px tries too big → tries 200 px; all too big → null; src 120 → side 120 (never upscaled).
- [ ] **Step 2–4:** run (fail), implement, run (pass).
- [ ] **Step 5: Commit** `feat(app): track changes and size the phone's cover picture`.

### Task 7: App — the listener service, sender and Settings card

**Files:**
- Create: `android/app/src/main/java/com/albumdisplay/app/phonelink/PhoneLinkService.kt`,
  `phonelink/PhoneLinkSender.kt`, `settings/PhoneLinkCard.kt`
- Modify: `AndroidManifest.xml`, `data/DeviceStore.kt`, `AppGraph.kt`, `settings/SettingsScreen.kt`,
  `settings/SettingsViewModel.kt`
- Test: `settings/SettingsViewModelTest.kt`, `settings/SettingsSnapshotTest.kt` (new snapshots),
  `phonelink/PhoneLinkSenderTest.kt`

**Interfaces:**
- Consumes: Tasks 5–6; `DisplayRepository`, `DisplayFinder`, `DeviceStore.saved`.
- Produces: `DeviceStore.phoneLinkOn: Flow<Boolean>` (default false), `savePhoneLink(on)`,
  `phoneLinkLastSentMs: Flow<Long?>`, `savePhoneLinkSent(ms)`; `PhoneLinkSender.send(m: PhoneMessage,
  cover: () -> ByteArray?)`; Settings card states `Off`, `NeedsAccess`, `Working(lastSentMs)`, plus a
  `batteryOptimised` flag.

- [ ] **Step 1: Sender tests** (fake api, fake clock): sends only when on and on an unmetered network (injected
  predicate); on `true` from `nowPlaying` it encodes and posts the cover; on 503 retries the cover once after
  5000 ms; on Unreachable it asks the finder at most once per 600 000 ms and otherwise drops the message; records
  the last-sent time on success.
- [ ] **Step 2: Implement `PhoneLinkSender`** (uses `apiFactory` with the saved host for each send; the finder path
  updates the saved host like `DisplayRepository.api()`).
- [ ] **Step 3: `PhoneLinkService`** extends `NotificationListenerService`: on `onListenerConnected` registers
  `MediaSessionManager.addOnActiveSessionsChangedListener(listener, ComponentName(this, PhoneLinkService::class.java))`,
  follows the `com.spotify.music` controller, builds `TrackSnapshot` from `MediaMetadata` (ALBUM, ARTIST, TITLE)
  and `PlaybackState` (playing / paused / stopped; controller gone → `gone`), merges changes for 500 ms, then
  `tracker.next` → `sender.send`, cover from `METADATA_KEY_ALBUM_ART` else `METADATA_KEY_ART`. Does nothing while
  `phoneLinkOn` is false. Manifest: the service with
  `android.permission.BIND_NOTIFICATION_LISTENER_SERVICE` and the `NotificationListenerService` intent filter;
  no new runtime permission.
- [ ] **Step 4: Settings card** (Settings screen, above Developer settings): title "Phone link"; switch; text
  "Your phone tells the display when the song changes, so covers change within a couple of seconds and the display
  asks Spotify far less. Needs notification access; nothing leaves your home Wi-Fi."; button "Allow notification
  access" (opens `Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS`) while access is missing; button "Battery:
  set to Unrestricted" (opens the app's battery details) while the app is battery-optimised; status "Working, last
  sent 12 s ago" / "Needs notification access" / "Off". ViewModel tests for each state; Paparazzi snapshots for
  Off, NeedsAccess and Working.
- [ ] **Step 5: Run** the app's unit and screenshot tests
  (`:app:testDebugUnitTest :app:verifyPaparazziDebug`; record new snapshots with `recordPaparazziDebug` first).
  Expected: all pass.
- [ ] **Step 6: Commit** `feat(app): the phone link — listener, sender and Settings card`.

### Task 8: Documentation and acceptance check

**Files:**
- Modify: `docs/api.md`, `docs/acceptance-wifi-resilience.md`

- [ ] **Step 1:** `docs/api.md`: the two routes (bodies, replies, status codes from the Global Constraints), the
  `phoneLink` block, the backup schedule while live; `/dev/hold` under development builds.
- [ ] **Step 2:** Acceptance check 11 "Phone link": switch on and allow access; album change from the phone within
  2 s; skip within the same album causes no Spotify request (`lastHour` unchanged); play on another device with the
  phone as remote (record whether the link goes live); pause 10+ min then play; leave Wi-Fi; a development-build
  `/dev/hold` of 120 s with album changes (phone pictures shown, then Spotify's original after the hold);
  `heap.minFree` before and after the picture uploads. Decisions table rows for the calls in the spec.
- [ ] **Step 3: Commit** `docs: phone link routes and acceptance check 11`.
