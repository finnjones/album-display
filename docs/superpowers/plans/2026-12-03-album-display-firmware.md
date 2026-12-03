# Album Display Firmware Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** ESP32 firmware that keeps a 64×64 HUB75 panel showing the most recently played Spotify album cover, runs a night-off schedule, fails dark, and exposes a local HTTP API for the Android app.

**Architecture:** Pure logic (schedule, power decisions, Spotify parsing and token handling, poll timing, image resampling, settings and API JSON) lives in `firmware/src/core/` with no Arduino includes and is unit-tested on the PC with PlatformIO's `native` environment. Thin hardware adapters in `firmware/src/hw/` (panel, HTTPS, NVS, LittleFS, clock, provisioning, web server, OTA) implement interfaces declared in core. Spotify polling and cover fetching run in their own FreeRTOS task so a slow HTTPS call never blocks the local API or the schedule.

**Tech Stack:** C++17, Arduino core 3.x on the pioarduino PlatformIO platform, ESP32-HUB75-MatrixPanel-DMA, ArduinoJson 7, TJpg_Decoder, built-in `WebServer`, `ESPmDNS`, `WiFiProv` / ESP-IDF `wifi_provisioning`, `ArduinoOTA`, LittleFS, Preferences (NVS). Unity for native tests.

**Spec:** `docs/superpowers/specs/2026-12-03-album-display-software-design.md`. Read it before starting; this plan argues from it.

**Companion plan:** the Android app plan (`docs/superpowers/plans/2026-12-03-album-display-android.md`) consumes the API contract fixed in Task 11 (`docs/api.md`).

## Global Constraints

- Board: classic ESP32 dev board (`board = esp32dev`), 4 MB flash, no PSRAM. Nothing may depend on PSRAM.
- Partitions: `board_build.partitions = min_spiffs.csv`, filesystem LittleFS. Fixed at first USB flash.
- Brightness ceiling: `BRIGHTNESS_CEILING_PCT = 50`, a compile-time constant. API brightness is 0–100 and maps into 0–50% of panel maximum, never above.
- Fail dark: with the schedule enabled, the panel is off unless the clock is NTP-synced and the schedule says on, or a manual "on" is active.
- Schedule defaults: enabled; everyday off 22:30, on 07:00; weekend pair unset. Default brightness 60. Default time zone `UTC0`.
- Manual "on" while the schedule has the panel off lasts 3600 s (by uptime), or until the scheduled on-time if sooner. Manual "off" while the schedule has it on lasts until the next scheduled on-time.
- Night rule: a night belongs to the evening it starts. Friday and Saturday nights use the weekend off time; Saturday and Sunday mornings use the weekend on time; with no weekend pair, everyday applies.
- Spotify: Authorization Code + PKCE, no client secret anywhere. Scopes `user-read-currently-playing user-read-recently-played`. Token endpoint `https://accounts.spotify.com/api/token`.
- A rotated refresh token is written to NVS **before** the new access token is used. No endpoint ever returns the refresh token.
- Polling: 5 s while playing, 30 s while paused or idle, none while the panel is off (one poll on waking), errors 30 s doubling to 300 s, HTTP 429 waits `Retry-After`.
- TLS: verify against the ESP-IDF certificate bundle. Never call `setInsecure()`.
- Hotspot: SSID `AlbumDisplay-XXXX` (last two MAC bytes, uppercase hex), WPA2 password and proof-of-possession code from `secrets.h` (git-ignored). Opens at boot with no saved Wi-Fi, stays open after a failed setup attempt, and reopens after 300 s of failed connection attempts from boot.
- Firmware version string: `0.1.0`. API version: `1`.

## Review Focus

1. **Spotify returns an ad, a local file or `item: null`** → keep the current cover, no crash, no blank panel. Test: Task 5 `test_ad_keeps_cover`, `test_local_file_no_image`.
2. **A slow or hanging Spotify/CDN request** → the app's requests still answer within 500 ms and the schedule still switches the panel. Test: Task 12 on-device check hammering `/state` during a cover fetch.
3. **Power cut while saving the cover** → next boot shows the old cover or none, never garbage. Test: Task 8 `test_cover_blob_rejects_wrong_size` plus write-to-temp-then-rename.
4. **Schedule edges: exactly 22:30 / 07:00, Friday→Saturday night, an off time after midnight** → switches on the stated minute, picks the right pair. Test: Task 3 boundary tests.
5. **App sends bad settings (on before off across noon, brightness 150, garbage TZ)** → 400 with a reason, old settings untouched. Test: Task 4 validation tests.

---

## File structure

```
firmware/
  platformio.ini
  include/config.h              pin map, colour swap, ceilings, versions
  include/secrets.example.h     template; secrets.h is git-ignored
  src/main.cpp                  setup()/loop(): wiring only
  src/core/                     no Arduino includes; native-tested
    brightness.h/.cpp
    schedule.h/.cpp             Schedule types, scheduleSaysOn, nextChange
    power.h/.cpp                PowerController (overrides, fail dark)
    settings.h/.cpp             Settings, JSON in/out, validation
    spotify_parse.h/.cpp        NowPlaying, token response parsing
    spotify_service.h/.cpp      token refresh/rotation, poll, link state
    poll_policy.h/.cpp          next poll delay
    image.h/.cpp                jpegScaleFor, resampleTo64, cover blob
    api_json.h/.cpp             /state, /info JSON; key compare
    ports.h                     HttpTransport, KeyValueStore interfaces
  src/hw/
    panel.h/.cpp                HUB75 init, draw565, setBrightness, blank
    nvs_store.h/.cpp            KeyValueStore on Preferences
    https_transport.h/.cpp      HttpTransport on NetworkClientSecure
    wallclock.h/.cpp            NTP + TZ → ClockState
    shared_state.h              SharedState + mutex (Task 11)
    cover_store.h/.cpp          LittleFS cover save/load
    jpeg.h/.cpp                 TJpg_Decoder → 565 buffer
    provisioning.h/.cpp         SoftAP provisioning, device-key endpoint, fallback
    web_api.h/.cpp              WebServer routes
    ota.h/.cpp                  ArduinoOTA + rollback marking
    spotify_task.h/.cpp         FreeRTOS task: poll, fetch, decode
  test/
    test_brightness/ test_schedule/ test_power/ test_settings/
    test_spotify_parse/ test_spotify_service/ test_poll_policy/
    test_image/ test_api_json/
    fixtures/                   Spotify JSON samples
docs/
  spotify-check.md              Task 0 results
  api.md                        Task 11 contract
tools/
  spotify_pkce_check.py         Task 0 helper
```

