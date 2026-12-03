# Album Display Android App Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A sideloaded Android app that sets up the album display (hotspot Wi-Fi setup, Spotify sign-in) and then works as its remote control: cover preview, on/off, brightness, schedule, re-link, reset.

**Architecture:** Single-activity Jetpack Compose app. Pure Kotlin logic (time-zone conversion, schedule rules, status text, setup state machine) is JVM-unit-tested. A thin OkHttp client speaks the firmware's local API exactly as `docs/api.md` defines it. Android-specific edges (NsdManager discovery, Espressif SoftAP provisioning, AppAuth sign-in) sit behind small interfaces so ViewModels are testable with fakes.

**Tech Stack:** Kotlin 2.x, Jetpack Compose + Material 3, Navigation Compose, kotlinx.serialization, kotlinx.coroutines, OkHttp 4 (+ MockWebServer for tests), DataStore Preferences, AppAuth for Android, Espressif `esp-idf-provisioning-android` (JitPack), JUnit 4, Turbine, coroutines-test.

**Spec:** `docs/superpowers/specs/2026-12-03-album-display-software-design.md`. **API contract:** `docs/api.md` (written by firmware plan Task 11). Read both first.

**Prerequisite:** firmware plan Tasks 0–11 done, so a real display and `docs/api.md` exist.

## Global Constraints

- minSdk 29 (Android 10), targetSdk 35, compileSdk 35. Package `com.albumdisplay.app`. Sideloaded debug/release APK; no Play Store work.
- Spotify: client ID from `local.properties` key `SPOTIFY_CLIENT_ID` into `BuildConfig`; redirect `albumdisplay://spotify-callback`; scopes `user-read-currently-playing user-read-recently-played`; PKCE (AppAuth default); no client secret.
- After handing the refresh token to the display (`POST /spotify`), the app keeps no copy of it, in memory or on disk.
- Stored on the phone (DataStore): display name, last known host/IP, device key. Nothing else.
- Every API call except `GET /info` sends `X-Device-Key`.
- Brightness slider 0–100 (the display maps it under its 50% ceiling); changes apply live, at most one `PUT /settings` per 150 ms while dragging, plus one on release.
- Manual "on" at night lasts one hour (the display enforces it; the app shows the remaining time).
- Schedule rule mirrors the firmware: a pair is valid only when its off-window sits inside noon-to-noon (`rel(off) < rel(on)`, `rel(t) = t >= 12:00 ? t − 12h : t + 12h`). Defaults: everyday off 22:30, on 07:00, weekend unset.
- Hotspot SSID prefix `AlbumDisplay-`; proof-of-possession code and hotspot password are typed by the user from the pod label (never hard-coded in the app).
- No background service; the app talks to the display only while open.

## Review Focus

1. **Display unreachable** (phone on mobile data, display unplugged, IP changed) → Home shows a clear "Can't reach the display" banner with Retry, not a spinner forever or a crash. Test: Task 7 `unreachable_shows_banner`.
2. **User denies the "join the display's network" prompt or enters the wrong label password** → setup returns to the step with a plain message and lets them retry. Test: Task 6 `hotspot_join_refused_returns_to_step`.
3. **Spotify sign-in cancelled or the browser returns an error** → setup/Settings stay on the sign-in step with "Sign-in didn't finish"; nothing is sent to the display. Test: Task 5 `cancelled_signin_sends_nothing`.
4. **Time zones without DST or with half-hour offsets** (Kolkata, Lord Howe) → a POSIX string the firmware accepts. Test: Task 2 cases.
5. **Rapid slider drags and toggles while a request is in flight** → the last value wins on the display; no out-of-order overwrite. Test: Task 7 `brightness_last_value_wins`.

---

## File structure

