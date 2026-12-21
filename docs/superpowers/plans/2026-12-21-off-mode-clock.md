# Clock when off Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** When the display is off and the owner has switched the option on, the panel shows one of five animated retro clock faces at its own brightness, chosen from a new card in the app.

**Architecture:** The faces are drawn by code on the display, row by row from the local time alone (no frame copy, no heap), as a port of the look reference. A small main-loop module owns the panel while the clock shows, in the pattern of the setup show; pure-logic rules decide when it owns the panel and how it fades. Clock settings ride inside the existing settings JSON as an optional `clock` object; the app gains a card on the Settings screen.

**Tech Stack:** Firmware: C++17, Arduino-ESP32 (pioarduino), ESP32-HUB75-MatrixPanel-DMA, ArduinoJson 7, Unity host tests (`pio test -e native`). App: Kotlin, Jetpack Compose, kotlinx.serialization, OkHttp + MockWebServer, Paparazzi. Tooling: Node 22 and Python 3 with Pillow 11 are installed.

**Spec:** `docs/superpowers/specs/2026-12-21-off-mode-clock-design.md`. Look reference: `docs/superpowers/specs/2026-12-21-off-mode-clock-mockups.html`.

## Global Constraints

- **Before Task 1:** the spec, the look reference and this plan are untracked on `master`. Work on a feature branch (worktree) and commit those three files by path first: `git add -- <paths> && git commit -m "docs: clock when off design, look reference and plan" -- <paths>`.
- Never open, print or search `firmware/include/secrets.h`. Search firmware with `git grep`, not a file-content search tool.
- Do **not** flash, upload or OTA anything. Device steps (Tasks 6 and 14) are done by the controller with the owner; implementers only build.
- Commands. Firmware host tests, from `firmware/`: `"$HOME/.platformio/penv/Scripts/pio.exe" test -e native` (add `-f test_<name>` for one suite). Device build (minutes; run in the background), from Git Bash: `MSYS_NO_PATHCONV=1 wsl -d Debian -- bash "/mnt/c/<repo path>/tools/wsl_build.sh" run -e release` (then `run -e esp32dev`; build `release` first). App, from `android/`: `export JAVA_HOME="/c/Program Files/Android/Android Studio/jbr"` then `./gradlew :app:testDebugUnitTest :app:verifyPaparazziDebug :app:assembleDebug`. With that `JAVA_HOME` every existing test passes, so any failure is real.
- Core code (`firmware/src/core/`) includes no Arduino header and is compiled into the host tests.
- The clock allocates nothing from the heap, keeps no copy of a frame, and adds no task, queue or semaphore. Static state under 256 bytes.
- Firmware image growth for the whole feature: at most 48 KB over the baseline measured in Task 1 (the slot is 1,966,080 bytes; release 11 was 1,563,696).
- Frame time: at most 20 ms to render and draw one frame of any face (aim for 12).
- Lock order: `panel::Lock` before `StateLock`, never the other way round. Never hold either across network or file I/O.
- Face names on the wire, in this order: `flip`, `record`, `tape`, `hifi`, `sunset`. Names shown to the owner: Flip, Long player, Mixtape, Hi-fi, Sunset.
- Defaults: option off, face `flip`, brightness 8, 12-hour. Clock brightness range 1–100.
- Timings (ms): fade in 800, fade out 400, preview 10,000. Frame pacing: 33 while the second is 0, 1 or 2 or a fade is running, else 66.
- `API_VERSION` stays 1. `FIRMWARE_VERSION` and build numbers are not changed here (a release is separate).
- Owner-facing text is plain and short, in the style already in the app.

## Review Focus

- **An older app saves settings with no `clock`** (it has never heard of it): the stored clock settings must survive. Test in Task 2.
- **Midnight and noon in 12-hour time**: 00:xx and 12:xx both show 12; the minute before 00:00 is 23:59 and before 01:00 (12-hour) is 12:59. Test in Task 4.
- **`millis()` wraps (every 49.7 days) during a fade or a preview**: no stuck or instant fade. Test in Task 3.
- **A cover arrives while the clock is on the panel** (a redraw asked for just before the display went off, or a new album during a preview): never visible at the clock's brightness. Decision tested in Task 3; wiring checked on the device in Task 14.
- **The owner drags the app's clock brightness slider quickly, or the display drops off Wi-Fi mid-save**: at most one save in flight, the last value wins, a failed save puts the control back. Test in Task 12.

---

## File Structure

| File | Responsibility |
| --- | --- |
| `docs/superpowers/specs/2026-12-21-off-mode-clock-mockups.html` (modify) | Look reference; face code made runnable outside the browser |
| `tools/gen_clock_golden.js` (create) | Renders golden frames and app thumbnails from the reference |
| `firmware/test/fixtures/clock/*.rgb` (create, generated) | 20 golden frames, 12,288 bytes each |
| `firmware/src/core/clock_face.h` (create) | `ClockFace` enum and its wire names |
| `firmware/src/core/settings.h/.cpp` (modify) | `ClockSettings` inside `Settings`, JSON in and out |
| `firmware/src/core/clock_policy.h/.cpp` (create) | When the clock owns the panel, fade and pacing, cover gate |
| `firmware/src/core/clock_draw.h/.cpp` (create) | Row-clipped drawing: pixels, shapes, 3×5 text, big digits |
| `firmware/src/core/clock_render.h/.cpp` (create) | `Scene`, time derivations, `renderRow` dispatch, fade |
| `firmware/src/core/clock_face_{flip,record,tape,hifi,sunset}.cpp` (create) | One face each |
| `firmware/src/core/api_json.h/.cpp` (modify) | `clockShowing` in the state JSON |
| `firmware/src/hw/wallclock.h/.cpp` (modify) | Local time to the millisecond |
| `firmware/src/hw/off_clock_hw.h/.cpp` (create) | Owns the panel while the clock shows; preview |
| `firmware/src/main.cpp`, `hw/web_api.cpp`, `hw/spotify_task.cpp`, `hw/ota.cpp`, `hw/setup_show_hw.h/.cpp` (modify) | Wiring |
| `docs/api.md` (modify), `docs/acceptance-off-mode-clock.md` (create) | API notes; device check record |
| `android/.../api/ApiModels.kt`, `api/DisplayApi.kt` (modify) | `ClockSettings`, `clockShowing`, preview call |
| `android/.../schedule/ScheduleViewModel.kt`, `setup/SetupViewModel.kt`, `domain/StatusText.kt`, `home/HomeViewModel.kt` (modify) | Carry `clock` through; status wording |
| `android/.../settings/ClockViewModel.kt`, `settings/ClockCard.kt` (create) | The card and its logic |
| `android/.../ui/vinyl/VinylControls.kt`, `home/HomeScreen.kt`, `settings/SettingsScreen.kt`, `nav/AppNav.kt` (modify) | Shared slider; card on the screen |
| `android/app/src/main/res/drawable-nodpi/clock_*.png` (create, generated) | Five 64×64 thumbnails |