---

### Task 0: Day-one Spotify check (spike, stop gate)

**Files:**
- Create: `tools/spotify_pkce_check.py`, `docs/spotify-check.md`, `.gitignore`

**Interfaces:**
- Produces: a written yes/no on whether the spec's Spotify assumptions hold today. Nothing else starts until this says yes.

- [ ] **Step 1: Initialise the repo**

Run in the project root: `git init`, then create `.gitignore` containing `firmware/.pio/`, `firmware/include/secrets.h`, `tools/.spotify_tokens.json`, `android/local.properties`, `android/.gradle/`, `**/build/`.

- [ ] **Step 2: Register the Spotify developer app (owner does this)**

At developer.spotify.com: create an app, tick Web API, add redirect URIs `http://127.0.0.1:8888/callback` and `albumdisplay://spotify-callback`, add the owner's Spotify account to the allow-list. Note the client ID.

- [ ] **Step 3: Write `tools/spotify_pkce_check.py`**

Python 3 standard library only. Usage: `python -I tools/spotify_pkce_check.py <client_id>`. It generates a PKCE verifier/challenge (S256), opens the authorize URL with the two scopes, serves one request on `127.0.0.1:8888/callback`, exchanges the code (no secret), saves tokens to `tools/.spotify_tokens.json`, then: calls `GET /v1/me/player/currently-playing` and prints status, `currently_playing_type`, album/show name and the `images` widths; calls `GET /v1/me/player/recently-played?limit=1` and prints the album name; performs one `grant_type=refresh_token` call with only `client_id` and prints whether a new `refresh_token` came back.

- [ ] **Step 4: Run it with music playing on any device**

Run: `python -I tools/spotify_pkce_check.py <client_id>`
Expected: currently-playing status 200 with an `images` list containing a width-64 entry; recently-played returns an album; refresh returns 200 without a secret.

- [ ] **Step 5: Record results in `docs/spotify-check.md`**

Date, account type used, each call's status, image widths seen, whether refresh rotated the token. If any call failed for a policy reason (account type, user limit, endpoint access), **stop and return to the owner**; do not start Task 1.

- [ ] **Step 6: Commit**

```bash
git add .gitignore tools/spotify_pkce_check.py docs/spotify-check.md
git commit -m "chore: day-one Spotify API check"
```

---

### Task 1: PlatformIO project, native test harness, brightness mapping

**Files:**
- Create: `firmware/platformio.ini`, `firmware/include/config.h`, `firmware/include/secrets.example.h`, `firmware/src/main.cpp`, `firmware/src/core/brightness.h/.cpp`, `firmware/test/test_brightness/test_main.cpp`

**Interfaces:**
- Produces: `uint8_t panelBrightness8(uint8_t pct)` (pct clamped to 0–100, returns the 0–255 value the panel driver gets); `config.h` constants `BRIGHTNESS_CEILING_PCT`, `FIRMWARE_VERSION`, `API_VERSION`, `PANEL_W = 64`, `PANEL_H = 64`.

- [ ] **Step 1: Write `platformio.ini`**

Two environments. `[env:esp32dev]`: pioarduino platform pinned to a specific Arduino-core-3.x release zip (record the exact URL), `board = esp32dev`, `framework = arduino`, `board_build.partitions = min_spiffs.csv`, `board_build.filesystem = littlefs`, `monitor_speed = 115200`, `build_flags = -std=gnu++17`, `lib_deps` = ESP32-HUB75-MatrixPanel-DMA, ArduinoJson 7.x, TJpg_Decoder (pin each to an exact version). `[env:native]`: `platform = native`, `test_framework = unity`, `build_src_filter = +<core/>`, `lib_deps = ArduinoJson 7.x`, `build_flags = -std=gnu++17`.

- [ ] **Step 2: Write the failing test**

```cpp
void test_brightness_never_exceeds_ceiling() {
  TEST_ASSERT_EQUAL_UINT8(127, panelBrightness8(100));  // floor(255*50/100)
  TEST_ASSERT_EQUAL_UINT8(63, panelBrightness8(50));
  TEST_ASSERT_EQUAL_UINT8(0, panelBrightness8(0));
  TEST_ASSERT_EQUAL_UINT8(127, panelBrightness8(250)); // clamped
}
```

- [ ] **Step 3: Run it to see it fail**

Run: `cd firmware && pio test -e native -f test_brightness`
Expected: compile failure, `panelBrightness8` undeclared.

- [ ] **Step 4: Implement `panelBrightness8` in `src/core/brightness.cpp`**

Integer floor: `min(pct,100) * 255 * BRIGHTNESS_CEILING_PCT / 10000`.

- [ ] **Step 5: Run it to see it pass, and build the device target**

Run: `pio test -e native -f test_brightness` → PASS. Run: `pio run -e esp32dev` (with `main.cpp` printing `FIRMWARE_VERSION` on serial) → SUCCESS.

- [ ] **Step 6: Commit**

```bash
git add firmware
git commit -m "feat(fw): project skeleton and brightness ceiling"
```

---

### Task 2: Panel bring-up and memory budget