```
android/
  settings.gradle.kts, build.gradle.kts, gradle/libs.versions.toml
  app/build.gradle.kts
  app/src/main/AndroidManifest.xml
  app/src/main/java/com/albumdisplay/app/
    MainActivity.kt, AppGraph.kt            manual DI: one place builds the objects
    time/PosixTz.kt
    domain/ScheduleRules.kt, domain/StatusText.kt
    api/ApiModels.kt, api/DisplayApi.kt
    data/DeviceStore.kt, data/DisplayFinder.kt, data/DisplayRepository.kt
    spotify/SpotifyAuth.kt
    setup/Provisioner.kt, setup/SetupViewModel.kt, setup/SetupScreens.kt
    home/HomeViewModel.kt, home/HomeScreen.kt, home/CoverBitmap.kt
    schedule/ScheduleViewModel.kt, schedule/ScheduleScreen.kt
    settings/SettingsViewModel.kt, settings/SettingsScreen.kt
  app/src/test/java/com/albumdisplay/app/...  JVM tests, mirroring the above
```

---

### Task 1: Project skeleton

**Files:**
- Create: everything under `android/` listed above as empty shells except the screens; `MainActivity.kt` shows a placeholder screen.

**Interfaces:**
- Produces: `BuildConfig.SPOTIFY_CLIENT_ID`; manifest placeholder `appAuthRedirectScheme = "albumdisplay"`; permissions `INTERNET`, `ACCESS_NETWORK_STATE`, `ACCESS_WIFI_STATE`, `CHANGE_WIFI_STATE`, `ACCESS_FINE_LOCATION` (maxSdkVersion 32), `NEARBY_WIFI_DEVICES` (`usesPermissionFlags="neverForLocation"`); a network security config with `cleartextTrafficPermitted="true"` in its base config, commented: the display's API is plain HTTP on the home network, and Android can't scope cleartext to private IP ranges. The only HTTPS traffic is Spotify sign-in, which goes through the browser.

- [ ] **Step 1: Create the Gradle project** with the version catalog pinning every library in the Tech Stack (exact versions), Compose BOM, Kotlin serialization plugin, JitPack repository for the Espressif library.
- [ ] **Step 2: Write a trivial JVM test** `SanityTest.buildConfigHasClientIdField()` asserting `BuildConfig.SPOTIFY_CLIENT_ID` is not null.
- [ ] **Step 3: Run** `./gradlew :app:testDebugUnitTest :app:assembleDebug` → BUILD SUCCESSFUL, test passes, APK at `app/build/outputs/apk/debug/`.
- [ ] **Step 4: Commit** — `git add android && git commit -m "feat(app): project skeleton"`.

---

### Task 2: Phone time zone → POSIX TZ string

**Files:**
- Create: `time/PosixTz.kt`, `test/.../time/PosixTzTest.kt`

**Interfaces:**
- Produces: `fun posixTzFor(zone: java.time.ZoneId, now: java.time.Instant = Instant.now()): String`

**Approach:** read `zone.rules`. Fixed offset (no transition rules) → `STD<offset>`. With two `transitionRules` → `STD<std>DST<dst>,<start>,<end>`. Names are always the literal letters `STD` and `DST` (newlib needs ≥3 letters; the firmware ignores names). POSIX offsets are negated and written `h` or `h:mm`. A rule becomes `Mm.w.d/h[:mm]`: `w = 5` when `dayOfMonthIndicator < 0`, else `(dayOfMonthIndicator + 6) / 7`; `d` with Sunday = 0; time converted to wall time in the offset in force before the transition (`WALL` as is; `STANDARD` + (offsetBefore − standardOffset); `UTC` + offsetBefore), omitting `/h` only when it is 2:00.

- [ ] **Step 1: Write the failing tests**

