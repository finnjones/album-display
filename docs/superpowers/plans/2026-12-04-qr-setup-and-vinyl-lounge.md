# QR setup and Vinyl lounge look Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The display shows a QR code while it waits for setup, the app scans it instead of asking for typed codes, and every app screen gets the Vinyl lounge look.

**Architecture:** Firmware: a pure `core/setup_qr` module (payload + layout, native-tested) and a thin `hw` layer that encodes with the bundled `espressif__qrcode` component and draws into the panel driver. App: a pure payload parser, a `ScanResult` input to `SetupViewModel`, the Google Play services code scanner in the screen, then a theme package and restyled screens checked with Paparazzi screenshots.

**Tech Stack:** ESP32 Arduino 3.3.13 / IDF 5.5 (pioarduino), Unity native tests; Kotlin 2.2.20, Compose (BOM 2025.09.00) Material 3, AGP 8.13, JUnit 4, Paparazzi.

**Spec:** `docs/superpowers/specs/2026-12-04-qr-setup-and-vinyl-lounge-design.md` (read it; this plan argues from it).

## Global Constraints

- Firmware tasks (1–2) commit to `master` in `C:\Users\finnw\Claude Code\Album cover project`. App tasks (3–7) commit to `android-app` in `C:\Users\finnw\album-android`. Never push, merge, stash, reset or switch branches.
- `firmware/include/secrets.h` is git-ignored and never committed. The setup code (`PROV_POP`), display Wi-Fi password (`PROV_AP_PASS`) and the QR payload are never printed or logged (Serial, Wi-Fi dev log, logcat), and never appear in commit messages or reports.
- Payload format, exactly: `AD1;<suffix>;<setup code>;<display Wi-Fi password>`, suffix = the 4 characters after `AlbumDisplay-`.
- QR: error correction LOW, max version 10, our own display function (never `esp_qrcode_print_console` / `ESP_QRCODE_CONFIG_DEFAULT()`'s printer).
- Layout: `scale = max(1, 64 / (n + 4))`; `origin = (64 − n·scale) / 2`; lit quiet square side `min(64, (n + 8)·scale)` centred; outside it black; light module lit (white), dark module unlit.
- Setup brightness stays `SETUP_BRIGHTNESS_PCT` (10) in this plan.
- No new firmware heap buffer larger than 1 KB.
- `src/core/` stays free of Arduino/IDF headers.
- App copy: sentence case, no exclamation marks, no "please". New messages exactly: `NOT_OUR_CODE = "That's not a display setup code. Scan the code on the display's screen."`, `SCANNER_UNAVAILABLE = "Couldn't open the scanner. Type the codes instead."`.
- Palettes, type (Fraunces headings, Nunito body via downloadable Google Fonts with system fallback), shapes (pill buttons, 20 dp cards, 48 dp targets) and motifs exactly as the spec's Part C.
- Contrast: every text/background pair used ≥ 4.5:1; large text (≥ 18 sp, or ≥ 14 sp bold) and control boundaries ≥ 3:1.
- Record spin: one turn per 1800 ms while the display is on; none when the phone's animator duration scale is 0.
- All existing tests keep passing (firmware native suite; app JVM suite, 143 tests at start).
- Commands:
  - firmware native tests, from `firmware/`: `"/c/Users/finnw/.platformio/penv/Scripts/pio.exe" test -e native`
  - firmware device build (Git Bash): `MSYS_NO_PATHCONV=1 wsl -d Debian -- bash "/mnt/c/Users/finnw/Claude Code/Album cover project/tools/wsl_build.sh"` (several minutes; run in the background)
  - app tests, from `C:\Users\finnw\album-android\android`: `JAVA_HOME="/c/Program Files/Android/Android Studio/jbr" ./gradlew :app:testDebugUnitTest`
  - app debug build: same JAVA_HOME, `./gradlew :app:assembleDebug`
- Commit trailer: your own model's `Co-Authored-By` line.

## Review Focus

1. Phones read the panel QR from 30–60 cm at 10 % brightness. Can't be unit-tested; covered by Task 8's owner check. Reviewers of Task 2 check the polarity (lit = light) and the quiet zone, which are what most often break scanning.
2. Codes leaking into logs. Task 2 must use a custom display function and log only version and scale. Task 4 must not log the raw scan or the parsed codes. Reviewers grep the diffs for `Serial.print`, `Log.` and `println` near payload variables.
3. The phone has no internet during setup (it's on the display's hotspot), so downloadable fonts may fail. The fallback must look right. Task 5's snapshots render with the fallback fonts; the theme must not crash or block when the font provider fails.
4. A scan result arriving when setup is no longer on the first step (a double tap, or a slow scanner returning after Cancel). Task 4 test `scanIgnoredWhenNotOnFirstStep`.
5. Dark mode readability. Task 5 test `allUsedPairsMeetContrast` covers both palettes.

---

### Task 1: Firmware — setup QR payload and layout (core)

**Files:**
- Create: `firmware/src/core/setup_qr.h`, `firmware/src/core/setup_qr.cpp`
- Test: `firmware/test/test_setup_qr/test_main.cpp`

**Interfaces:**
- Produces (namespace `setup_qr`):
  - `constexpr int MAX_MODULES = 57;` (version 10)
  - `constexpr size_t BITS_BYTES = (MAX_MODULES * MAX_MODULES + 7) / 8;`
  - `std::string payload(const std::string& deviceName, const std::string& setupCode, const std::string& apPassword);` Returns `""` when the name isn't `AlbumDisplay-` + exactly 4 characters, when any field is empty, or when any field contains `;`.
  - `struct Layout { int scale; int origin; int quietStart; int quietSide; };`
  - `Layout layout(int modules);`
  - `void setDark(uint8_t* bits, int modules, int x, int y);` sets the bit for row-major index `y * modules + x`. A set bit means a dark module.
  - `bool lit(const Layout& l, const uint8_t* bits, int modules, int px, int py);` for a panel pixel `(px, py)` in 0..63.

- [ ] **Step 1: Write the failing tests** in `test_main.cpp` (Unity, same style as `test/test_display_policy`):

```cpp
// payload
TEST_ASSERT_EQUAL_STRING("AD1;4254;code1234;pass567890", setup_qr::payload("AlbumDisplay-4254", "code1234", "pass567890").c_str());
TEST_ASSERT_EQUAL_STRING("", setup_qr::payload("AlbumDisplay-4254", "co;de", "pw").c_str());
TEST_ASSERT_EQUAL_STRING("", setup_qr::payload("AlbumDisplay-4254", "code", "").c_str());
TEST_ASSERT_EQUAL_STRING("", setup_qr::payload("Other-4254", "code", "pw").c_str());
TEST_ASSERT_EQUAL_STRING("", setup_qr::payload("AlbumDisplay-42545", "code", "pw").c_str());
// layout: {scale, origin, quietStart, quietSide}
// n=25 -> {2, 7, 0, 64}; n=21 -> {2, 11, 3, 58}; n=29 -> {1, 17, 13, 37}; n=57 -> {1, 3, 0, 64}
// lit(), with n=21, layout(21), bits all zero except setDark(bits, 21, 0, 0):
//   lit(px=0, py=0)   == false   (outside the quiet square, which starts at 3)
//   lit(px=5, py=5)   == true    (quiet zone)
//   lit(px=11, py=11) == false   (module 0,0 is dark; scale 2 covers 11..12)
//   lit(px=12, py=12) == false
//   lit(px=13, py=11) == true    (module 1,0 is light)
//   lit(px=60, py=60) == true    (quiet zone, bottom right: 3 + 58 = 61 exclusive)
//   lit(px=61, py=61) == false
```

Name the tests `test_payload_format`, `test_payload_rejects_separator`, `test_payload_rejects_empty`, `test_payload_rejects_bad_name`, `test_layout_values`, `test_lit_regions`.

- [ ] **Step 2: Run** `pio test -e native -f test_setup_qr` (full command in the Global Constraints). Expected: fails to compile (no `core/setup_qr.h`).

- [ ] **Step 3: Implement** `setup_qr.h/.cpp` with the signatures above. `lit`: false outside `[quietStart, quietStart + quietSide)` on either axis; inside the code square `[origin, origin + modules·scale)` it is the inverse of the module bit at `((px − origin) / scale, (py − origin) / scale)`; anywhere else inside the quiet square, true.

- [ ] **Step 4: Run** the native tests: `test_setup_qr` passes and every other suite still passes.

- [ ] **Step 5: Commit** `feat(fw): setup QR payload and panel layout (core)`.

---

### Task 2: Firmware — encode at boot and draw on the panel

**Files:**
- Create: `firmware/src/hw/setup_qr_hw.h`, `firmware/src/hw/setup_qr_hw.cpp`
- Modify: `firmware/src/hw/panel.h`, `firmware/src/hw/panel.cpp`, `firmware/src/main.cpp` (setup + the `PanelContent::Setup` case in `tick()`)

**Interfaces:**
- Consumes: Task 1 (`setup_qr::payload`, `layout`, `setDark`, `lit`, `BITS_BYTES`, `MAX_MODULES`); `prov::deviceName()`; `PROV_POP` and `PROV_AP_PASS` from `secrets.h`.
- Produces:
  - `namespace setup_qr_hw { bool build(); int modules(); const uint8_t* bits(); }`. `build()` runs once after `prov::begin()`. It returns false, and `modules()` returns 0, when the payload is empty or encoding fails.
  - `void panel::showSetupQr(const uint8_t* bits, int modules);` draws (both buffers when double-buffered, like `showPattern`), sets `Shown::Setup`, and takes the panel lock.

- [ ] **Step 1: Implement `setup_qr_hw.cpp`.** Build the payload. Call `esp_qrcode_generate` with `esp_qrcode_config_t{ &copyModules, 10, ESP_QRCODE_ECC_LOW }`. The display callback has no user-data pointer, so a file-static target is fine. `copyModules` reads `esp_qrcode_get_size` and `esp_qrcode_get_module` into a static `uint8_t[setup_qr::BITS_BYTES]` and prints nothing. On success log `panel: setup QR version <v> scale <s>`, where `v = (n − 17) / 4` and `s = setup_qr::layout(n).scale`. On failure log `panel: setup QR unavailable`. Never log the payload. Include `qrcode.h` (component `espressif__qrcode`, linked by the framework).

- [ ] **Step 2: Implement `panel::showSetupQr`.** Clear, then set every pixel of the 64×64 panel from `setup_qr::lit(...)`: lit pixels white `(255, 255, 255)`, unlit pixels black. Use the same pixel write path `showPattern` uses, and flip/draw both buffers the same way it does.

- [ ] **Step 3: Wire `main.cpp`.** Call `setup_qr_hw::build()` once in `setup()` after `prov::begin()`. In `tick()`, the `PanelContent::Setup` case draws `panel::showSetupQr(setup_qr_hw::bits(), setup_qr_hw::modules())` when `modules() > 0`. Otherwise it draws `panel::showPattern(panel::Pattern::Setup)` as today, still only when `shown != Shown::Setup`.

- [ ] **Step 4: Run** the native tests (all pass). Then run the WSL device build in the background. Expected: `pio exit 0` and `bin copied to scratchpad/wslbins/firmware.bin`. Report flash/RAM usage from the build output.

- [ ] **Step 5: Commit** `feat(fw): show the setup QR code on the panel while waiting for setup`.

(Seeing it on the real panel happens in Task 8, with the owner.)

---

### Task 3: App — setup QR parser

**Files:**
- Create: `android/app/src/main/java/com/albumdisplay/app/setup/SetupQr.kt`
- Test: `android/app/src/test/java/com/albumdisplay/app/setup/SetupQrTest.kt`

**Interfaces:**
- Produces: `data class SetupCodes(val networkName: String, val setupCode: String, val hotspotPassword: String)` (override `toString()` so it does not print either code) and `fun parseSetupQr(raw: String): SetupCodes?`.

- [ ] **Step 1: Write the failing tests:**

```kotlin
@Test fun parsesOurCode() = assertEquals(SetupCodes("AlbumDisplay-4254", "code1234", "pass567890"), parseSetupQr("AD1;4254;code1234;pass567890"))
@Test fun upperCasesSuffix() = assertEquals("AlbumDisplay-3F2A", parseSetupQr("AD1;3f2a;c;p")!!.networkName)
@Test fun rejectsOtherCodes() { listOf("", "https://example.com", "AD2;4254;c;p", "AD1;4254;c", "AD1;4254;c;p;x", "AD1;42;c;p", "AD1;42G4;c;p", "AD1;4254;;p", "AD1;4254;c;").forEach { assertNull(it, parseSetupQr(it)) } }
@Test fun toStringHidesCodes() { val s = parseSetupQr("AD1;4254;code1234;pass567890").toString(); assertFalse(s.contains("code1234")); assertFalse(s.contains("pass567890")) }
```

- [ ] **Step 2: Run** the app tests. Expected: compile failure (no `parseSetupQr`).
- [ ] **Step 3: Implement** `SetupQr.kt`. The prefix is the existing `HOTSPOT_PREFIX`.
- [ ] **Step 4: Run** the app tests: all pass.
- [ ] **Step 5: Commit** `feat(app): parse the display's setup QR code`.

---

### Task 4: App — scan step in setup

**Files:**
- Modify: `android/gradle/libs.versions.toml`, `android/app/build.gradle.kts` (add `com.google.android.gms:play-services-code-scanner:16.1.0`)
- Modify: `android/app/src/main/AndroidManifest.xml` (`<meta-data android:name="com.google.mlkit.vision.DEPENDENCIES" android:value="barcode_ui"/>` inside `<application>`)
- Create: `android/app/src/main/java/com/albumdisplay/app/setup/QrScanner.kt`
- Modify: `setup/SetupViewModel.kt`, `setup/SetupScreens.kt` (`EnterLabelStep` only; restyling comes in Task 6)
- Test: `android/app/src/test/java/com/albumdisplay/app/setup/SetupViewModelTest.kt`

**Interfaces:**
- Consumes: Task 3 `parseSetupQr`, `SetupCodes`.
- Produces:
  - `sealed interface ScanResult { data class Code(val raw: String) : ScanResult; data object Cancelled : ScanResult; data object Unavailable : ScanResult }`. `Code.toString()` must not print `raw`.
  - `fun interface QrScanner { suspend fun scan(): ScanResult }` and `class PlayServicesQrScanner(context: Context) : QrScanner`. It uses `GmsBarcodeScanning.getClient(context, GmsBarcodeScannerOptions.Builder().setBarcodeFormats(Barcode.FORMAT_QR_CODE).build()).startScan()`: success → `Code(rawValue ?: "")`, canceled → `Cancelled`, failure → `Unavailable`.
  - `SetupStep.EnterLabel` gains `val showTypedFields: Boolean = false`.
  - `SetupViewModel.onScanned(result: ScanResult)` and `SetupViewModel.showTypedCodes()`.
  - `SetupMessages.NOT_OUR_CODE` and `SetupMessages.SCANNER_UNAVAILABLE`, exact text in the Global Constraints.

- [ ] **Step 1: Write the failing tests** in `SetupViewModelTest`, using the existing fakes:

  - `scanJoinsNamedHotspotWithoutSearch`: on EnterLabel, `locationOn = false`, `onScanned(Code("AD1;3F2A;pop1;hotpw1"))`. Then the provisioner calls start with `join:AlbumDisplay-3F2A:hotpw1`, then `session:pop1`. There is no `scanHotspots` call, and the step reaches `PickWifi`.
  - `scanOfForeignCodeShowsMessage`: `onScanned(Code("hello"))` → `EnterLabel(error = NOT_OUR_CODE)` and no provisioner calls.
  - `scanCancelledChangesNothing`: `onScanned(Cancelled)` → the step equals the initial `EnterLabel()`.
  - `scannerUnavailableOpensTypedFields`: `onScanned(Unavailable)` → `EnterLabel(error = SCANNER_UNAVAILABLE, showTypedFields = true)`.
  - `typedFieldsStayOpen`: `showTypedCodes()`, then a failed typed submit (`join = false`) → the step has `showTypedFields = true`.
  - `scanIgnoredWhenNotOnFirstStep`: after a successful scan reaches `PickWifi`, `onScanned(Code("AD1;AAAA;x;y"))` → still `PickWifi`, no new provisioner calls.
  - Existing name-field behaviour: whenever `showNameField` is true, `showTypedFields` is also true.

- [ ] **Step 2: Run** the app tests. Expected: compile failures.

- [ ] **Step 3: Implement the VM.**
  - A private `typedShown` flag works like `nameShown` and is folded into `label()`. Showing the name field implies `showTypedFields`.
  - `onScanned` returns unless the step is `EnterLabel`.
  - A `Code` that parses calls `submitLabel(codes.hotspotPassword, codes.setupCode, codes.networkName)`.
  - Nothing is logged.

- [ ] **Step 4: Implement the screen** (`EnterLabelStep`).
  - The heading stays. The paragraph becomes "Scan the code on the display. It's on the display's screen while it waits to be set up."
  - A full-width primary button "Scan the code on the display" runs the existing permission launcher first. When the permissions are granted, it runs the scanner in a coroutine (`rememberCoroutineScope`) and passes the result to `vm.onScanned`.
  - A `TextButton` "Type the codes instead" calls `vm.showTypedCodes()`.
  - The existing fields, location button and "Connect to display" button show only when `showTypedFields` is set.
  - The paragraph above the typed fields becomes "Type the two codes from the display's label."
  - The scanner comes from `PlayServicesQrScanner(LocalContext.current)`, remembered.

- [ ] **Step 5: Check whether the scan path needs the location permission.** Read the Espressif library's `ESPDevice.connectWiFiDevice` (in the Gradle cache, `esp-idf-provisioning-android` lib-2.4.4 sources or decompiled classes). If it doesn't require location on API 29+, make the scan button request only `NEARBY_WIFI_DEVICES` on API 33+ and nothing below 33. Otherwise keep `requiredSetupPermissions`. Put the finding, with the file and line, in the report.

- [ ] **Step 6: Run** the app tests (all pass) and `assembleDebug` (succeeds).

- [ ] **Step 7: Commit** `feat(app): scan the display's QR code to start setup`.

---

### Task 5: App — Vinyl lounge theme, shared pieces, screenshot harness

**Files:**
- Create: `android/app/src/main/java/com/albumdisplay/app/ui/theme/VinylColors.kt`, `.../ui/theme/VinylType.kt`, `.../ui/theme/VinylTheme.kt`, `.../ui/theme/Contrast.kt`
- Create: `.../ui/vinyl/StripeBand.kt`, `.../ui/vinyl/VinylRecord.kt` (record drawing + `SpinningRecord` busy indicator), `.../ui/vinyl/Motion.kt`
- Create: `android/app/src/main/res/values/font_certs.xml` (Google Fonts provider certificates, as Android Studio's downloadable-font wizard generates them)
- Modify: `MainActivity.kt` (`VinylTheme { AppNav(...) }`), `libs.versions.toml`, `app/build.gradle.kts`, `android/build.gradle.kts` (Paparazzi plugin; `androidx.compose.ui:ui-text-google-fonts` from the Compose BOM)
- Test: `android/app/src/test/java/com/albumdisplay/app/ui/theme/ContrastTest.kt`, `android/app/src/test/java/com/albumdisplay/app/ui/vinyl/VinylPiecesSnapshotTest.kt`

**Interfaces:**
- Produces:
  - `@Composable fun VinylTheme(dark: Boolean = isSystemInDarkTheme(), content: @Composable () -> Unit)`. It provides the Material 3 colour scheme (mapping below), typography and pill shapes, plus `LocalVinyl` (`data class VinylExtras(val decorativeOrange: Color, val mustard: Color, val teal: Color, val track: Color, val brownStripe: Color)`).
    - Mapping: `background`/`surface` = Background, `surfaceContainer` = Surface, `onBackground`/`onSurface` = Text, `onSurfaceVariant` = Secondary text, `primary`/`onPrimary` = Primary/its text, `secondary` = Teal, `outline` = Track, `error` = Error.
  - `object VinylPalette { val Light: VinylColors; val Dark: VinylColors }`, holding the exact hex values from the spec's Part C tables.
  - `fun contrastRatio(a: Color, b: Color): Double` (WCAG 2.x relative luminance).
  - `@Composable fun StripeBand(modifier: Modifier = Modifier)`: three equal 5 dp stripes (decorative orange, mustard, brown; in dark, brown becomes `#7A4A22`).
  - `@Composable fun VinylRecord(spinning: Boolean, modifier: Modifier = Modifier)`: black disc, at least 4 groove rings, decorative-orange label, turning once per 1800 ms when `spinning && animationsEnabled()`.
  - `@Composable fun SpinningRecord(modifier: Modifier = Modifier)`: a 40 dp record that always spins (when animations are enabled). It replaces `CircularProgressIndicator`.
  - `@Composable fun animationsEnabled(): Boolean`: `Settings.Global.ANIMATOR_DURATION_SCALE` ≠ 0, default true when unreadable.
  - Type: `VinylFonts.heading` (Fraunces) and `VinylFonts.body` (Nunito), downloadable `GoogleFont` families with system `FontFamily.Serif` / `FontFamily.SansSerif` fallback. The Material 3 typography uses heading for display/headline/title and body for the rest.

- [ ] **Step 1: Write `ContrastTest`.**
  - `contrastRatio(Color.Black, Color.White)` is within 0.01 of 21.0.
  - `allUsedPairsMeetContrast`: for both `VinylPalette.Light` and `VinylPalette.Dark`, these are ≥ 4.5: Text on Background, Text on Surface, Secondary text on Background, Secondary text on Surface, Primary-text on Primary, Error on Background.
  - These are ≥ 3.0: Primary on Background (control boundary), Teal on Background.
  - If a spec colour fails, the test failing is the right outcome: report it as DONE_WITH_CONCERNS with the ratio. Don't adjust colours silently.

- [ ] **Step 2: Run.** Expected: compile failure. **Step 3: Implement** the theme files and `contrastRatio`. **Step 4: Run.** `ContrastTest` passes.

- [ ] **Step 5: Add Paparazzi.** Use the newest Paparazzi release that works with AGP 8.13, Kotlin 2.2.20 and compileSdk 35.
  - `VinylPiecesSnapshotTest` records `StripeBand`, `VinylRecord(spinning = false)` and `SpinningRecord` inside `VinylTheme(dark = false)` and `VinylTheme(dark = true)`.
  - Run `./gradlew :app:recordPaparazziDebug`, then `:app:verifyPaparazziDebug`. Commit the recorded PNGs under the Paparazzi default `src/test/snapshots`.
  - Normal `testDebugUnitTest` must still pass.
  - If Paparazzi can't run with this toolchain after a reasonable attempt, remove it, keep `ContrastTest`, and report DONE_WITH_CONCERNS with the error.

- [ ] **Step 6: Run** `assembleDebug` and the full test task: both pass.

- [ ] **Step 7: Commit** `feat(app): Vinyl lounge theme, record and stripe pieces, screenshot tests`.

---

### Task 6: App — Home, navigation and setup screens in the new look

**Files:**
- Modify: `home/HomeScreen.kt`, `nav/AppNav.kt`, `setup/SetupScreens.kt`
- Test: `android/app/src/test/java/com/albumdisplay/app/home/HomeSnapshotTest.kt`, `android/app/src/test/java/com/albumdisplay/app/setup/SetupSnapshotTest.kt`

**Interfaces:**
- Consumes: Task 5 (`VinylTheme`, `LocalVinyl`, `StripeBand`, `VinylRecord`, `SpinningRecord`) and Task 4's `EnterLabel.showTypedFields`.
- Produces: stateless step contents for snapshots: `@Composable fun EnterLabelContent(s: SetupStep.EnterLabel, onScan: () -> Unit, onTypeInstead: () -> Unit, onConnect: (String, String, String) -> Unit, onOpenLocation: () -> Unit, onCancel: () -> Unit)`, and the same pattern (`<Step>Content(state, callbacks)`) for the PickWifi, FindingDisplay, SignIn, ScheduleConfirm and Busy steps. `SetupScreen` wires them to the VM. Behaviour is unchanged. `HomeContent`'s signature is unchanged.

- [ ] **Step 1: Home.** Follow the spec's Part C Home layout:
  - stripe band, then "Now spinning" (headline);
  - the sleeve: the cover (unchanged pixel rendering, square, 4 dp corners) with `VinylRecord(spinning = ui.on)` behind it, offset right by about 30 % of the cover width;
  - the title (`titleLarge`, Fraunces) and the status line;
  - the Display pill toggle (On = primary-filled pill, Off = outlined) and a "Back to schedule" chip when `overrideActive`;
  - Brightness row with `NN%`, and a `Slider` with mustard active track, Track inactive, brown (Text colour) thumb;
  - unreachable, relink and display-error states as `surfaceContainer` cards with their existing texts and buttons;
  - loading uses `SpinningRecord`.

- [ ] **Step 2: Navigation.** Replace `HomeWithBar`'s `TopAppBar` with a themed bar: app name "Album display" in Fraunces on the background colour, plus icon buttons for Schedule and Settings. Icons come from `material-icons-core` if it's already on the classpath; otherwise use small vector drawables. Each icon button has a content description. Schedule and Settings get the same bar style with a back arrow (`onDone` / `onBack`). Routes are unchanged.

- [ ] **Step 3: Setup.** Every step gets the stripe band, a Fraunces heading, body text in Nunito, full-width pill primary actions, and `SpinningRecord` instead of `CircularProgressIndicator`. The scan button is the first step's primary action. Copy is otherwise unchanged.

- [ ] **Step 4: Snapshots.**
  - `HomeSnapshotTest` records `HomeContent` in light and dark for: normal on (a generated 64×64 test pattern as `coverPixels`, title "Golden hour", brightness 70), off, unreachable, needsRelink, loading.
  - `SetupSnapshotTest` records each step content in light and dark: EnterLabel (default, showTypedFields with an error, locationOff), PickWifi with 3 networks, FindingDisplay with error, SignIn, ScheduleConfirm, Busy.
  - Record, then verify.

- [ ] **Step 5: Run** the full JVM tests and `assembleDebug`: both pass.

- [ ] **Step 6: Commit** `feat(app): Vinyl lounge look for home, navigation and setup`.

---

### Task 7: App — Schedule, Settings and launcher icon

**Files:**
- Modify: `schedule/ScheduleScreen.kt`, `settings/SettingsScreen.kt`, `AndroidManifest.xml` (icon attributes)
- Create: `android/app/src/main/res/mipmap-anydpi-v26/ic_launcher.xml`, `ic_launcher_round.xml`, and `res/drawable/ic_launcher_foreground.xml`, `ic_launcher_background.xml`, `ic_launcher_monochrome.xml` (vector drawables)
- Test: `android/app/src/test/java/com/albumdisplay/app/schedule/ScheduleSnapshotTest.kt`, `android/app/src/test/java/com/albumdisplay/app/settings/SettingsSnapshotTest.kt`

**Interfaces:**
- Consumes: Task 5 pieces and Task 6's bar style.
- Produces: stateless `ScheduleContent(...)` and `SettingsContent(...)` composables extracted from the screens for snapshots. Behaviour is unchanged.

- [ ] **Step 1:** Restyle Schedule and Settings: stripe band, Fraunces heading, controls grouped in `surfaceContainer` cards with 20 dp corners, pill buttons. Destructive actions (unlink, reset) use the Error colour as an outlined pill. Every existing control, text and confirmation dialog stays, and dialogs pick up the theme.
- [ ] **Step 2:** Add the launcher icon: cream background (`#F3E6CC`); foreground a black record with groove rings and an orange (`#D9622B`) label, inside the adaptive-icon safe zone; a monochrome layer for themed icons. Point the manifest's `android:icon` and `android:roundIcon` at them, and remove any old default icon only if nothing else uses it.
- [ ] **Step 3:** Snapshot both screens in light and dark, in their main states, including the Settings reset confirmation dialog if it is a composable dialog. Record, then verify.
- [ ] **Step 4:** Run the full JVM tests and `assembleDebug`: both pass.
- [ ] **Step 5:** Commit `feat(app): Vinyl lounge look for schedule and settings, record launcher icon`.

---

### Task 8: Device acceptance with the owner (controller-run, not a subagent)

**Files:**
- Create: `docs/acceptance-qr-setup.md` (master)

- [ ] **Step 1:** The display must already be on home Wi-Fi (the owner sets it up with the current app). Send the Task 2 firmware over Wi-Fi (`scratchpad/ota_send.ps1` with the new IP). Confirm it boots and shows the cover.
- [ ] **Step 2:** Build the debug APK from the `android-app` head and copy it to `apk/AlbumDisplay-debug.apk`. The owner installs it.
- [ ] **Step 3:** Ask the owner before resetting. Then reset the display from the app (Settings → reset), or with `POST /reset`.
- [ ] **Step 4:** The owner checks that the panel shows the QR, scans it from 30–60 cm, and completes setup without typing either code. Record the phone model, distance, whether brightness 10 % was enough, and any hiccup. If the scan fails at 10 %, raise `SETUP_BRIGHTNESS_PCT` (firmware), rebuild, re-test, and note the value.
- [ ] **Step 5:** The owner looks over Home, Schedule, Settings and setup in light and dark and gives their reaction. Record it.
- [ ] **Step 6:** Commit `docs: QR setup and new app look acceptance`.