**Files:**
- Create: `firmware/src/hw/panel.h/.cpp`
- Modify: `firmware/include/config.h` (pin map), `firmware/src/main.cpp`

**Interfaces:**
- Consumes: `panelBrightness8`, `config.h`.
- Produces: `namespace panel { bool begin(); void setBrightnessPct(uint8_t pct); void blank(); void draw565(const uint16_t* px); void showPattern(Pattern p); }` with `enum class Pattern { Placeholder, Setup }`. `draw565` takes 64×64 row-major RGB565 and draws to the back buffer then flips.

- [ ] **Step 1: Put the pin map in `config.h`**

`PIN_R1 … PIN_CLK` from the owner's hardware notes wiring table, plus `PIN_E` (HUB75E). `#define COLOR_SWAP_RB 1`: when set, `panel::begin()` swaps R1↔B1 and R2↔B2 in the pin struct it passes to the driver (no per-pixel work).

- [ ] **Step 2: Implement `panel::begin()`**

`HUB75_I2S_CFG` 64×64, chain 1, `double_buff = true`, library default colour depth, library's default CIE1931 correction left on (that is the "darks not washed out" correction; add no gamma of our own). Brightness starts at 0 (fail dark). After init, log `ESP.getFreeHeap()` and `heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)`.

- [ ] **Step 3: Implement the two patterns**

`Placeholder`: a dim 8×8 checker in two greys. `Setup`: a single dim blue 2-pixel border. Both drawn at whatever brightness is set; callers decide brightness.

- [ ] **Step 4: Check on the device**

Flash with `main.cpp` showing `Placeholder` at 30% for 5 s, then a red/green/blue vertical bar test image, logging heap.
Expected: bars appear red, green, blue left to right (if red and blue are swapped, flip `COLOR_SWAP_RB`); largest free block after panel init ≥ 70 000 bytes. If not, set `PIXEL_COLOR_DEPTH_BITS 6` and recheck; record the chosen depth and heap numbers in a comment in `config.h`.

- [ ] **Step 5: Commit**

```bash
git add firmware
git commit -m "feat(fw): HUB75 panel driver, patterns, heap budget"
```

---

### Task 3: Schedule rules

**Files:**
- Create: `firmware/src/core/schedule.h/.cpp`, `firmware/test/test_schedule/test_main.cpp`

**Interfaces:**
- Produces:
  - `struct TimeOfDay { uint8_t h, m; }` and `uint16_t minutes(TimeOfDay)`.
  - `struct SchedulePair { bool set; TimeOfDay off, on; }`
  - `struct Schedule { bool enabled; SchedulePair everyday, weekend; }` and `Schedule defaultSchedule()` (enabled, everyday 22:30/07:00, weekend unset).
  - `bool pairValid(const SchedulePair&)`: the off-window must sit inside noon-to-noon (see algorithm).
  - `bool scheduleSaysOn(const Schedule&, uint8_t weekday /*0=Sun*/, uint16_t minuteOfDay)`
  - `uint16_t nextChangeMinute(const Schedule&, uint8_t weekday, uint16_t minuteOfDay)`: minute-of-day of the next on↔off switch (for "Off until 07:00").

**Algorithm (the tests determine nothing else):**
```
rel(t) = t >= 720 ? t - 720 : t + 720          // minutes since noon
night  = minuteOfDay >= 720 ? weekday : (weekday + 6) % 7   // evening this night started
offPair = (weekend.set && (night == 5 || night == 6)) ? weekend : everyday   // Fri, Sat nights
onPair  = (weekend.set && ((night+1)%7 == 6 || (night+1)%7 == 0)) ? weekend : everyday // Sat, Sun mornings
off = rel(offPair.off), on = rel(onPair.on)
panel off  ⇔  enabled && off <= rel(minuteOfDay) < on
pairValid  ⇔  rel(off) < rel(on)
```

- [ ] **Step 1: Write the failing tests**

```cpp
// weekday: 0 Sun … 6 Sat; minutes: h*60+m
void test_default_switches_on_the_minute() {
  Schedule s = defaultSchedule();
  TEST_ASSERT_TRUE (scheduleSaysOn(s, 2, 22*60+29));
  TEST_ASSERT_FALSE(scheduleSaysOn(s, 2, 22*60+30));
  TEST_ASSERT_FALSE(scheduleSaysOn(s, 3, 6*60+59));
  TEST_ASSERT_TRUE (scheduleSaysOn(s, 3, 7*60));
}
void test_friday_night_uses_weekend_off_and_saturday_morning_weekend_on() {
  Schedule s = defaultSchedule();
  s.weekend = {true, {23,30}, {9,0}};
  TEST_ASSERT_TRUE (scheduleSaysOn(s, 5, 23*60));      // Fri 23:00: weekend off is 23:30
  TEST_ASSERT_FALSE(scheduleSaysOn(s, 6, 8*60));       // Sat 08:00: weekend on is 09:00
  TEST_ASSERT_FALSE(scheduleSaysOn(s, 0, 23*60));      // Sun night: everyday off 22:30
}
void test_sunday_morning_weekend_monday_morning_everyday() {
  Schedule s = defaultSchedule();
  s.weekend = {true, {23,30}, {9,0}};
  TEST_ASSERT_FALSE(scheduleSaysOn(s, 0, 8*60+30));    // Sun 08:30 still off
  TEST_ASSERT_TRUE (scheduleSaysOn(s, 1, 8*60+30));    // Mon 08:30 on (everyday on 07:00)
}
void test_off_time_after_midnight() {
  Schedule s = defaultSchedule();
  s.everyday = {true, {0,30}, {7,0}};
  TEST_ASSERT_TRUE (scheduleSaysOn(s, 2, 23*60+50));
  TEST_ASSERT_FALSE(scheduleSaysOn(s, 3, 0*60+45));
}
void test_disabled_schedule_always_on() {
  Schedule s = defaultSchedule(); s.enabled = false;
  TEST_ASSERT_TRUE(scheduleSaysOn(s, 3, 3*60));
}
void test_pair_valid_rejects_window_crossing_noon() {
  TEST_ASSERT_TRUE (pairValid({true, {22,30}, {7,0}}));
  TEST_ASSERT_FALSE(pairValid({true, {7,0}, {13,0}}));
  TEST_ASSERT_FALSE(pairValid({true, {22,30}, {22,30}}));
}
void test_next_change() {
  Schedule s = defaultSchedule();
  TEST_ASSERT_EQUAL_UINT16(7*60,     nextChangeMinute(s, 2, 23*60));
  TEST_ASSERT_EQUAL_UINT16(22*60+30, nextChangeMinute(s, 2, 12*60));
}
```