```kotlin
@Test fun sydney()   = assertEquals("STD-10DST-11,M10.1.0,M4.1.0/3", posixTzFor(ZoneId.of("Australia/Sydney")))
@Test fun london()   = assertEquals("STD0DST-1,M3.5.0/1,M10.5.0",    posixTzFor(ZoneId.of("Europe/London")))
@Test fun newYork()  = assertEquals("STD5DST4,M3.2.0,M11.1.0",       posixTzFor(ZoneId.of("America/New_York")))
@Test fun kolkata()  = assertEquals("STD-5:30",                       posixTzFor(ZoneId.of("Asia/Kolkata")))
@Test fun lordHowe() = assertEquals("STD-10:30DST-11,M10.1.0,M4.1.0", posixTzFor(ZoneId.of("Australia/Lord_Howe")))
@Test fun fitsFirmwareRules() = ZoneId.getAvailableZoneIds().forEach { id ->
  val s = posixTzFor(ZoneId.of(id)); assertTrue(id, s.isNotEmpty() && s.length <= 64 && ' ' !in s) }
```

- [ ] **Step 2: Run to see them fail** — `./gradlew :app:testDebugUnitTest --tests '*PosixTzTest*'` → compile failure.
- [ ] **Step 3: Implement `posixTzFor`.**
- [ ] **Step 4: Run to see them pass.**
- [ ] **Step 5: Commit** — `git commit -m "feat(app): POSIX time zone from phone zone"`.

---

### Task 3: API data models, schedule rules and status text

**Files:**
- Create: `api/ApiModels.kt`, `domain/ScheduleRules.kt`, `domain/StatusText.kt`, matching tests

**Interfaces:**
- Produces:
  - All `@Serializable` data classes listed under Task 4's Interfaces (`Info`, `PowerState`, `Cover`, `DisplayState`, `SchedulePair`, `Schedule`, `Settings`), in `api/ApiModels.kt`, exactly as named there. Task 4 adds only the client.
  - `fun pairValid(off: LocalTime, on: LocalTime): Boolean`
  - `fun defaultSchedule(): Schedule`
  - `fun statusText(power: PowerState, now: LocalTime): String`

**Status text (exact copy):** `schedule` + on → `"On until HH:MM"` (`nextChange`); `schedule` + off → `"Off until HH:MM"`; `manual_on` → `"On for now, until HH:MM"` (now + `manualOnRemainingS`, rounded down to the minute); `manual_off` → `"Off until HH:MM"`; `clock_not_synced` → `"Off until the display knows the time"`; `schedule_disabled` + on → `"On (schedule off)"`, + off → `"Off (schedule off)"`. Any `nextChange == null` drops the "until …" part.

- [ ] **Step 1: Write the failing tests**

```kotlin
@Test fun validPairs() { assertTrue(pairValid(t("22:30"), t("07:00"))); assertTrue(pairValid(t("00:30"), t("07:00")))
                         assertFalse(pairValid(t("07:00"), t("13:00"))); assertFalse(pairValid(t("22:30"), t("22:30"))) }
@Test fun defaults()  = assertEquals(Schedule(true, SchedulePair("22:30","07:00"), null), defaultSchedule())
@Test fun offBySchedule() = assertEquals("Off until 07:00", statusText(PowerState(false,"schedule",0,"07:00"), t("23:10")))
@Test fun manualOn()  = assertEquals("On for now, until 00:10", statusText(PowerState(true,"manual_on",3600,null), t("23:10")))
@Test fun manualOnRoundsDown() = assertEquals("On for now, until 00:09", statusText(PowerState(true,"manual_on",3599,null), t("23:10")))
@Test fun noClock()   = assertEquals("Off until the display knows the time", statusText(PowerState(false,"clock_not_synced",0,null), t("03:00")))
```

- [ ] **Step 2: Run to see them fail.** **Step 3: Implement.** **Step 4: Run to see them pass.**
- [ ] **Step 5: Commit** — `git commit -m "feat(app): schedule rules and status text"`.

---

### Task 4: Display API client

**Files:**
- Create: `api/DisplayApi.kt`, `test/.../api/DisplayApiTest.kt`