---

### Task 1: Reference made exportable, golden frames, thumbnails, baseline size

**Files:**
- Modify: `docs/superpowers/specs/2026-12-21-off-mode-clock-mockups.html`
- Create: `tools/gen_clock_golden.js`, `firmware/test/fixtures/clock/*.rgb` (20), `android/app/src/main/res/drawable-nodpi/clock_{flip,record,tape,hifi,sunset}.png`, `docs/acceptance-off-mode-clock.md`

**Interfaces:**
- Produces: golden files named `<face>_<case>.rgb`, raw RGB, row-major from top-left, 64×64×3 = 12,288 bytes, each value `min(255, max(0, round(v)))` of the reference's frame buffer at fade 255. Cases (weekday 1 = Monday, day 21 in all):

| case | hour | minute | second | ms | hour24 |
| --- | --- | --- | --- | --- | --- |
| `steady` | 18 | 7 | 23 | 400 | false |
| `hour` | 10 | 0 | 0 | 250 | false |
| `noon` | 12 | 0 | 0 | 450 | false |
| `h24` | 7 | 5 | 41 | 900 | true |

- Produces: thumbnails rendered at 10:08:30.000, 12-hour, as 64×64 PNG.

- [ ] **Step 1: Refactor the reference so faces draw from plain fields.** In the page's script, replace `makeCtx(vt)` with `ctxFromFields(f, hour24)` where `f = {hour, minute, second, ms, weekday, day}`; the context carries `hour`, `minute`, `h12` and everything it has today, with the previous minute's digits derived from the fields (minute − 1, wrapping the hour and the day's 24 hours), not from a `Date`. Faces read `c.hour`, `c.minute`, `c.h12` instead of `c.d` and the global `h12`. The context also carries `dayMs` (`hour*3600000 + minute*60000 + second*1000 + ms`, milliseconds since local midnight) in place of `vt`: the Hi-fi meters' slow drift and the Sunset stripes' flow read `c.dayMs`, so a frame depends on the fields alone (the stripes jump once at midnight, which is accepted). The page's `frame()` builds `f` from `new Date(vt)`. Put the comment lines `// FACES-BEGIN` and `// FACES-END` around everything from the palette constants through `faceSunset` and the `FACES` list; nothing between them may touch `document`, `window` or `Date`.
- [ ] **Step 2: Write `tools/gen_clock_golden.js`.** It reads the reference, evaluates the text between the markers, renders each face for each case above and writes the `.rgb` files, then the five thumbnails (PNG by Node's `zlib` or by a Pillow one-liner; either is fine). Usage: `node tools/gen_clock_golden.js` from the repo root; it prints one line per file written.
- [ ] **Step 3: Run it.** Expected: 20 lines ending `.rgb`, 5 ending `.png`; each `.rgb` is exactly 12,288 bytes (`wc -c`).
- [ ] **Step 4: Check the page is unchanged to the eye.** Before the refactor, in the browser console: `__clockDebug.freeze('2026-12-21T18:07:23.400')` and note the five faces; after it they must be identical (the controller compares screenshots if the implementer has no browser). Also confirm `node -e` printing three bytes of `flip_steady.rgb` at pixel (2, 5) gives the dim cream of the weekday text, about `134, 127, 112`.
- [ ] **Step 5: Record the baseline image size.** Build `release` on the starting commit (background) and write the size of `~/.pio-build/album-display/release/firmware.bin` (inside WSL) into a new `docs/acceptance-off-mode-clock.md` under "Image size: baseline".
- [ ] **Step 6: Commit** `feat(tools): clock golden frames and thumbnails from the look reference`.

### Task 2: Clock settings in the firmware

**Files:**
- Create: `firmware/src/core/clock_face.h`
- Modify: `firmware/src/core/settings.h`, `firmware/src/core/settings.cpp`
- Test: `firmware/test/test_settings/test_main.cpp`

**Interfaces:**
- Produces (`clock_face.h`):
```cpp
enum class ClockFace : uint8_t { Flip, Record, Tape, Hifi, Sunset };
constexpr int CLOCK_FACE_COUNT = 5;
const char* clockFaceName(ClockFace f);                    // "flip", "record", "tape", "hifi", "sunset"
bool clockFaceFromName(const char* name, ClockFace& out);  // false for anything else (inline, header-only)
```
- Produces (`settings.h`):
```cpp
struct ClockSettings {
  bool enabled = false;
  uint8_t brightness = 8;  // 1-100, same scale as Settings::brightness
  ClockFace face = ClockFace::Flip;
  bool hour24 = false;
};
struct Settings { uint8_t brightness; std::string tz; Schedule schedule; ClockSettings clock; };
```
- `settingsFromJson(json, out, error)`: when `clock` is absent or `null`, the result's clock is `out.clock` as it was on entry. When present it must be an object with boolean `enabled`, integer `brightness` 1–100, string `face` naming a face and boolean `hour24`; otherwise `error = "clock needs enabled, brightness 1-100, a known face and hour24"` and `out` is untouched. `settingsToJson` always writes `clock` with all four fields.

- [ ] **Step 1: Write the failing tests** in `test_settings`:
  - `test_clock_defaults_round_trip`: `settingsToJson(defaultSettings())` contains `"clock":{"enabled":false,"brightness":8,"face":"flip","hour24":false}`; parsing it back gives those values.
  - `test_clock_round_trip_values`: enabled true, brightness 30, face `sunset`, hour24 true survive `toJson` → `fromJson`.
  - `test_clock_absent_keeps_current`: `out` starts with clock `{true, 30, Tape, true}`; parse release 11's shape `{"brightness":60,"tz":"UTC0","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null}}` → returns true, `out.brightness == 60`, `out.clock` still `{true, 30, Tape, true}`. Same with `"clock":null` added.
  - `test_clock_rejects_bad_values`: each of brightness 0, brightness 101, face `"neon"`, a missing `hour24`, and `"clock":5` returns false, sets the error text above and leaves `out` (brightness and clock) untouched.
- [ ] **Step 2: Run** `pio test -e native -f test_settings`. Expected: the four new tests fail to compile or fail.
- [ ] **Step 3: Implement** the header and the parsing and writing.
- [ ] **Step 4: Run** `pio test -e native -f test_settings`. Expected: all pass, the eight existing tests included.
- [ ] **Step 5: Commit** `feat(fw): clock settings inside the settings JSON`.

### Task 3: When the clock owns the panel, fade, pacing, cover gate

**Files:**
- Create: `firmware/src/core/clock_policy.h`, `firmware/src/core/clock_policy.cpp`
- Test: `firmware/test/test_clock_policy/test_main.cpp`

**Interfaces:**
- Produces:
```cpp
constexpr uint32_t CLOCK_FADE_IN_MS = 800, CLOCK_FADE_OUT_MS = 400, CLOCK_PREVIEW_MS = 10000;
constexpr uint8_t CLOCK_MIN_BRIGHTNESS_PCT = 1;  // may be raised by the Task 6 device check

struct ClockPanelInputs {
  bool enabled = false, previewing = false, powerOn = false, clockSynced = false;
  bool setupMode = false, showOwns = false, updateActive = false, bootCoverDone = false;
};
// Someone else has the panel (setup code, setup show, update): the clock leaves at once and touches nothing.
bool clockTaken(const ClockPanelInputs& in);   // setupMode || showOwns || updateActive
// (previewing || (enabled && !powerOn)) && clockSynced && bootCoverDone && !clockTaken(in)
bool clockWanted(const ClockPanelInputs& in);

class ClockRun {
 public:
  enum class Event { None, Started, Ended };  // Ended: a fade-out finished; the caller blanks the panel at brightness 0
  Event step(uint32_t nowMs, bool wanted, bool taken);
  void drop();                          // leave at once, no event (a cover or an update takes the panel)
  bool owns() const;                    // fading in, showing or fading out
  bool fading(uint32_t nowMs) const;
  uint8_t fade(uint32_t nowMs) const;   // 0-255; 0 when not owning
};

uint32_t clockFrameMs(uint8_t second, bool fading);  // 33 when second < 3 or fading, else 66
uint8_t clockBrightnessPct(uint8_t setting);         // max(setting, CLOCK_MIN_BRIGHTNESS_PCT), capped at 100

enum class CoverGate { Free, EndsPreview, Hidden };
// Free: the clock does not own the panel. EndsPreview: a preview is showing; it ends and the cover is drawn.
// Hidden: the clock shows because the display is off; the cover is not drawn now.
CoverGate coverGate(bool clockOwns, bool previewing, bool powerOn);  // owns && previewing && powerOn -> EndsPreview; owns -> Hidden
```
- `ClockRun` rules. Idle and `wanted && !taken` → fading in from 0, `Started`. Owning and `taken` → Idle, `None`. Showing and `!wanted` → fading out from the current level, taking `CLOCK_FADE_OUT_MS × level / 255`. Fading out and `wanted` again → fading in from the current level (no jump). Fade-out complete → Idle, `Ended`. A fade constant of 0 means a cut (level jumps; `Ended` on the same step). All time comparisons are `uint32_t` differences.

- [ ] **Step 1: Write the failing tests:**
  - `test_wanted_truth_table`: base `{enabled, !powerOn, synced, bootCoverDone}` → wanted. Then each single change makes it not wanted: `enabled=false`; `powerOn=true`; `clockSynced=false`; `bootCoverDone=false`; `setupMode=true`; `showOwns=true`; `updateActive=true`. With `previewing=true`: wanted with `enabled=false` and with `powerOn=true`; not wanted with `clockSynced=false` or `updateActive=true`.
  - `test_fade_in`: `step(1000, true, false)` → `Started`, `fade(1000) == 0`, `fade(1400)` is 127 or 128, `fade(1800) == 255`, `fade(5000) == 255`, `owns()`.
  - `test_fade_out_then_ended`: after a full fade-in, `step(10000, false, false)` → `None`, `owns()`, `fade(10200)` is 127 or 128; `step(10399, false, false)` → `None`; `step(10400, false, false)` → `Ended`, `!owns()`, `fade == 0`.
  - `test_taken_leaves_at_once`: showing, `step(t, true, true)` → `None`, `!owns()`; the next `step(t+1, false, false)` → `None` (no late `Ended`).
  - `test_wanted_again_during_fade_out`: leave at 10000, at 10200 `step(10200, true, false)` → `fade(10200)` equals the level just before (127 or 128, no jump) and reaches 255 by 10200 + 400.
  - `test_drop`: showing, `drop()` → `!owns()`, and the next `step(t, false, false)` → `None`.
  - `test_millis_wrap`: `step(0xFFFFFF00u, true, false)`; `fade(0xFFFFFF00u + 400)` (wrapped) is 127 or 128; `fade(0xFFFFFF00u + 800) == 255`.
  - `test_frame_pacing`: `clockFrameMs(0,false)==33`, `(2,false)==33`, `(3,false)==66`, `(30,true)==33`.
  - `test_brightness_floor`: `clockBrightnessPct(0)==CLOCK_MIN_BRIGHTNESS_PCT`, `(8)==8`, `(200)==100`.
  - `test_cover_gate`: `(false,*,*)` → `Free`; `(true,true,true)` → `EndsPreview`; `(true,false,false)` and `(true,true,false)` → `Hidden`.
- [ ] **Step 2: Run** `pio test -e native -f test_clock_policy`. Expected: fails (no such header).
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** it again. Expected: all pass.
- [ ] **Step 5: Commit** `feat(fw): rules for when the clock owns the panel`.

### Task 4: Drawing kit, the renderer and the Flip face

**Files:**
- Create: `firmware/src/core/clock_draw.h`, `clock_draw.cpp`, `clock_render.h`, `clock_render.cpp`, `clock_face_flip.cpp`
- Test: `firmware/test/test_clock_render/test_main.cpp`

**Interfaces:**
- Consumes: `ClockFace` (Task 2); golden files (Task 1).
- Produces (`clock_render.h`):
```cpp
namespace clock_render {
constexpr int W = 64, H = 64;
struct Scene {
  ClockFace face = ClockFace::Flip;
  uint8_t hour = 0;       // 0-23, local
  uint8_t minute = 0, second = 0;
  uint16_t ms = 0;        // 0-999
  uint8_t weekday = 0;    // 0 = Sunday
  uint8_t day = 1;        // day of month
  bool hour24 = false;
  uint8_t fade = 255;     // 255 = full, 0 = black; out = (v * (fade + 1)) >> 8, as show_render does
};
// Writes row y (0..63) as 64 RGB triples into rgb[192]. Pure: the same Scene always gives the same row.
void renderRow(const Scene& s, int y, uint8_t* rgb);

// The four digit positions, -1 = blank (12-hour, hour below 10). 12-hour: 0 and 12 show 12.
void timeDigits(uint8_t hour, uint8_t minute, bool hour24, int8_t out[4]);
// The same for the minute before (hour, minute), wrapping the hour and the day.
void prevTimeDigits(uint8_t hour, uint8_t minute, bool hour24, int8_t out[4]);
}
```
- Produces (`clock_draw.h`, internal to the faces): a row target (`y` and the 192-byte row) and row-clipped equivalents of the reference's helpers: `set`, `add`, `rect`, `rrect`, `disc`, `line`, `text` (the 3×5 font), `digitMask`/`drawDigit` (block and segment styles) and `rollDigit`; plus a `FaceTime` struct holding what the reference's context holds (`sm`, `sh`, `frac`, `dayMs`, digits and previous digits, `pm`, `sideSec`, the weekday-and-day text). Each face is `void draw<Face>(Row&, const FaceTime&)`. A face not yet written draws nothing (black). Each face keeps every level and position it depends on in one block of constants at the top of its file.
- The reference function for this task is `faceFlip` (and `flapImg`, `drawFlap`, `change`, `lead`).

- [ ] **Step 1: Write the failing tests:**
  - `test_time_digits`: `timeDigits(18,7,false)` → `{-1,6,0,7}`; `(0,5,false)` → `{1,2,0,5}`; `(12,0,false)` → `{1,2,0,0}`; `(7,5,true)` → `{0,7,0,5}`; `(0,0,true)` → `{0,0,0,0}`.
  - `test_prev_time_digits`: `prevTimeDigits(0,0,true)` → `{2,3,5,9}`; `(1,0,false)` → `{1,2,5,9}`; `(10,0,false)` → `{-1,9,5,9}`; `(13,0,false)` → `{1,2,5,9}`; `(18,7,false)` → `{-1,6,0,6}`.
  - A helper `expectGolden(face, name, scene)` that renders all 64 rows, loads `clock/<face>_<name>.rgb` (prefixes `test/fixtures/` and `firmware/test/fixtures/`, as `test_spotify_parse` does) and fails with the worst pixel's position and both values if any channel differs by more than 4.
  - `test_flip_steady`, `test_flip_hour`, `test_flip_noon`, `test_flip_h24`: the four cases from Task 1's table.
  - `test_fade_scales_every_pixel`: render `flip_steady` at fade 255 and at fade 128; every channel at 128 equals `(v255 * 129) >> 8`. At fade 0 every byte is 0.
  - `test_row_out_of_range_is_ignored`: `renderRow(s, -1, buf)` and `(s, 64, buf)` leave a canary-filled buffer unchanged.
  - `test_unwritten_face_is_black`: `face = Sunset` (until Task 10) renders all zeros. (Task 10 deletes this test.)
- [ ] **Step 2: Run** `pio test -e native -f test_clock_render`. Expected: fails.
- [ ] **Step 3: Implement** the kit, `renderRow` and Flip. Float or integer maths is your choice; the golden tolerance is the judge.
- [ ] **Step 4: Run** it again. Expected: all pass. Then `pio test -e native` (everything). Expected: all pass.
- [ ] **Step 5: Commit** `feat(fw): clock renderer and the Flip face`.

### Task 5: The clock on the real panel (wiring)

**Files:**
- Create: `firmware/src/hw/off_clock_hw.h`, `firmware/src/hw/off_clock_hw.cpp`
- Modify: `firmware/src/hw/wallclock.h/.cpp`, `firmware/src/main.cpp`, `firmware/src/hw/web_api.cpp`, `firmware/src/hw/spotify_task.cpp`, `firmware/src/hw/ota.cpp`, `firmware/src/hw/setup_show_hw.h/.cpp`, `firmware/src/core/api_json.h/.cpp`, `docs/api.md`
- Test: `firmware/test/test_api_json/test_main.cpp`

**Interfaces:**
- Consumes: Tasks 2–4.
- Produces (`wallclock.h`):
```cpp
struct LocalTime { bool synced; uint8_t hour, minute, second; uint16_t ms; uint8_t weekday, day; };
LocalTime localNow();   // synced false (other fields 0) until the clock is set
```
- Produces (`setup_show_hw.h`): `bool busy();` true while the show is neither Idle nor Done or a replay is on.
- Produces (`off_clock_hw.h`):
```cpp
namespace off_clock_hw {
void begin(SharedState& state);
// Main loop, every pass, after setup_show_hw::loop. Returns true while the clock owns the panel.
bool loop(uint32_t nowMs, bool showOwns, bool setupMode);
bool owns();                       // any task, any lock
enum class Preview { Started, Busy, ClockNotSet };
Preview startPreview();            // main loop task (web handler)
// Spotify task, panel::Lock held, just before it would draw a cover. Free: draw as today. EndsPreview: the
// preview has been ended and the panel set to brightness 0; draw, then call coverDrawn(). Hidden: do not draw.
CoverGate beforeCover();
void coverDrawn();                 // panel::Lock held: sets the cover brightness if the power decision is on
void onUpdateStarted();            // an update is starting: leave at once, blank, brightness as tick() would set it
}
```
- Module state is read and written only under `panel::Lock`, except an atomic mirror for `owns()`.
- `GET /state` gains `"clockShowing": <off_clock_hw::owns()>` (`DisplayState::clockShowing`, default false).

- [ ] **Step 1: Write the failing test** in `test_api_json`: `test_state_has_clock_showing`: a `DisplayState` with `clockShowing = true` serialises with `"clockShowing":true`; the default serialises `"clockShowing":false`.
- [ ] **Step 2: Run** `pio test -e native -f test_api_json`. Expected: fails.
- [ ] **Step 3: Implement `clockShowing`** in `api_json` and fill it in `handleState`. Run the test. Expected: pass.
- [ ] **Step 4: Implement `wallclock::localNow()`** (`gettimeofday` + `localtime_r`; synced by the same rule as `now()`) and `setup_show_hw::busy()`.
- [ ] **Step 5: Implement `off_clock_hw`.** `loop()` under `panel::Lock`: build `ClockPanelInputs` from the settings (`clock.enabled`), its own preview deadline, `lastPower.on || setup_show_hw::forcesOn()`, `localNow().synced`, the two parameters, `update_receiver::active() || ota::uploading()`, and `bootCoverDone`; call `ClockRun::step`. While owning and a frame is due (`clockFrameMs`), draw with `panel::drawFrame` from a `clock_render::Scene` built from `localNow()`, the settings and `fade()`. On entry the first frame is drawn before the brightness is changed to `clockBrightnessPct(settings.clock.brightness)`. On `Ended`: `panel::setBrightnessPct(0)` then `panel::blank()` (the next `tick()` repaints). On leaving because the panel was taken: touch nothing. A preview that reaches its deadline simply stops being wanted. Log state changes on one line each (`clock: showing flip 8%`, `clock: preview`, `clock: off`), never per frame.
- [ ] **Step 6: Wire the main loop.** `tick()` stores its `setupMode` in a file-static; `loop()` calls `off_clock_hw::loop(now, showOwns, thatSetupMode)` after `setup_show_hw::loop`, passes `showOwns || clockOwns` to `tick()` and uses the 1 ms loop delay while either owns. `spotify_task::setShowRunning` still gets `showOwns` only. `off_clock_hw::begin(gState)` in `setup()` beside the show's.
- [ ] **Step 7: Guard the other draw paths.** In `spotify_task.cpp` `showCover`: after `presentCover` declines, take the lock, call `beforeCover()`; `Hidden` publishes the cover state without `draw565`; `EndsPreview` draws then calls `coverDrawn()`. In `web_api.cpp` (where `setup_show_hw::onUpdateStarted()` is called before `showUpdateProgress(0)`) and in `ota.cpp` beside the same call: call `off_clock_hw::onUpdateStarted()`. List every `panel::` call outside `panel.cpp` (`git grep -n "panel::" -- firmware/src`) in the commit message with how each is covered while the clock owns the panel.
- [ ] **Step 8: Add `POST /clock/preview`** to `web_api.cpp`: needs the device key; `Started` → `204`; `Busy` (the setup hotspot is up, `setup_show_hw::busy()`, or an update is active) → `409 {"error":"busy"}`; `ClockNotSet` → `409 {"error":"clock_not_set"}`.
- [ ] **Step 9: Add the clock to the bench build.** Under `SHOW_BENCH` in `main.cpp`, time 60 frames of each face (the unwritten ones are trivially fast for now) and print `bench: clock <face> avg … ms max … ms`.
- [ ] **Step 10: Update `docs/api.md`**: `clock` in both settings rows (with the "left out or null keeps the stored values" rule), `clockShowing` in `GET /state`, a `POST /clock/preview` row and a short "Clock when off" section (when it shows, preview, the two `409`s).
- [ ] **Step 11: Verify.** `pio test -e native` → all pass. Add a `static_assert` in `off_clock_hw.cpp` that the module's state struct is under 256 bytes. Build `release`, then `esp32dev` (background) → both `pio exit 0`. Write the `release` image size into `docs/acceptance-off-mode-clock.md` under "Image size: Flip only".
- [ ] **Step 12: Commit** `feat(fw): the clock takes the panel when the display is off`.

### Task 6: Early device check (controller with the owner)

**Files:**
- Modify: `docs/acceptance-off-mode-clock.md`; possibly `firmware/src/core/clock_policy.h`, `clock_face_flip.cpp`, `settings.h`

This task is done by the controller with the owner; nothing is flashed without the owner's say on the method (as for the setup show). The clock is switched on with `PUT /settings` and seen at any hour with `POST /clock/preview`.

- [ ] **Step 1:** In a dark room, Flip at 1 %, 3 %, 8 % and 30 %: are the cream digits, the flap cards, the dim stripe track and the three stripe colours distinct? Record what is and is not visible at each level.
- [ ] **Step 2:** The 800 ms fade in and 400 ms fade out at 3 % and 8 %: smooth, stepped, or invisible? Record.
- [ ] **Step 3:** Off by schedule, off and on by hand, option off and on, a preview with the display on: any flash of the wrong picture? Record.
- [ ] **Step 4:** Bench build (`-DSHOW_BENCH`): record the Flip frame time against the 20 ms budget.
- [ ] **Step 5: Decide and write down** under "Decisions from the early check": the lowest brightness that holds (sets `CLOCK_MIN_BRIGHTNESS_PCT`), the default brightness (`ClockSettings::brightness`), the darkest pixel level a face may rely on, and whether the fade stays (else both fade constants become 0). Apply them, update the affected tests' expected values, run `pio test -e native`, commit `fix(fw): clock levels from the first look on the panel`.

Tasks 7–10 and 13 read "Decisions from the early check" before they start.

### Task 7: The Long player face

**Files:**
- Create: `firmware/src/core/clock_face_record.cpp`
- Test: `firmware/test/test_clock_render/test_main.cpp`

**Interfaces:**
- Consumes: the drawing kit and `FaceTime` (Task 4); `show_tables::RADIUS4` and `ANGLE` are available for per-pixel radius and angle.
- Reference function: `faceRecord`.

- [ ] **Step 1: Write the failing tests** `test_record_steady`, `test_record_hour`, `test_record_noon`, `test_record_h24` with `expectGolden`.
- [ ] **Step 2: Run** `pio test -e native -f test_clock_render`. Expected: the four fail (black frame).
- [ ] **Step 3: Implement** `drawRecord`.
- [ ] **Step 4: Run** it again. Expected: all pass.
- [ ] **Step 5: Commit** `feat(fw): Long player clock face`.

### Task 8: The Mixtape face

**Files:**
- Create: `firmware/src/core/clock_face_tape.cpp`
- Test: `firmware/test/test_clock_render/test_main.cpp`

**Interfaces:**
- Reference function: `faceTape`. The reference draws the cassette into a second buffer and resamples it for the turn-over; the port has no second buffer, so it maps each output pixel back to its source column instead.

- [ ] **Step 1: Write the failing tests** `test_tape_steady`, `test_tape_hour`, `test_tape_noon`, `test_tape_h24`.
- [ ] **Step 2: Run.** Expected: the four fail.
- [ ] **Step 3: Implement** `drawTape`.
- [ ] **Step 4: Run.** Expected: all pass.
- [ ] **Step 5: Commit** `feat(fw): Mixtape clock face`.

### Task 9: The Hi-fi face

**Files:**
- Create: `firmware/src/core/clock_face_hifi.cpp`
- Test: `firmware/test/test_clock_render/test_main.cpp`

**Interfaces:**
- Reference function: `faceHifi`. The meters' slow drift reads `dayMs` (milliseconds since local midnight, Task 1), which `FaceTime` carries.

- [ ] **Step 1: Write the failing tests** `test_hifi_steady`, `test_hifi_hour`, `test_hifi_noon`, `test_hifi_h24`.
- [ ] **Step 2: Run.** Expected: the four fail.
- [ ] **Step 3: Implement** `drawHifi`.
- [ ] **Step 4: Run.** Expected: all pass.
- [ ] **Step 5: Commit** `feat(fw): Hi-fi clock face`.

### Task 10: The Sunset face, and the size and speed check

**Files:**
- Create: `firmware/src/core/clock_face_sunset.cpp`
- Modify: `firmware/test/test_clock_render/test_main.cpp`, `docs/acceptance-off-mode-clock.md`

**Interfaces:**
- Reference function: `faceSunset`. The stripes' outward flow is `dayMs / 1000 × 1.2` pixels (Task 1 made the reference use `dayMs`); it jumps once at midnight, which is accepted.

- [ ] **Step 1: Write the failing tests** `test_sunset_steady`, `test_sunset_hour`, `test_sunset_noon`, `test_sunset_h24`; delete `test_unwritten_face_is_black`.
- [ ] **Step 2: Run.** Expected: the four fail.
- [ ] **Step 3: Implement** `drawSunset`.
- [ ] **Step 4: Run** `pio test -e native`. Expected: everything passes.
- [ ] **Step 5: Build** `release` then `esp32dev` (background). Write the `release` image size under "Image size: all five faces" and the growth over the baseline. Expected: growth at most 48 KB (49,152 bytes). If it is over, stop and report with the sizes of the object files (`pio run -t size` output) before changing anything.
- [ ] **Step 6: Commit** `feat(fw): Sunset clock face`.

### Task 11: App model, API call, carrying `clock` through, status wording

**Files:**
- Modify: `android/app/src/main/java/com/albumdisplay/app/api/ApiModels.kt`, `api/DisplayApi.kt`, `schedule/ScheduleViewModel.kt`, `setup/SetupViewModel.kt`, `domain/StatusText.kt`, `home/HomeViewModel.kt`
- Test: `android/app/src/test/java/com/albumdisplay/app/api/ApiModelsTest.kt`, `api/DisplayApiTest.kt`, `schedule/ScheduleViewModelTest.kt`, `setup/SetupViewModelTest.kt`, `domain/StatusTextTest.kt`

**Interfaces:**
- Produces:
```kotlin
@Serializable data class ClockSettings(val enabled: Boolean, val brightness: Int, val face: String, val hour24: Boolean)
@Serializable data class Settings(val brightness: Int, val tz: String, val schedule: Schedule, val clock: ClockSettings? = null)
// DisplayState gains: val clockShowing: Boolean = false
suspend fun DisplayApi.clockPreview(): ApiResult<Unit>   // POST clock/preview, no body, 204; sent once, never re-sent
fun statusText(power: PowerState, now: LocalTime, clockShowing: Boolean = false): String
```
- `statusText`: when `!power.on && clockShowing`, the text it returns today gets `", showing the clock"` appended (for example `Off until 07:00, showing the clock`). Otherwise unchanged.

- [ ] **Step 1: Write the failing tests:**
  - `ApiModelsTest.settingsWithClockRoundTrip`: decode `{"brightness":60,"tz":"UTC0","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null},"clock":{"enabled":true,"brightness":8,"face":"tape","hour24":false}}` → `clock == ClockSettings(true, 8, "tape", false)`; encoding it again contains the same `clock` object.
  - `ApiModelsTest.settingsWithoutClockDecodes`: release 11's shape decodes with `clock == null` and encodes with `"clock":null`.
  - `ApiModelsTest.stateClockShowingDefaultsFalse`: a state body without the field gives `false`; with `"clockShowing":true` gives `true`.
  - `DisplayApiTest.clockPreviewPosts`: the request is `POST /clock/preview` with the device key header; `204` → `Ok`; `409` → not `Ok`.
  - `ScheduleViewModelTest.saveKeepsClock` and `SetupViewModelTest.scheduleStepKeepsClock`: the display's settings hold a `clock` object; after a save the recorded `PUT /settings` body contains the same `clock` object.
  - `StatusTextTest`: off by schedule until 07:00 with `clockShowing = true` → `Off until 07:00, showing the clock`; `clock_not_synced` with `false` → unchanged; on with `true` → unchanged.
- [ ] **Step 2: Run** `./gradlew :app:testDebugUnitTest`. Expected: the new tests fail.
- [ ] **Step 3: Implement.** `ScheduleViewModel` writes `fresh.copy(tz = …, schedule = …)`; `SetupViewModel` keeps the fetched `clock` (null if the fetch failed); `HomeViewModel` passes `s.clockShowing` to `statusText`.
- [ ] **Step 4: Run** `./gradlew :app:testDebugUnitTest :app:verifyPaparazziDebug`. Expected: all pass, no snapshot changed.
- [ ] **Step 5: Commit** `feat(app): clock settings in the model and kept on every save`.

### Task 12: The clock card's view model

**Files:**
- Create: `android/app/src/main/java/com/albumdisplay/app/settings/ClockViewModel.kt`
- Test: `android/app/src/test/java/com/albumdisplay/app/settings/ClockViewModelTest.kt`

**Interfaces:**
- Consumes: Task 11.
- Produces:
```kotlin
/** face is the wire name. error is shown inside the card. */
data class ClockUi(val enabled: Boolean, val face: String, val brightness: Int, val hour24: Boolean, val error: String? = null)

class ClockViewModel(
    private val apiProvider: suspend () -> DisplayApi?,
    dispatcher: CoroutineDispatcher = Dispatchers.Main.immediate,
    private val clock: () -> Long = System::currentTimeMillis,
    private val throttleMs: Long = 150,
) : ViewModel() {
    constructor(repo: DisplayRepository) : this({ repo.api() })
    /** null until read, and when the display's settings have no clock (older display firmware): no card. */
    val ui: StateFlow<ClockUi?>
    fun refresh(): Job
    fun setEnabled(on: Boolean): Job
    fun setFace(face: String): Job
    fun setHour24(on: Boolean): Job
    fun onBrightnessDrag(v: Int)
    fun onBrightnessRelease()
}
```
- Every change is read-modify-write: `getSettings()`, copy with the new `clock`, `putSettings()`. The control shows the new value at once. On success `clockPreview()` is called and its result ignored. On failure the control goes back to the value last known saved and `error` is `SettingsMessages.UNREACHABLE`; the next success clears it. The slider follows the home brightness slider: values 1–100 (the lower bound is the early check's decision), one sender coroutine, at most one save in flight, always the newest value, at least `throttleMs` between sends while dragging, the last value sent on release.

- [ ] **Step 1: Write the failing tests** (MockWebServer, as `SettingsViewModelTest` does):
  - `refreshReadsClock`: settings with a clock → `ui` has its values. `refreshWithoutClockIsNull`: release 11's shape → `ui.value == null`, and no `clock/preview` request is ever sent.
  - `setFaceSavesAndPreviews`: requests in order `GET /settings`, `PUT /settings` whose body has `"face":"sunset"` and unchanged brightness, tz and schedule, then `POST /clock/preview`.
  - `setEnabledFailurePutsItBack`: the `PUT` answers 500 → `ui.enabled` is false again, `error == SettingsMessages.UNREACHABLE`, no preview request.
  - `previewFailureIsSilent`: preview answers 409 → `ui.error == null`.
  - `dragSendsNewestOnly`: drag 10, 20, 30, 40 with the first `PUT` held open, then release → at most two `PUT`s in total and the last one carries brightness 40; never two in flight at once.
  - `dragFailurePutsSliderBack`: the `PUT` after release answers 500 → `ui.brightness` is the value from the last refresh.
- [ ] **Step 2: Run** `./gradlew :app:testDebugUnitTest --tests "*ClockViewModelTest"`. Expected: fails (no class).
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** it again, then the whole unit test task. Expected: all pass.
- [ ] **Step 5: Commit** `feat(app): view model for the clock card`.

### Task 13: The "Clock when off" card on the Settings screen

**Files:**
- Create: `android/app/src/main/java/com/albumdisplay/app/settings/ClockCard.kt`
- Modify: `android/app/src/main/java/com/albumdisplay/app/ui/vinyl/VinylControls.kt`, `home/HomeScreen.kt`, `settings/SettingsScreen.kt`, `nav/AppNav.kt`
- Test: `android/app/src/test/java/com/albumdisplay/app/settings/SettingsSnapshotTest.kt` (and new snapshot images)

**Interfaces:**
- Consumes: `ClockUi`, `ClockViewModel` (Task 12); the five `R.drawable.clock_*` thumbnails (Task 1).
- Produces:
```kotlin
// VinylControls.kt: the home screen's chunky slider, moved here unchanged in look.
@Composable fun VinylSlider(value: Int, range: IntRange, description: String, onDrag: (Int) -> Unit, onRelease: () -> Unit)

object ClockText {
    const val TITLE = "Clock when off"
    const val BODY = "Shows a clock on the display while it is off. Each change shows on the display for a few seconds."
    const val BRIGHTNESS = "Clock brightness"
    const val HOUR24 = "24-hour time"
    val FACES = listOf("flip" to "Flip", "record" to "Long player", "tape" to "Mixtape", "hifi" to "Hi-fi", "sunset" to "Sunset")
}

@Composable fun ClockCard(
    ui: ClockUi, onEnabled: (Boolean) -> Unit, onFace: (String) -> Unit,
    onBrightnessDrag: (Int) -> Unit, onBrightnessRelease: () -> Unit, onHour24: (Boolean) -> Unit,
)
```
- Card, top to bottom, in a `VinylCard`: `SwitchRow(ClockText.TITLE, …)`; the body text; a horizontally scrolling row of the five faces, each a 72 dp thumbnail (drawn with `FilterQuality.None`) with its name under it, the chosen one ringed in the theme's primary colour, each at least 48 dp to touch and labelled for screen readers with its name and "selected" when chosen; "Clock brightness" with the percent at the right and the `VinylSlider`; `SwitchRow(ClockText.HOUR24, …)`; the error text in the error colour when set. Face, brightness and 24-hour stay usable with the main switch off. A face name the app does not know leaves none ringed.
- `SettingsContent` gains `clock: ClockUi? = null` and the five callbacks with empty defaults (as `phoneLink` has); the card sits after the notice text and before the "Re-link Spotify" card, only when `clock` is given. `SettingsScreen` gets the `ClockViewModel`, calls `refresh()` where it refreshes the settings view model, and `AppNav` creates it beside `SettingsViewModel` with `graph.repository`.

- [ ] **Step 1: Move the slider.** `VinylSlider` in `VinylControls.kt`; `HomeScreen` uses it with range `0..100` and description `"Brightness"`. Run `./gradlew :app:verifyPaparazziDebug`. Expected: passes with no image changed.
- [ ] **Step 2: Add snapshot tests** to `SettingsSnapshotTest`: `clockOffLight` (`ClockUi(false, "flip", 8, false)`), `clockOnLight` (`ClockUi(true, "tape", 30, true)`), `clockOnDark` (the same, dark theme), `clockErrorLight` (with `error = SettingsMessages.UNREACHABLE`).
- [ ] **Step 3: Run** `./gradlew :app:verifyPaparazziDebug`. Expected: the four fail (no card, no images).
- [ ] **Step 4: Implement** the card and the wiring.
- [ ] **Step 5: Record and check.** `./gradlew :app:recordPaparazziDebug`, then look at the four new images: the card matches the description above, text meets the existing contrast rule (4.5:1 body, 3:1 large text and controls; `ContrastTest` shows how the theme is checked). `git status` shows only the four new images added and none of the existing ones changed.
- [ ] **Step 6: Run** `./gradlew :app:testDebugUnitTest :app:verifyPaparazziDebug :app:assembleDebug`. Expected: all pass.
- [ ] **Step 7: Commit** `feat(app): Clock when off card on the Settings screen`.

### Task 14: Device acceptance (controller with the owner)

**Files:**
- Modify: `docs/acceptance-off-mode-clock.md`

Record each result with the date. A failure is fixed in the task that owns the code, then re-checked.

- [ ] **Step 1: Each face** at the lowest allowed brightness, 3 %, 8 %, 30 % and 100 %: colours distinct, dim parts visible, digits readable across the room. Tune only the constants block at the top of the face's file; regenerate nothing (a tuned level is a deliberate difference from the reference: update the reference's constant to match, regenerate the goldens, re-run the host tests).
- [ ] **Step 2: Animations** on each face at the minute, the hour and (Mixtape) noon: smooth, no tearing.
- [ ] **Step 3: No wrong picture, ever**: off by schedule; off and on by hand; the option off and on while off; a face change while showing; a preview with the display on, and a new album arriving during it; start-up at night (dark until the time is known, then the clock); Wi-Fi away for ten minutes while off; a firmware update sent while off (dark, then the new firmware; with a bad file, the clock comes back).
- [ ] **Step 4: From the app**: the card appears, each control saves and previews, the home screen says the clock is showing, and saving the schedule or the home brightness leaves the clock settings alone.
- [ ] **Step 5: Budgets**: bench frame times for all five faces (at most 20 ms); image growth (at most 48 KB, from Task 10); lowest free 8-bit heap from `GET /state` after one night of clock and a morning of covers, against the same figure noted before the clock was switched on.
- [ ] **Step 6: Commit** `docs: clock when off acceptance record`.