- [ ] **Step 2: Run to see them fail** — `pio test -e native -f test_schedule` → compile failure.

- [ ] **Step 3: Implement the functions in `schedule.cpp`** following the algorithm block.

- [ ] **Step 4: Run to see them pass** — `pio test -e native -f test_schedule` → all PASS.

- [ ] **Step 5: Commit**

```bash
git add firmware/src/core/schedule.* firmware/test/test_schedule
git commit -m "feat(fw): night schedule rules"
```

---

### Task 4: Power decisions and settings

**Files:**
- Create: `firmware/src/core/power.h/.cpp`, `firmware/src/core/settings.h/.cpp`, `firmware/test/test_power/test_main.cpp`, `firmware/test/test_settings/test_main.cpp`

**Interfaces:**
- Consumes: `Schedule`, `scheduleSaysOn`, `pairValid`, `defaultSchedule` (Task 3).
- Produces:
  - `struct ClockState { bool synced; uint8_t weekday; uint16_t minuteOfDay; }`
  - `enum class PowerReason { Schedule, ManualOn, ManualOff, ClockNotSynced, ScheduleDisabled }`
  - `struct PowerDecision { bool on; PowerReason reason; uint32_t manualOnRemainingS; }`
  - `class PowerController { public: void manualOn(uint32_t uptimeS); void manualOff(); void cancelOverride(); PowerDecision tick(const Schedule&, const ClockState&, uint32_t uptimeS); }`
  - `struct Settings { uint8_t brightness; std::string tz; Schedule schedule; }`, `Settings defaultSettings()` (60, `"UTC0"`, `defaultSchedule()`).
  - `bool settingsFromJson(std::string_view json, Settings& out, std::string& error)` (on failure `out` is untouched), `std::string settingsToJson(const Settings&)`. JSON shape as in Task 11's `docs/api.md` `settings` object.

**Power rules:** schedule disabled → on unless `ManualOff` is active; overrides never expire. Schedule enabled: `ManualOn` ends at `start + 3600` or when `scheduleSaysOn` becomes true; `ManualOff` ends the first time `scheduleSaysOn` goes from false to true while synced; with no override, clock not synced → off (`ClockNotSynced`), else follow the schedule. `manualOn()` while the schedule already says on just clears a `ManualOff`.

- [ ] **Step 1: Write the failing power tests**

```cpp
void test_unsynced_clock_is_dark()                    // tick(defaultSchedule, {false,0,0}, 10) → on=false, ClockNotSynced
void test_manual_on_at_night_lasts_one_hour()         // synced Tue 23:00; manualOn(1000); tick at 4599 → on, remaining 1; tick at 4600 → off, Schedule
void test_manual_on_ends_at_scheduled_on_time()       // synced Wed 06:50, manualOn(0); tick at 600 s with clock 07:00 → on, reason Schedule (override gone)
void test_manual_on_works_without_clock()             // unsynced; manualOn(0); tick 10 → on, ManualOn
void test_manual_off_lasts_until_morning()            // synced Tue 20:00 manualOff(); 22:30 → off ManualOff; Wed 07:00 → on Schedule
void test_schedule_disabled_follows_manual_only()     // enabled=false: tick → on ScheduleDisabled; manualOff → off ManualOff, still off 3 days of ticks later
void test_cancel_override_returns_to_schedule()       // synced 23:00 manualOn; cancelOverride; tick → off Schedule
```
Write each as a Unity test with those exact inputs and assertions.

- [ ] **Step 2: Write the failing settings tests**

```cpp
void test_round_trip_defaults()        // settingsFromJson(settingsToJson(defaultSettings())) == defaults, field by field
void test_rejects_brightness_over_100() // {"brightness":150,…} → false, error contains "brightness", out unchanged
void test_rejects_invalid_pair()        // everyday off "07:00" on "13:00" → false, error contains "schedule"
void test_rejects_bad_time_string()     // "25:00", "7:5", "" → false
void test_rejects_bad_tz()              // tz "" or longer than 64 chars or containing a space → false
void test_weekend_null_means_unset()    // "weekend":null → schedule.weekend.set == false
```

- [ ] **Step 3: Run to see them fail** — `pio test -e native -f test_power` and `-f test_settings` → compile failures.

- [ ] **Step 4: Implement `PowerController` and the settings JSON** (ArduinoJson 7; times as `"HH:MM"` strings, 24-hour, two digits each).

- [ ] **Step 5: Run to see them pass** — both suites PASS.

- [ ] **Step 6: Commit**

```bash
git add firmware/src/core/power.* firmware/src/core/settings.* firmware/test/test_power firmware/test/test_settings
git commit -m "feat(fw): power overrides, fail dark, settings JSON"
```

---

### Task 5: Spotify response parsing

**Files:**
- Create: `firmware/src/core/spotify_parse.h/.cpp`, `firmware/test/test_spotify_parse/test_main.cpp`, `firmware/test/fixtures/*.json`