**Interfaces:**
- Consumes: the model classes below, created in Task 3 (kotlinx.serialization, field names exactly as `docs/api.md`):
  - `data class Info(val name: String, val firmware: String, val api: Int, val setUp: Boolean)`
  - `data class PowerState(val on: Boolean, val reason: String, val manualOnRemainingS: Int, val nextChange: String?)`
  - `data class Cover(val id: String, val title: String)`
  - `data class DisplayState(val power: PowerState, val brightness: Int, val cover: Cover?, val spotify: String, val clockSynced: Boolean, val lastError: String)`
  - `data class SchedulePair(val off: String, val on: String)`, `data class Schedule(val enabled: Boolean, val everyday: SchedulePair, val weekend: SchedulePair?)`
  - `data class Settings(val brightness: Int, val tz: String, val schedule: Schedule)`
- Produces:
  - `sealed interface ApiResult<out T> { data class Ok<T>(val value: T); data object Unauthorized; data class BadRequest(val reason: String); data object Unreachable }`
  - `class DisplayApi(baseUrl: HttpUrl, deviceKey: String?, client: OkHttpClient)` with `suspend fun info(): ApiResult<Info>`, `state(): ApiResult<DisplayState>`, `cover(): ApiResult<ByteArray?>` (null on 404), `settings(): ApiResult<Settings>`, `putSettings(s: Settings): ApiResult<Unit>`, `power(mode: String): ApiResult<Unit>` (`"on"|"off"|"auto"`), `linkSpotify(clientId: String, refreshToken: String): ApiResult<Unit>`, `unlinkSpotify(): ApiResult<Unit>`, `reset(): ApiResult<Unit>`.
- OkHttp timeouts: connect 2 s, read 3 s. `IOException` → `Unreachable`.

- [ ] **Step 1: Write the failing tests** with MockWebServer, using the response bodies from `docs/api.md` verbatim:

```kotlin
@Test fun sendsKeyOnStateNotOnInfo()     // recorded requests: /info has no X-Device-Key; /state has it
@Test fun parsesStateExample()            // docs/api.md /state example → DisplayState fields equal
@Test fun coverReturns8192BytesOr404()    // 200 body of 8192 bytes → size 8192; 404 → Ok(null)
@Test fun putSettingsSendsFullShape()     // body JSON equals {"brightness":60,"tz":"STD-10DST-11,M10.1.0,M4.1.0/3","schedule":{...,"weekend":null}}
@Test fun badRequestCarriesReason()       // 400 {"error":"brightness"} → BadRequest("brightness")
@Test fun unauthorized()                  // 401 → Unauthorized
@Test fun deadServerIsUnreachable()       // server shut down → Unreachable
```

- [ ] **Step 2: Run to see them fail.** **Step 3: Implement.** **Step 4: Run to see them pass.**
- [ ] **Step 5: Commit** — `git commit -m "feat(app): display API client"`.

---

### Task 5: Finding the display, storing it, Spotify sign-in

**Files:**
- Create: `data/DeviceStore.kt`, `data/DisplayFinder.kt`, `data/DisplayRepository.kt`, `spotify/SpotifyAuth.kt`, tests for the repository and the sign-in handoff

**Interfaces:**
- Produces:
  - `interface DeviceStore { val saved: Flow<SavedDisplay?>; suspend fun save(d: SavedDisplay); suspend fun clear() }`, `data class SavedDisplay(val name: String, val host: String, val deviceKey: String)`; DataStore implementation `DataStoreDeviceStore`.
  - `interface DisplayFinder { fun find(timeoutMs: Long = 5000): Flow<FoundDisplay> }`, `data class FoundDisplay(val name: String, val host: String)`; implementation `NsdDisplayFinder` resolving `_albumdisplay._tcp.`.
  - `class DisplayRepository(store: DeviceStore, finder: DisplayFinder, apiFactory: (HttpUrl, String?) -> DisplayApi)` with `suspend fun api(): DisplayApi?`: uses the saved host; if `info()` is `Unreachable`, re-discovers by saved name, updates the host, retries once.
  - `interface SpotifySignIn { fun intent(): Intent; suspend fun finish(result: Intent?): SignInResult }`, `sealed interface SignInResult { data class Ok(val refreshToken: String); data object Cancelled; data class Failed(val message: String) }`; implementation `AppAuthSpotifySignIn` (authorize `https://accounts.spotify.com/authorize`, token `https://accounts.spotify.com/api/token`).
  - `suspend fun linkDisplay(api: DisplayApi, signIn: SignInResult): ApiResult<Unit>?` — only `Ok` calls `api.linkSpotify(BuildConfig.SPOTIFY_CLIENT_ID, token)`; returns null otherwise.

- [ ] **Step 1: Write the failing tests**

```kotlin
@Test fun ipChangeIsRediscovered()       // fake store host 10.0.0.5 unreachable; finder yields same name at 10.0.0.9 → api() targets 10.0.0.9 and store updated
@Test fun noSavedDisplayGivesNull()
@Test fun cancelled_signin_sends_nothing() // linkDisplay(api, Cancelled) → null and MockWebServer saw no request
@Test fun ok_signin_posts_client_and_token() // body {"clientId":"<BuildConfig>","refreshToken":"R"}
```

- [ ] **Step 2: Run to see them fail.** **Step 3: Implement.** **Step 4: Run to see them pass.**
- [ ] **Step 5: Device check:** on a real phone, from a debug screen, sign in to Spotify and send the token to the display set up via firmware Task 9; `GET /state` (curl) shows `"spotify":"linked"` and the cover follows playback.
- [ ] **Step 6: Commit** — `git commit -m "feat(app): discovery, device store, Spotify sign-in handoff"`.

---

### Task 6: First-time setup flow

**Files:**
- Create: `setup/Provisioner.kt`, `setup/SetupViewModel.kt`, `setup/SetupScreens.kt`, `test/.../setup/SetupViewModelTest.kt`

**Interfaces:**
- Consumes: `DeviceStore`, `DisplayFinder`, `SpotifySignIn`, `linkDisplay`, `DisplayApi`, `posixTzFor`, `defaultSchedule`.
- Produces:
  - `interface Provisioner { suspend fun joinHotspot(ssid: String, password: String): Boolean; suspend fun startSession(pop: String): Boolean; suspend fun scanNetworks(): List<String>; suspend fun sendWifi(ssid: String, password: String): ProvResult; suspend fun readDeviceKey(): String?; fun leaveHotspot() }`, `enum class ProvResult { Ok, WrongPassword, NetworkNotFound, Failed }`; implementation `EspProvisioner` over `ESPProvisionManager` (`TRANSPORT_SOFTAP`, `SECURITY_1`, custom endpoint `device-key`).
  - `enum class SetupMode { Full, WifiOnly }`. `SetupViewModel(mode: SetupMode, …)` with `val step: StateFlow<SetupStep>` and one function per user action. `WifiOnly` (from Settings → Change Wi-Fi, for a display already set up) ends at `Done` right after `FindingDisplay`: it keeps the saved device key if `readDeviceKey` returns the same one, and skips sign-in and schedule.
  - `sealed interface SetupStep`: `EnterLabel` (hotspot password + PoP code), `JoiningHotspot`, `PickWifi(networks, error: String?)`, `SendingWifi`, `FindingDisplay`, `SignIn(error: String?)`, `ScheduleConfirm(schedule)`, `Done`.

**Flow:** EnterLabel → `joinHotspot("AlbumDisplay-…" chosen from a scan of nearby SSIDs with that prefix, label password)` → `startSession(pop)` → PickWifi → `sendWifi` (`WrongPassword` → back to PickWifi with "That Wi-Fi password didn't work. Try again.") → `readDeviceKey` → `leaveHotspot` → FindingDisplay (`finder.find`, save `SavedDisplay`) → SignIn → ScheduleConfirm (pre-filled `defaultSchedule()`, `tz = posixTzFor(ZoneId.systemDefault())`, `PUT /settings`) → Done.