**Interfaces:**
- Produces:
  - `enum class PlayState { Playing, Paused, Nothing }`
  - `struct NowPlaying { PlayState state; bool hasCover; std::string coverId; std::string title; std::string imageUrl; uint16_t imageWidth; }` (`coverId` = album id for tracks, show id for episodes; `title` = album or show name)
  - `NowPlaying parseCurrentlyPlaying(int httpStatus, std::string_view body)`
  - `NowPlaying parseRecentlyPlayed(std::string_view body)` (state `Paused`)
  - `struct TokenResult { enum Kind { Ok, InvalidGrant, Retry } kind; std::string accessToken; uint32_t expiresInS; std::string newRefreshToken; }`
  - `TokenResult parseTokenResponse(int httpStatus, std::string_view body)`

**Image pick:** the entry with `width == 64`; else the smallest width; `imageWidth` set from it.

- [ ] **Step 1: Save fixtures** from Task 0's real output (trimmed): `track_playing.json`, `track_paused.json`, `episode.json`, `ad.json` (`currently_playing_type: "ad"`, `item: null`), `local_file.json` (`item.is_local: true`, empty images), `no_64_image.json` (widths 640, 300 only), `recently_played.json`, `token_ok.json`, `token_rotated.json`, `token_invalid_grant.json` (`{"error":"invalid_grant"}`, status 400).

- [ ] **Step 2: Write the failing tests**

```cpp
void test_track_playing_picks_64()      // state Playing, hasCover, coverId = album id, imageWidth 64
void test_paused_track()                 // is_playing false → Paused, cover still read
void test_episode_uses_show()            // coverId = show id, title = show name
void test_204_is_nothing()               // parseCurrentlyPlaying(204, "") → Nothing, hasCover false
void test_ad_keeps_cover()               // ad.json → hasCover false (caller keeps current cover)
void test_local_file_no_image()          // hasCover false
void test_falls_back_to_smallest()       // no_64_image.json → imageWidth 300
void test_garbage_body_is_nothing()      // parseCurrentlyPlaying(200, "{oops") → Nothing, hasCover false
void test_recently_played()              // Paused, album id from items[0].track.album
void test_token_ok_and_rotation()        // token_ok: Ok, expiresInS 3600, newRefreshToken empty; token_rotated: newRefreshToken set
void test_token_invalid_grant()          // InvalidGrant
void test_token_5xx_is_retry()           // parseTokenResponse(503, "") → Retry
```

- [ ] **Step 3: Run to see them fail** → compile failure.
- [ ] **Step 4: Implement** with ArduinoJson filters so only needed fields are kept (keeps RAM low on device).
- [ ] **Step 5: Run to see them pass** → all PASS.
- [ ] **Step 6: Commit** — `git commit -m "feat(fw): Spotify response parsing"` with the new files.

---

### Task 6: Spotify service and poll timing

**Files:**
- Create: `firmware/src/core/ports.h`, `firmware/src/core/spotify_service.h/.cpp`, `firmware/src/core/poll_policy.h/.cpp`, `firmware/test/test_spotify_service/test_main.cpp`, `firmware/test/test_poll_policy/test_main.cpp`

**Interfaces:**
- Consumes: Task 5 parsers.
- Produces:
  - `ports.h`: `struct HttpResponse { int status; std::string body; uint32_t retryAfterS; };` `class HttpTransport { public: virtual HttpResponse get(const std::string& url, const std::string& bearer) = 0; virtual HttpResponse postForm(const std::string& url, const std::string& form) = 0; virtual bool download(const std::string& url, std::vector<uint8_t>& out, size_t maxBytes) = 0; virtual ~HttpTransport() = default; };` `class KeyValueStore { public: virtual bool getString(const char* key, std::string& out) = 0; virtual bool putString(const char* key, const std::string& v) = 0; virtual bool remove(const char* key) = 0; virtual ~KeyValueStore() = default; };`
  - `enum class LinkStatus { NotLinked, Linked, NeedsRelink }`
  - `struct PollResult { NowPlaying np; LinkStatus link; bool rateLimited; uint32_t retryAfterS; bool networkError; }`
  - `class SpotifyService { public: SpotifyService(HttpTransport&, KeyValueStore&); LinkStatus status() const; void link(const std::string& clientId, const std::string& refreshToken); void unlink(); PollResult pollNowPlaying(uint32_t nowMs); PollResult pollRecentlyPlayed(uint32_t nowMs); }` NVS keys `sp_client`, `sp_refresh`.
  - `struct PollInputs { bool panelOn; PlayState lastState; uint8_t consecutiveErrors; uint32_t retryAfterS; }`, `constexpr uint32_t NO_POLL = UINT32_MAX;`, `uint32_t nextPollDelayMs(const PollInputs&)`.

**Service rules:** refresh when there is no access token or it expires within 60 s. A `401` on a poll triggers one refresh and one retry. On refresh: if `newRefreshToken` is non-empty, `putString("sp_refresh", …)` must succeed before the new access token is stored; if it fails, discard the new access token and return `networkError`. `InvalidGrant` → `NeedsRelink` (persisted as key `sp_state = "relink"`), no further calls until `link()`.

**Poll precedence:** panel off → `NO_POLL`; `retryAfterS > 0` → `retryAfterS*1000`; errors n>0 → `min(30000 << (n-1), 300000)`; `Playing` → 5000; else 30000.

- [ ] **Step 1: Write the failing tests** with a `FakeHttp` (queue of scripted responses, records URLs and forms) and `FakeStore` (map; can be told to fail `putString` and records call order):

```cpp
void test_first_poll_refreshes_then_gets()          // urls: [token, currently-playing]; form has grant_type=refresh_token&refresh_token=R&client_id=C and no client_secret
void test_rotated_refresh_saved_before_use()        // token_rotated → store holds new token; store write recorded before the GET
void test_rotation_save_failure_drops_access()      // store putString fails → networkError, no GET made
void test_401_refreshes_once_and_retries()          // [GET 401, token ok, GET 200] → Playing; a second 401 → networkError, no third refresh
void test_invalid_grant_needs_relink_and_stops()    // → NeedsRelink; next poll makes zero HTTP calls
void test_429_reports_retry_after()                 // GET 429 retryAfterS 17 → rateLimited, 17
void test_unlink_clears_store()                     // after unlink: status NotLinked, sp_refresh absent
void test_poll_delays()                             // off→NO_POLL; 429 17→17000; errors 1,2,5→30000,60000,300000; Playing→5000; Paused→30000
```

- [ ] **Step 2: Run to see them fail** → compile failure.
- [ ] **Step 3: Implement** `SpotifyService` and `nextPollDelayMs`.
- [ ] **Step 4: Run to see them pass** → all PASS.
- [ ] **Step 5: Commit** — `git commit -m "feat(fw): Spotify token rotation, polling, poll timing"`.

---

### Task 7: Device adapters: NVS store, HTTPS transport, clock

**Files:**
- Create: `firmware/src/hw/nvs_store.h/.cpp`, `firmware/src/hw/https_transport.h/.cpp`, `firmware/src/hw/wallclock.h/.cpp`
- Modify: `firmware/src/main.cpp` (temporary smoke test, removed in Task 12)