- [ ] **Step 1: Write the failing tests** with a scripted `FakeProvisioner`:

```kotlin
@Test fun happyPathReachesDone()                 // saves SavedDisplay with key from readDeviceKey; PUT /settings body has defaultSchedule and the phone tz
@Test fun wrong_wifi_password_stays_on_pick()    // sendWifi → WrongPassword → step PickWifi with that exact error text; second try Ok → FindingDisplay
@Test fun hotspot_join_refused_returns_to_step() // joinHotspot false → EnterLabel with "Couldn't join the display's network. Check the password on the label."
@Test fun wrong_pop_returns_to_label()           // startSession false → EnterLabel with "That setup code didn't work."
@Test fun signin_cancel_stays_on_signin()        // SignIn(error = "Sign-in didn't finish.")
@Test fun display_not_found_after_wifi()         // finder empty for 30 s → FindingDisplay error "The display joined Wi-Fi but this phone can't see it. Is the phone on the same network?"
@Test fun wifiOnlyModeSkipsSignIn()              // WifiOnly: after FindingDisplay → Done; no /spotify or /settings requests; SavedDisplay host updated
```

- [ ] **Step 2: Run to see them fail.** **Step 3: Implement the ViewModel, then `EspProvisioner` and the screens** (one composable per step, plain Material 3, 16 sp body text).
- [ ] **Step 4: Run to see them pass.**
- [ ] **Step 5: Device check** against a freshly reset display: full setup completes; a deliberately wrong Wi-Fi password shows the error and a retry works without restarting the display.
- [ ] **Step 6: Commit** — `git commit -m "feat(app): first-time setup over the display hotspot"`.

---

### Task 7: Home screen

**Files:**
- Create: `home/HomeViewModel.kt`, `home/HomeScreen.kt`, `home/CoverBitmap.kt`, tests

**Interfaces:**
- Consumes: `DisplayRepository`, `DisplayApi`, `statusText`.
- Produces:
  - `fun rgb565ToBitmapPixels(raw: ByteArray): IntArray` (4096 ARGB ints, little-endian 565 → 888 by bit replication) in `CoverBitmap.kt`.
  - `data class HomeUi(val loading: Boolean, val unreachable: Boolean, val status: String, val on: Boolean, val brightness: Int, val coverPixels: IntArray?, val coverTitle: String?, val needsRelink: Boolean)`
  - `HomeViewModel`: `ui: StateFlow<HomeUi>`, `refresh()`, `setOn(on: Boolean)` (→ `power("on"|"off")`), `useSchedule()` (→ `power("auto")`), `onBrightnessDrag(v: Int)`, `onBrightnessRelease()`. Refreshes `/state` every 5 s while the screen is shown; fetches `/cover.raw` only when `cover.id` changes.

**Brightness:** drags are conflated: send the latest value at most every 150 ms and once on release; each send is the full `Settings` with the new brightness; responses older than the latest sent value are ignored.

- [ ] **Step 1: Write the failing tests**

```kotlin
@Test fun rgb565White()  = assertEquals(0xFFFFFFFF.toInt(), rgb565ToBitmapPixels(ByteArray(8192){0xFF.toByte()})[0])
@Test fun rgb565Red()    // bytes 0x00,0xF8 → 0xFFFF0000
@Test fun unreachable_shows_banner()        // api() returns DisplayApi whose state() is Unreachable → ui.unreachable true, status unchanged
@Test fun needsRelinkBanner()               // spotify "needs_relink" → needsRelink true
@Test fun brightness_last_value_wins()      // drags 10,20,30,40 within 100 ms then release → PUT bodies' brightness sequence ends with 40 and has ≤ 2 entries
@Test fun coverFetchedOnlyOnChange()        // two /state polls with same cover.id → one /cover.raw request
```