**Interfaces:**
- Consumes: `HttpTransport`, `KeyValueStore`, `ClockState`.
- Produces: `class NvsStore : public KeyValueStore` (Preferences namespace given in constructor); `class HttpsTransport : public HttpTransport` (one `NetworkClientSecure` at a time, CA bundle, 10 s timeout, reads `Retry-After`, `download` aborts and returns false past `maxBytes`); `namespace wallclock { void begin(const std::string& tz); void setTz(const std::string& tz); ClockState now(); }` (not `clock`, which clashes with C's `clock()`) (`configTzTime` with `pool.ntp.org`, `time.google.com`; synced once `time()` is past 2024-01-01).

- [ ] **Step 1: Implement the three adapters.**
- [ ] **Step 2: Smoke test on the device** with temporary Wi-Fi credentials from `secrets.h` (`DEV_WIFI_SSID`, `DEV_WIFI_PASS`) and the refresh token from Task 0 put into NVS once by a temporary call to `SpotifyService::link`.
Run: `pio run -e esp32dev -t upload -t monitor`
Expected on serial: clock synced within 30 s with correct local time for `tz`; `pollNowPlaying` prints `Playing` and the album name; a 64×64 image downloads in under 8 KB; free heap after the TLS calls returns to within 2 KB of its pre-call value (no leak across 20 polls).
- [ ] **Step 3: Commit** — `git commit -m "feat(fw): NVS, HTTPS with CA bundle, NTP clock adapters"`.

---

### Task 8: Cover image pipeline

**Files:**
- Create: `firmware/src/core/image.h/.cpp`, `firmware/test/test_image/test_main.cpp`, `firmware/src/hw/jpeg.h/.cpp`, `firmware/src/hw/cover_store.h/.cpp`

**Interfaces:**
- Produces:
  - `uint8_t jpegScaleFor(uint16_t srcWidth)`: the largest of 1, 2, 4, 8 with `srcWidth / scale >= 64`; 1 when `srcWidth < 128`.
  - `void resampleTo64(const uint16_t* src565, uint16_t w, uint16_t h, uint16_t* out565 /*4096*/)`: area-average in 8-bit RGB, centre-crop to square first when `w != h`; nearest-neighbour when upscaling.
  - `constexpr size_t COVER_BLOB_BYTES = 64 + 8192;` `bool packCover(const std::string& coverId, const uint16_t* px, std::vector<uint8_t>& blob)`; `bool unpackCover(const std::vector<uint8_t>& blob, std::string& coverId, uint16_t* px)` (first 64 bytes = NUL-padded id; rejects any other size).
  - `namespace jpeg { bool decode(const std::vector<uint8_t>& data, uint8_t scale, std::vector<uint16_t>& out565, uint16_t& w, uint16_t& h); }`
  - `namespace cover_store { bool save(const std::vector<uint8_t>& blob); bool load(std::vector<uint8_t>& blob); }` writes `/cover.tmp` then renames to `/cover.bin`.

- [ ] **Step 1: Write the failing tests**

```cpp
void test_scale_choice()           // 64→1, 100→1, 300→4, 640→8
void test_resample_identity()      // 64×64 gradient in → identical out
void test_resample_average()       // 128×128 of alternating 0x0000/0xFFFF pixels → every out pixel mid-grey (each channel within ±1 of half)
void test_resample_crops_to_square() // 96×64 with a red 16-px band each side → out has no red
void test_cover_blob_round_trip()  // id "4aawyAB9vmqN3uQ7FjRGTy" + pattern → same back
void test_cover_blob_rejects_wrong_size() // blob of 8000 bytes → unpackCover false
```

- [ ] **Step 2: Run to see them fail** → compile failure.
- [ ] **Step 3: Implement core image functions**; then `jpeg::decode` (TJpg_Decoder with `setSwapBytes(false)`, scale passed through, output written into `out565`) and `cover_store`.
- [ ] **Step 4: Run native tests to see them pass** → PASS.
- [ ] **Step 5: Check on the device**: fetch the current album's 64 px cover, decode, `panel::draw565`, at 30% brightness. Then force the 300 px image path. Expected: the cover is recognisable in both, colours match the phone's Spotify screen (no red/blue swap), and a progressive JPEG (feed one from a test URL) returns false without crashing.
- [ ] **Step 6: Commit** — `git commit -m "feat(fw): cover decode, resample and storage"`.

---

### Task 9: Provisioning, hotspot fallback, device key, mDNS

**Files:**
- Create: `firmware/src/hw/provisioning.h/.cpp`

**Interfaces:**
- Consumes: `NvsStore`.
- Produces: `namespace prov { void begin(); void loop(uint32_t nowMs); bool online(); bool hotspotUp(); const std::string& deviceKey(); const std::string& deviceName(); void factoryReset(); }`
  - `deviceName()` = `AlbumDisplay-XXXX`; `deviceKey()` = 32 random bytes from `esp_fill_random` as 64 lowercase hex, created on first boot, NVS key `dev_key`.

**Behaviour:**
- No saved credentials → start provisioning: transport SoftAP, `WIFI_PROV_SECURITY_1` with PoP `PROV_POP` from `secrets.h`, service name `deviceName()`, service key `PROV_AP_PASS`. Register a custom endpoint `device-key` that answers the device key, only over the secured session.
- On `WIFI_PROV_CRED_FAIL` call `wifi_prov_mgr_reset_sm_state_on_failure()` so the app can resend; the hotspot stays up.
- On `WIFI_PROV_END` stop the hotspot, start mDNS: hostname `albumdisplay`, service `_albumdisplay._tcp` port 80, TXT `name=<deviceName>`, `api=1`.
- Saved credentials → STA connect. If not connected 300 000 ms after boot, start provisioning as above while retrying the saved network every 60 s; whichever connects first stops the other.
- `factoryReset()`: erase Wi-Fi credentials, `dev_key`, `sp_*` keys and settings, delete `/cover.bin`, restart.

- [ ] **Step 1: Implement `prov`.**
- [ ] **Step 2: On-device checks** using Espressif's "ESP SoftAP Prov" Android app (until our app exists), PoP and hotspot password from `secrets.h`:
  1. Fresh device: SSID `AlbumDisplay-XXXX` appears; provisioning with the right password → device online, hotspot gone, `ping albumdisplay.local` answers.
  2. Wrong Wi-Fi password → the app reports failure, the hotspot stays up, a retry with the right password succeeds without a restart.
  3. Change the router password (or power off the router): after 5 minutes the hotspot appears; restoring the router before re-provisioning reconnects and the hotspot closes.
  4. Power-cycle the board and router together: the device reconnects without opening the hotspot if the router is back within 5 minutes.
  5. Serial (dev build only, `#ifdef DEV_LOG_KEY`) prints the device key once; it is the same after a reboot.
- [ ] **Step 3: Commit** — `git commit -m "feat(fw): SoftAP provisioning, hotspot fallback, device key, mDNS"`.

---

### Task 10: Firmware updates over Wi-Fi with rollback

**Files:**
- Create: `firmware/src/hw/ota.h/.cpp`
- Modify: `firmware/platformio.ini` (an `esp32dev_ota` env)

**Interfaces:**
- Produces: `namespace ota { void begin(); void loop(); void markGoodIfReady(bool online); }`

**Behaviour:** `ArduinoOTA` with hostname `albumdisplay` and password `OTA_PASS` from `secrets.h`. Rollback is enabled in the bootloader config (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`); a new image calls `esp_ota_mark_app_valid_cancel_rollback()` only after `prov::online()` is true and `ArduinoOTA.begin()` has run. If the image is still pending verification 120 s after boot without being online, call `esp_ota_mark_app_invalid_rollback_and_reboot()`. `esp32dev_ota` env: `upload_protocol = espota`, `upload_port = albumdisplay.local`, `upload_flags = --auth=${sysenv.ALBUM_OTA_PASS}`.

- [ ] **Step 1: Implement `ota`.**
- [ ] **Step 2: On-device checks:** (a) `pio run -e esp32dev_ota -t upload` with a version bump to `0.1.1` → `/info` reports `0.1.1`. (b) Upload a build with `-DOTA_TEST_NO_WIFI` (skips Wi-Fi start) → device reboots back into `0.1.1` within about 2 minutes.
- [ ] **Step 3: Commit** — `git commit -m "feat(fw): OTA updates with automatic rollback"`.

---

### Task 11: Local HTTP API and its contract

**Files:**
- Create: `docs/api.md`, `firmware/src/core/api_json.h/.cpp`, `firmware/test/test_api_json/test_main.cpp`, `firmware/src/hw/shared_state.h`, `firmware/src/hw/web_api.h/.cpp`

**Interfaces:**
- Consumes: `Settings` JSON (Task 4), `PowerDecision`, `LinkStatus`, `prov::deviceKey()`.
- Produces:
  - `bool keyMatches(std::string_view given, std::string_view expected)` (constant-time over `expected.size()`, false on length mismatch).
  - `struct DisplayState { PowerDecision power; int16_t nextChangeMinute /*-1 if none*/; uint8_t brightness; bool hasCover; std::string coverId, title; LinkStatus link; bool clockSynced; std::string lastError; }`
  - `std::string stateToJson(const DisplayState&)`, `std::string infoToJson(const std::string& name, bool setUp)`
  - `shared_state.h`: `struct SharedState { SemaphoreHandle_t mutex; Settings settings; PowerController power; PowerDecision lastPower; bool hasCover; std::string coverId, title; uint16_t cover565[4096]; LinkStatus link; std::string lastError; bool coverDirty; SpotifyService* spotify; };` Every read or write outside `setup()` holds `mutex`.
  - `namespace web_api { void begin(SharedState&); void loop(); }`: routes below.

**Contract (write it into `docs/api.md` exactly):** base `http://albumdisplay.local` (or the mDNS-resolved IP), port 80, JSON UTF-8. Every route except `/info` needs header `X-Device-Key: <64 hex>`; otherwise `401 {"error":"unauthorized"}`. Bad input → `400 {"error":"<reason>"}`.

| Method + path | Request | Response |
| --- | --- | --- |
| `GET /info` | – | `200 {"name":"AlbumDisplay-3F2A","firmware":"0.1.0","api":1,"setUp":true}` |
| `GET /state` | – | `200 {"power":{"on":false,"reason":"schedule","manualOnRemainingS":0,"nextChange":"07:00"},"brightness":60,"cover":{"id":"…","title":"…"},"spotify":"linked","clockSynced":true,"lastError":""}`. `reason` ∈ `schedule, manual_on, manual_off, clock_not_synced, schedule_disabled`; `nextChange` `"HH:MM"` or `null`; `cover` `null` when none; `spotify` ∈ `not_linked, linked, needs_relink` |
| `GET /cover.raw` | – | `200` `application/octet-stream`, 8192 bytes, 64×64 RGB565 little-endian, row-major from top-left; `404` when none |
| `GET /settings` | – | `200 {"brightness":60,"tz":"AEST-10AEDT,M10.1.0,M4.1.0/3","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null}}` |
| `PUT /settings` | same shape, all fields required | `204`; `400` leaves settings unchanged |
| `POST /power` | `{"mode":"on"}` / `"off"` / `"auto"` (cancel override) | `204` |
| `POST /spotify` | `{"clientId":"…","refreshToken":"…"}` | `204` |
| `DELETE /spotify` | – | `204` |
| `POST /reset` | – | `202`, then factory reset and reboot into setup |

- [ ] **Step 1: Write the failing tests**

```cpp
void test_key_matches()              // equal → true; one char off → false; shorter → false; empty given → false
void test_state_json_night()         // off, Schedule, nextChange 420 → "reason":"schedule","nextChange":"07:00"
void test_state_json_no_cover()      // hasCover false → "cover":null
void test_state_json_manual_on()     // ManualOn, remaining 1800 → "manual_on", 1800
void test_state_json_escapes_title() // title with quote and backslash round-trips through a JSON parser
void test_info_json()                // contains "firmware":"0.1.0","api":1
```

- [ ] **Step 2: Run to see them fail**, then **implement** `api_json`, then **run to see them pass**.
- [ ] **Step 3: Implement `web_api`** with the built-in `WebServer`; `PUT /settings` applies via `settingsFromJson`, persists to NVS key `settings`, and calls `wallclock::setTz` when `tz` changes. `POST /power` calls `power.manualOn(uptimeS)`, `manualOff()` or `cancelOverride()`. `/spotify` calls `SpotifyService::link`/`unlink` through the shared state. No handler ever writes `sp_refresh` into a response.
- [ ] **Step 4: On-device checks with curl** (key from the dev serial log): `/info` without key → 200; `/state` without key → 401; `PUT /settings` with brightness 150 → 400 and `GET /settings` unchanged; `POST /power {"mode":"on"}` at night → panel lights, `/state` shows `manual_on` and a remaining time; `GET /cover.raw | wc -c` → 8192.
- [ ] **Step 5: Commit** — `git commit -m "feat(fw): local HTTP API and contract doc"`.

---

### Task 12: Main loop integration

**Files:**
- Create: `firmware/src/hw/spotify_task.h/.cpp`
- Modify: `firmware/src/main.cpp`

**Interfaces:**
- Consumes: everything above.
- Consumes: `SharedState` (Task 11).
- Produces: `spotify_task::start(SharedState&)`.

**Wiring:**
- `setup()`: panel begin (brightness 0), load settings (defaults if absent), load cover blob into `SharedState` if valid, `prov::begin()`, `wallclock::begin(settings.tz)`, `web_api::begin`, `ota::begin`, start the Spotify task pinned to core 0.
- `loop()` (core 1, every 200 ms): `prov::loop`, `web_api::loop`, `ota::loop`, `ota::markGoodIfReady(prov::online())`; `lastPower = power.tick(settings.schedule, wallclock::now(), uptimeS)`; if off → `panel::blank()`; if on → brightness from settings, draw `cover565` when `coverDirty`, or `Pattern::Placeholder` if no cover ever; while the first-setup hotspot is up and no Wi-Fi is saved, `Pattern::Setup` at 10%.
- Spotify task: wait while offline or not linked. On becoming online and linked, call `pollRecentlyPlayed` once if there is no cover. Loop: compute `nextPollDelayMs`; when `NO_POLL`, wait until the panel is on, then poll at once. On a new `coverId` with `hasCover`: download (max 32 768 bytes), pick `jpegScaleFor(imageWidth)`, decode, `resampleTo64`, then under the mutex copy into `cover565`, set `coverDirty`, and save the blob. Decode or download failure keeps the old cover and sets `lastError`.

- [ ] **Step 1: Implement `spotify_task` and the new `main.cpp`**, deleting Task 7's temporary smoke code.
- [ ] **Step 2: Run all native tests** — `pio test -e native` → all PASS.
- [ ] **Step 3: On-device acceptance run** (fresh flash, then the "ESP SoftAP Prov" app plus curl `POST /spotify` with Task 0's refresh token):
  1. Change track to another album on a laptop: panel shows the new cover within 6 s.
  2. Pause for 2 minutes: the cover stays.
  3. Hammer `GET /state` with `for i in $(seq 50); do curl -s -o /dev/null -w "%{time_total}\n" …; done` while changing albums: every response under 0.5 s.
  4. Set everyday off to two minutes from now: the panel goes dark on that minute; `/state` says `schedule` and `nextChange` = the on time.
  5. Unplug for 10 s and replug at "night": the panel stays dark through boot. Replug during "day": the last cover returns as soon as the clock syncs, before the first Spotify poll.
  6. Revoke the app's access in the Spotify account page: within one token lifetime `/state` shows `needs_relink`, the cover stays, and polling stops (no repeated token calls in the serial log).
  7. Leave it running 24 hours: free heap at the end within 4 KB of the start, no resets in the log.
- [ ] **Step 4: Commit** — `git commit -m "feat(fw): integrate schedule, Spotify task, panel and API"`.

---

## Done when

All native tests pass, the Task 12 acceptance run passes, `docs/api.md` matches the running firmware, and the board has been flashed over USB once with the `min_spiffs` layout so the pod can be closed.