- [ ] **Step 2: Run to see them fail.** **Step 3: Implement.** **Step 4: Run to see them pass.**
- [ ] **Step 5: Device check:** cover preview matches the panel; at night, "Turn on" lights the panel and the status reads "On for now, until …" an hour ahead; dragging brightness visibly tracks on the panel.
- [ ] **Step 6: Commit** — `git commit -m "feat(app): home screen"`.

---

### Task 8: Schedule and Settings screens

**Files:**
- Create: `schedule/ScheduleViewModel.kt`, `schedule/ScheduleScreen.kt`, `settings/SettingsViewModel.kt`, `settings/SettingsScreen.kt`, tests

**Interfaces:**
- Consumes: `DisplayApi`, `pairValid`, `posixTzFor`, `SpotifySignIn`, `linkDisplay`, `DeviceStore`.
- Produces:
  - `ScheduleViewModel`: `ui: StateFlow<ScheduleUi(enabled, everyday, weekend /*null = off*/, tzLabel, error: String?)>`, `setEnabled`, `setEveryday(off, on)`, `setWeekend(pair?)`, `save()`. `save()` refuses an invalid pair with "The off time must come before the on time, overnight." and sends nothing; it always sends `tz = posixTzFor(ZoneId.systemDefault())`.
  - `SettingsViewModel`: `relinkSpotify()`, `unlinkSpotify()`, `changeWifi()` (navigates to `setup` in `WifiOnly` mode), `resetDisplay()` (after a confirm dialog: `POST /reset`, then `store.clear()` and navigate to setup), `forgetDisplay()` (`store.clear()` only), `info: StateFlow<Info?>`.

- [ ] **Step 1: Write the failing tests**

```kotlin
@Test fun invalidPairBlocksSave()       // everyday 07:00/13:00 → error text exact, no PUT
@Test fun saveSendsPhoneTimeZone()      // default zone set to Australia/Sydney in test → PUT tz "STD-10DST-11,M10.1.0,M4.1.0/3"
@Test fun weekendOffSendsNull()         // setWeekend(null) → "weekend":null
@Test fun resetClearsStoreAfterPost()   // POST /reset 202 → store cleared; order: request first, then clear
@Test fun forgetDoesNotCallDisplay()    // no HTTP requests
```

- [ ] **Step 2: Run to see them fail.** **Step 3: Implement**, with Navigation Compose routes `home`, `schedule`, `settings`, `setup` (start at `setup` when no `SavedDisplay`). **Step 4: Run to see them pass.**
- [ ] **Step 5: Commit** — `git commit -m "feat(app): schedule and settings screens"`.

---

### Task 9: End-to-end acceptance

**Files:** none new; fixes go in the owning task's files.

- [ ] **Step 1: Run all JVM tests** — `./gradlew :app:testDebugUnitTest` → all PASS.
- [ ] **Step 2: Build and install** — `./gradlew :app:installDebug` on the owner's phone.
- [ ] **Step 3: Walk the spec's goals on the real display**, recording pass/fail in `docs/acceptance-android.md`:
  1. Reset display → full setup from the app, including one wrong Wi-Fi password → cover appears.
  2. Play on a laptop with the phone in airplane mode afterwards → the panel still follows the music.
  3. Set an off time two minutes ahead in Schedule → panel goes dark on the minute; Home says "Off until 07:00".
  4. At "night", Turn on → lit for one hour, then dark on its own.
  5. Brightness 0 → 100 → panel never exceeds the 50% cap (visibly the same as firmware's max test).
  6. Change router Wi-Fi password → after 5 minutes the hotspot appears; Settings → Change Wi-Fi → display back online with its schedule and Spotify link intact.
  7. Revoke Spotify access → Home shows the re-link banner; Re-link in Settings restores it.
- [ ] **Step 4: Commit** — `git add docs/acceptance-android.md && git commit -m "test(app): end-to-end acceptance"`.
