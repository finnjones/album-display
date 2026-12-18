# Setup Show Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** After the setup QR is scanned, the display plays a record-player show tied to real setup events (code swirls into a record, spins while joining Wi-Fi, gold pulse when online, needle drop on Spotify link, first cover slides in like a sleeve), then stays lit for 2 minutes.

**Architecture:** Two pure modules in `firmware/src/core/`: a renderer that turns a small `Scene` struct into one row of pixels, and a `Show` state machine that turns time and events into a `Scene`. A thin device layer runs the state machine from the main loop, draws a frame about every 33 ms into the panel's back buffer, and borrows the Spotify task's cover pixels for the sleeve slide. No new task, no heap, no stored frames.

**Tech Stack:** ESP32 (no PSRAM), Arduino-ESP32 3.3.13 via pioarduino, `ESP32-HUB75-MatrixPanel-DMA` 3.1.3 (64×64, 8-bit, double-buffered), FreeRTOS, C++17, Unity native tests, Python 3 (stdlib) for one table generator.

**Spec:** `docs/superpowers/specs/2026-12-10-setup-show-design.md` (approved by the owner 2026-12-11). Look reference: `docs/superpowers/specs/2026-12-10-setup-show-reference.html`; its `renderA(t, fb)` function is the authority for shapes, colours and motion. Read both before any task.

## Global Constraints

- Placeholders: `<worktree>` is this branch's checkout (`claude/qr-setup-animations-d7675d`); `~/.platformio` is the PlatformIO home. The repo is public: never write a real home path into a committed file.
- Never open, print, grep or commit `firmware/include/secrets.h`. Search the firmware tree with `git grep` (tracked files only), never a recursive file search. Setup codes, Wi-Fi details, tokens and the device key never appear in a log line.
- The show allocates nothing from the heap, keeps no copy of a frame, and adds no task, queue or semaphore. Static RAM for its state under 256 bytes. Constant tables live in flash, 16 KB at most.
- The panel's double buffer and 8-bit colour depth stay as they are (`PANEL_DOUBLE_BUFFER 1`, `PANEL_COLOR_DEPTH_BITS 8`).
- Before the scan the QR is exactly what `panel::showSetupQr` draws today, still, at `SETUP_BRIGHTNESS_PCT` (10). Every cover after the first keeps the one-frame swap (`panel::draw565`), untouched.
- One frame (render plus draw) takes at most 20 ms on the device; target 30 frames a second, floor 20.
- `core/` is pure C++17 with no Arduino or ESP-IDF headers and is written test-first with Unity; `hw/` has no host tests and is proven by device builds and the device tasks.
- All durations, in ms: Swirl 2000; Joining minimum 1000, timeout 60000; Online 1100; Waiting timeout 600000; Needle drop 1400 (arm swing 700; label flash 500 and needle pulse 800, both starting at 600); Playing timeout 30000; Sleeve 2300; Lit 120000; Wind down 1500 to stop then 1000 reverse swirl; Fade out 1000; cover hand-off cap 6000. Record: one turn per 1800, reached by a linear ramp over 3000 from the start of Swirl.
- Commands. Native tests, from `firmware/`: `"~/.platformio/penv/Scripts/pio.exe" test -e native` (add `-f <test_dir>` for one suite). Device build (minutes; run in the background): `MSYS_NO_PATHCONV=1 wsl -d Debian -- bash "/mnt/c/<worktree>/tools/wsl_build.sh" run -e esp32dev` (and `-e release`).
- Device steps (Tasks 2, 7, 8) need the real display, powered from its 5 V supply, and the owner. The controller agrees with the owner how the build is flashed (USB, or `-e esp32dev_ota` with `ALBUM_OTA_PASS` set by the owner in their own shell) before the first one; implementers never read the password.
- Commit on this branch only; never push, merge, stash or switch branches. Messages follow the repo style (`feat(fw): …`, `test(fw): …`, `docs: …`) and end with the implementing model's `Co-Authored-By` line.

## Review Focus

1. **The phone retries quickly after a wrong Wi-Fi password**: new Wi-Fi details arrive while the record is still winding down. The show must restart from Swirl when Wind down ends, not drop the event and leave a still code while the display is joining. → Task 4, `test_creds_during_wind_down_restart_show`.
2. **The Spotify task gives up waiting (6 s) while the slide is on screen**, or an update or power command ends the show mid-slide: the main loop must never read the cover buffer after the Spotify task has freed it. → Task 4, `test_abandon_cover_in_sleeve_goes_lit` and `test_update_in_sleeve_drops_cover`; Task 6 states the locking rule that makes it safe.
3. **Saved brightness is 0 or below 10, or the app changes brightness mid-show**: the show still shows, at 10 % minimum, and follows a change on the next frame. → Task 3, `test_brightness_floor_and_follow`.
4. **A long wait crosses the millisecond clock's wrap, or runs for the full 10 minutes**: the record keeps turning without a jump and the timeout still fires. → Task 3, `test_angle_has_no_jump_over_ten_minutes`; Task 4, `test_waiting_times_out_across_millis_wrap`.
5. **The app's requests arrive while frames are being drawn** (status polls on the hotspot, `GET /info`, `POST /spotify`): answered as promptly as before, and a real setup completes first time. No host test can show this. → Task 2 measures frame time; Task 8 is the real setup.

## File Map

| Path | Responsibility |
|---|---|
| `tools/gen_show_tables.py` | writes the radius and angle tables |
| `firmware/src/core/show_tables.h` | generated: per-pixel radius and angle, constants in flash |
| `firmware/src/core/show_render.{h,cpp}` | `Scene` and `renderRow`: the look, pure |
| `firmware/src/core/setup_show.{h,cpp}` | `Show`: states, timings, events → `Scene`, brightness; pure |
| `firmware/src/hw/setup_show_hw.{h,cpp}` | runs `Show` from the main loop, draws frames, cover hand-off, replay |
| `firmware/src/hw/panel.{h,cpp}` | gains `drawFrame` |
| `firmware/src/hw/provisioning.{h,cpp}` | gains latched setup events |
| `firmware/src/main.cpp` | loop pacing; `tick()` yields the panel to the show |
| `firmware/src/hw/spotify_task.cpp`, `web_api.cpp`, `ota.cpp` | cover hand-off, poll gate, update and power hooks, dev replay route |
| `firmware/test/test_show_render/`, `test_setup_show/` | native tests |
| `docs/api.md`, `docs/acceptance-setup-show.md` | dev route note; device results |

---

### Task 1: The renderer (the look, pure)

**Files:**
- Create: `tools/gen_show_tables.py`, `firmware/src/core/show_tables.h` (generated, committed), `firmware/src/core/show_render.h`, `firmware/src/core/show_render.cpp`
- Test: `firmware/test/test_show_render/test_main.cpp`

**Interfaces:**
- Consumes: `setup_qr::layout`, `setup_qr::lit`, `setup_qr::setDark` (`core/setup_qr.h`).
- Produces (`core/show_render.h`, namespace `show_render`):

```cpp
// Everything the renderer needs to draw one frame. Plain numbers, no time.
struct Scene {
  uint16_t swirl = 0;     // 0 = exactly the setup code; 256 = the record with no code left   (reference: p1)
  uint16_t angle = 0;     // record rotation, 65536 per turn                                  (th)
  uint16_t arcHead = 0;   // joining arc head position, 65536 per turn                        (t * 5.2 rad)
  uint8_t arc = 0;        // joining arc strength, 0 = none                                   (smooth((u-1)/0.8))
  uint8_t ring = 0;       // gold status ring strength                                        (1 - onl/1.1)
  uint8_t pulse = 0;      // online pulse strength                                            (1 - onl/0.9)
  uint8_t pulseR4 = 0;    // online pulse radius from the centre, quarter pixels              (10 + onl*26)
  uint8_t arm = 0;        // tonearm: 0 = parked, 255 = on the record                         (armP)
  uint8_t flash = 0;      // label flash                                                      (1 - lnk/0.5)
  uint8_t tap = 0;        // needle pulse strength                                            (1 - lnk/0.8)
  uint8_t tapR4 = 0;      // needle pulse radius from the needle tip, quarter pixels          (lnk*26)
  uint8_t sleeve = 0;     // cover's leading edge: 0 = no cover, 65 = cover fills the panel   (edge)
  uint8_t fade = 255;     // 255 = full, 0 = black (multiplies every pixel)
};
struct Source {
  const uint8_t* qrBits;     // setup_qr bit array; may be null when swirl == 256
  int qrModules;
  const uint16_t* cover565;  // 64x64 row-major; may be null when sleeve == 0
};
constexpr int W = 64, H = 64;
// Writes row y (0..63) as 64 RGB triples into rgb[192].
void renderRow(const Scene& s, const Source& src, int y, uint8_t* rgb);
// RGB565 -> 8-bit RGB exactly as the panel driver's MatrixPanel_I2S_DMA::color565to888 does.
void rgb565to888(uint16_t c, uint8_t& r, uint8_t& g, uint8_t& b);
```

- Produces (`core/show_tables.h`, namespace `show_tables`): `inline constexpr uint8_t RADIUS4[64 * 64]` = `round(4 * hypot(x - 31.5, y - 31.5))` and `inline constexpr uint8_t ANGLE[64 * 64]` = `round(atan2(y - 31.5, x - 31.5) / 2π * 256) mod 256`, both indexed `y * 64 + x`.

- [ ] **Step 1: Write `tools/gen_show_tables.py`** (Python 3 stdlib; prints nothing but the output path) and run it to create `firmware/src/core/show_tables.h` with a "generated by tools/gen_show_tables.py, do not edit" first line.

- [ ] **Step 2: Write the failing tests** in `firmware/test/test_show_render/test_main.cpp`. Helpers: `frame(const Scene&, const Source&, uint8_t out[64*64*3])` calls `renderRow` for every row; `testQr(uint8_t bits[setup_qr::BITS_BYTES])` marks a fixed pattern dark at `modules = 25` (every module with `(x * 7 + y * 3) % 5 < 2`); `rec()` returns a `Scene` with `swirl = 256`.

```cpp
void test_tables_match_geometry() {           // spot checks of the generated header
  TEST_ASSERT_EQUAL_UINT8(3, show_tables::RADIUS4[31 * 64 + 31]);     // 0.707 px from the centre
  TEST_ASSERT_EQUAL_UINT8(122, show_tables::RADIUS4[31 * 64 + 62]);   // hypot(30.5, 0.5) * 4
  TEST_ASSERT_UINT8_WITHIN(1, 64, show_tables::ANGLE[62 * 64 + 31]);  // straight down = quarter turn
}
void test_swirl_zero_is_exactly_the_code() {  // every pixel: lit ? 255,255,255 : 0,0,0 per setup_qr::lit
void test_swirl_full_has_no_code_left() {     // frame with testQr bits == frame with all-zero bits == frame with qrBits = nullptr
void test_fade_zero_is_black() {              // rec() with fade = 0: all 12288 bytes are 0
void test_record_parts() {
  // rec(): spindle (31,31) is 0,0,0; label (28,31) is 217,98,43; mustard bar (36,31) is 224,165,38;
  // groove (46,31) has r > 0 and r >= g >= b; rim pixel (4,31) is 78,72,64; corner (0,0) is 0,0,0.
void test_label_turns_with_angle() {          // angle = 16384: (36,31) is no longer 224,165,38; angle = 0 and 65535 frames differ by < 40 pixels
void test_tonearm_positions() {               // arm = 0: (59,30) is 240,232,214 (headshell parked); arm = 255: (45,26) is 240,232,214 and (59,30) is not
void test_status_ring() {
  // arc = 255, arcHead = 31744 (just behind the pixel, as the reference's `da` runs): (1,31) is within 20 of
  // 217,98,43 with r > g > b. arc = 255, arcHead = 0: (1,31) is 0,0,0 (more than 1.7 rad from the head).
  // ring = 255: (1,31) is within 4 of 224,165,38. arc = 0, ring = 0: (1,31) is 0,0,0.
void test_sleeve_full_is_exactly_the_cover() {// sleeve = 65, cover565[i] = (uint16_t)(i * 2654435761u >> 16): every pixel == rgb565to888(cover565[i])
void test_sleeve_half() {
  // sleeve = 32: for x <= 30, pixel (x,y) == rgb565to888(cover565[y*64 + x + 32]); (31,y) is 255,244,226;
  // for x >= 32 the pixel equals the same pixel of the sleeve = 0 frame.
void test_rgb565_conversion() {               // 0xFFFF -> 255,255,255; 0x0000 -> 0,0,0; 0xF800 -> 255,0,0; 0x07E0 -> 0,255,0; 0x8410 -> 132,130,132
```

- [ ] **Step 3: Run** `pio test -e native -f test_show_render`. Expected: fails to compile (`show_render.h` not found).

- [ ] **Step 4: Implement `renderRow` and `rgb565to888` in `show_render.cpp`** as a port of the reference's `renderA` loop body, with each time term replaced by the `Scene` field named beside it in the struct above, the stand-in `qrLit` replaced by `setup_qr::lit`, and `fade` applied last. Use `show_tables` for radius and angle (no `sqrt` or `atan2` per pixel); the label's rotation needs one sine and cosine per frame, not per pixel. Put every colour level (label, bar, mark, groove ring values 16 and 40, glint 95, sheen 26, rim, arc, ring, arm, headshell, pivot, cream edge, pulse colours) in one named-constant block at the top of the file: Task 7 tunes them on the panel. Check `rgb565to888` against `color565to888` in the HUB75 library source under `~/.platformio` (or the build's libdeps) and match it bit for bit.

- [ ] **Step 5: Run** `pio test -e native -f test_show_render`. Expected: all pass. Then `pio test -e native`: every existing suite still passes.

- [ ] **Step 6: Frame dump for the eye.** Add `test_dump_frames`, which does nothing unless the environment variable `SHOW_DUMP` names a file; then it writes one binary PPM, eight 64×64 frames side by side (code; `swirl` 96; `swirl` 200; record with `arc` 255; `ring` 255 with `pulse` 200, `pulseR4` 100; `arm` 128; `arm` 255 with `tap` 180, `tapR4` 40; `sleeve` 32). Run it once, open the image next to the reference in a browser, and fix any shape that differs.

- [ ] **Step 7: Commit** `feat(fw): setup show renderer (record, tonearm, swirl, sleeve)`.

---

### Task 2: Drawing frames on the panel, and the speed gate

The spec's main risk. Nothing after this task is built until the numbers pass.

**Files:**
- Modify: `firmware/src/hw/panel.h`, `firmware/src/hw/panel.cpp`, `firmware/src/main.cpp`
- Modify: `docs/acceptance-setup-show.md` (create; first section)

**Interfaces:**
- Consumes: `show_render::renderRow`, `Scene`, `Source` (Task 1).
- Produces (`hw/panel.h`):

```cpp
// Fills one row: rgb points at 64 RGB triples.
using RowFn = void (*)(void* ctx, int y, uint8_t* rgb);
// Draws a whole frame row by row into the back buffer, then flips (double-buffered) so it appears
// in one clean frame. Takes the panel lock. Sets Shown::Show. Does nothing without a driver.
void drawFrame(RowFn fn, void* ctx);
```

  and a new `Shown::Show` value in `enum class Shown`.

- [ ] **Step 1: Add `Shown::Show` and `panel::drawFrame`** (row buffer of 192 bytes on the stack; `drawPixelRGB888` per pixel; `present()`).

- [ ] **Step 2: Add a benchmark behind `-DSHOW_BENCH`** in `main.cpp`'s `setup()`, right after `setup_qr_hw::build()`: at 10 % brightness, for each of five scenes (`swirl` 128 with the real QR bits; record with `arc` 255; `arm` 128 with `tap` 180, `tapR4` 40; `sleeve` 32 over a synthetic cover in a `static` array; `fade` 128) draw 60 frames and print `bench: <name> avg <a> ms max <m> ms`. Then time 20 calls of `panel::setBrightnessPct` alternating 10 and 60 and print `bench: brightness avg <a> ms max <m> ms`. Then print free heap and the loop task's stack high-water mark. Without the flag the firmware is byte-for-byte unaffected.

- [ ] **Step 3: Build and flash** with `PLATFORMIO_BUILD_FLAGS="-DSHOW_BENCH"` (device step; see Global Constraints) and capture the serial output.

- [ ] **Step 4: Gate.** Every scene's `max` is 20 ms or less: record the numbers in `docs/acceptance-setup-show.md` under "Frame time" and continue. Otherwise make `renderRow` cheaper (integer maths, per-row hoisting, skipping work for layers whose strength is 0) and repeat Step 3. If, after that, a scene is still over 20 ms, stop and give the measured numbers to the controller, who takes them to the owner (20–50 ms means the 30-frame target is missed but the 20-frame floor is met; over 50 ms means the floor is missed). Do not change the look to make the numbers pass. If `brightness max` exceeds 5 ms, note it: Task 3 then changes brightness in at most 12 steps over the swirl instead of every frame.

- [ ] **Step 5: While it runs, look at the panel**: no tearing or flicker between frames at 10 %. If there is, report it with a description before continuing.

- [ ] **Step 6: Baseline heap, while the display is on the bench.** This build behaves exactly like the firmware before the branch in normal use, so it gives the "before" figure. Build without `SHOW_BENCH` but with one temporary line in `showCover` (`spotify_task.cpp`) printing `heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT)`; flash it; after a reset (`POST /reset`) the owner runs one first-time setup from the app; note the figure printed at the first cover under "Heap baseline" in the acceptance notes. Remove the temporary line; it is not committed.

- [ ] **Step 7: Run** `pio test -e native` (all pass) and a device build without the flag (succeeds). Commit `feat(fw): panel frame drawing and setup show benchmark`.

---

### Task 3: The show's state machine: the happy path

**Files:**
- Create: `firmware/src/core/setup_show.h`, `firmware/src/core/setup_show.cpp`
- Test: `firmware/test/test_setup_show/test_main.cpp`

**Interfaces:**
- Consumes: `show_render::Scene`; `SETUP_BRIGHTNESS_PCT` (`core/display_policy.h`).
- Produces (`core/setup_show.h`, namespace `setup_show`):

```cpp
enum class State : uint8_t { Idle, Swirl, Joining, Online, Waiting, NeedleDrop, Playing, Sleeve, Lit, WindDown, FadeOut, Done };
enum class Link : uint8_t { None, Linked, Rejected };
const char* name(State s);   // "idle", "swirl", "joining", "online", "waiting", "needle_drop", "playing", "sleeve", "lit", "wind_down", "fade_out", "done"

class Show {
 public:
  // Events. Safe in any state; each is acted on, remembered or ignored as the spec's table and rules say.
  void credsReceived(uint32_t nowMs);  // Idle: Swirl begins now
  void joinOk();                       // remembered until Joining has run its 1000 ms minimum
  void joinFailed();                   // (Task 4)
  void setLink(Link l);                // level, sampled by advance()
  bool offerCover(uint32_t nowMs);     // true = held for the slide (Task 4 completes the rules)
  void abandonCover(uint32_t nowMs);   // (Task 4)
  void powerCommand(uint32_t nowMs);   // (Task 4)
  void updateStarted();                // (Task 4)
  // Time-driven transitions. Call once per frame, and before reading anything below.
  void advance(uint32_t nowMs);

  State state() const;
  bool drawing() const;   // Swirl, Joining, Online, Waiting, NeedleDrop, Playing, Sleeve, WindDown, FadeOut: the show draws every frame and sets brightness
  bool forcesOn() const;  // NeedleDrop, Playing, Sleeve, Lit: the display counts as on for Spotify polling and the panel
  show_render::Scene scene(uint32_t nowMs) const;
  // Swirl: rises from SETUP_BRIGHTNESS_PCT to max(savedPct, SETUP_BRIGHTNESS_PCT) in step with scene().swirl; then that value.
  uint8_t brightnessPct(uint32_t nowMs, uint8_t savedPct) const;
};
```

  `Show` is a plain value type with no constructor arguments, no heap and no virtuals; `sizeof(Show) <= 64`.

**Scene per state** (`t` = ms in the state, `u` = ms since Swirl began, `smooth(v) = v²(3 − 2v)` clamped to 0..1):

| State | Fields that are not at their default |
|---|---|
| Swirl | `swirl = 256·smooth(t/2000)` |
| Swirl, Joining | `arc = 255·smooth((u − 1000)/800)`, `arcHead = u·54238/1000 mod 65536` |
| Online | `ring = 255·(1 − t/1100)`; while `t < 900`: `pulse = 255·(1 − t/900)`, `pulseR4 = 40 + 104·t/1000` |
| NeedleDrop | `arm = 255·smooth(t/700)`; with `n = t − 600`: while `0 < n < 500`, `flash = 255·(1 − n/500)`; while `0 < n < 800`, `tap = 255·(1 − n/800)`, `tapR4 = 104·n/1000` |
| Playing, Sleeve | `arm = 255` |
| Sleeve | `sleeve = round(65·smooth(t/2300))` |
| every drawing state from Joining on | `swirl = 256` |
| every drawing state | `angle`: `u < 3000`: `65536·u²/(2·3000·1800)`; after: `65536·(u − 1500)/1800`, both mod 65536, computed so that it never overflows however long the show runs |

- [ ] **Step 1: Write the failing tests.** Helper `run(Show&, from, to)` calls `advance` every 33 ms.

```cpp
void test_idle_until_creds() {                // fresh Show: Idle, !drawing(), !forcesOn(); advance(10000) stays Idle
void test_happy_path_with_real_timing() {
  Show s; s.credsReceived(1000);
  s.advance(1000);  TEST_ASSERT_EQUAL(State::Swirl, s.state());
  s.advance(2000);  s.joinOk();                        // online 1 s after the details, as on 2026-12-07
  s.advance(2990);  TEST_ASSERT_EQUAL(State::Swirl, s.state());      // the swirl is not cut short
  s.advance(3000);  TEST_ASSERT_EQUAL(State::Joining, s.state());
  s.advance(3990);  TEST_ASSERT_EQUAL(State::Joining, s.state());    // 1000 ms minimum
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
  TEST_ASSERT_FALSE(s.drawing()); TEST_ASSERT_TRUE(s.forcesOn());
  s.advance(155290); TEST_ASSERT_EQUAL(State::Lit, s.state());
  s.advance(155300); TEST_ASSERT_EQUAL(State::Done, s.state());
  TEST_ASSERT_FALSE(s.forcesOn());
}
void test_done_is_final() {                   // from Done: credsReceived, joinOk, setLink(Linked), offerCover (returns false), advance: still Done
void test_slow_join_waits_in_joining() {      // joinOk at +5000: Joining until then, Online from the next advance
void test_cover_offered_in_needle_drop_is_held() { // offerCover at NeedleDrop+200 returns true; state stays NeedleDrop until 1400, then Sleeve at once (no Playing frame)
void test_scene_swirl_ends() {                // scene at Swirl t=0: swirl 0, arc 0, fade 255; at t=2000 (state Joining): swirl 256
void test_scene_online_and_needle_values() {  // Online t=550: ring 127±1, pulse 99±1, pulseR4 97±1. NeedleDrop t=350: arm 127±1; t=850: flash 127±1, tap 175±1, tapR4 26; t=1300: flash 0
void test_scene_sleeve_values() {             // Sleeve t=0: sleeve 0; t=1150: 32 or 33; t=2299: 64 or 65
void test_angle_ramp_and_speed() {            // u=3000: angle 54613±2; u=3000+1800: same angle ±2; u=1500: 13653±2
void test_angle_has_no_jump_over_ten_minutes() { // every 33 ms from Swirl to Waiting+599 s: (uint16_t)(angle - prev) is between 0 and 1300
void test_brightness_ramp() {                 // saved 60: Swirl t=0 -> 10; t=2000 -> 60; non-decreasing in between; Joining -> 60
void test_brightness_floor_and_follow() {     // saved 0 -> 10 in every drawing state; saved 4 -> 10; saved 60 then 30 in Waiting -> 30 on the next call
```

- [ ] **Step 2: Run** `pio test -e native -f test_setup_show`. Expected: fails to compile.
- [ ] **Step 3: Implement** the states Idle through Lit and Done, `scene`, `brightnessPct`, `name`. All time arithmetic is on `uint32_t` differences. Functions listed as "(Task 4)" exist and do nothing yet.
- [ ] **Step 4: Run** the suite, then the whole native set. Expected: all pass.
- [ ] **Step 5: Commit** `feat(fw): setup show state machine, happy path`.

---

### Task 4: The show's state machine: failures, waits and interruptions

**Files:**
- Modify: `firmware/src/core/setup_show.cpp` (and `.h` comments only)
- Test: `firmware/test/test_setup_show/test_main.cpp`

**Interfaces:**
- Consumes/Produces: the Task 3 class, now complete. Rules added:
  - `joinFailed()` in Swirl or Joining: Wind down begins when Swirl has finished (at once in Joining). Joining for 60000 ms with neither result: Wind down.
  - Wind down: 1500 ms in which `arc = 0` and the record's speed falls linearly to zero (the angle stays continuous), then 1000 ms with `swirl = 256·(1 − smooth((t − 1500)/1000))` and the angle held; then Idle. `brightnessPct` follows `swirl` back down to 10. `credsReceived` during Wind down is remembered and Swirl begins the moment Wind down ends.
  - Waiting for 600000 ms, Playing for 30000 ms, or `Link::Rejected` seen in Playing: Fade out. `Link::Rejected` seen in Needle drop: Fade out when Needle drop ends.
  - Fade out: 1000 ms, `fade = 255·(1 − t/1000)`, other fields as they would have been in the state it left; then Done.
  - `offerCover`: true only in NeedleDrop and Playing. In Swirl, Joining, Online, Waiting, WindDown, FadeOut it returns false and the state becomes Done. In Idle, Sleeve, Lit, Done it returns false and nothing changes.
  - `abandonCover`: NeedleDrop, Playing or Sleeve with a cover held → Lit (its 120000 ms start now). Otherwise nothing.
  - `powerCommand`: Lit → Done. Otherwise nothing.
  - `updateStarted`: any state except Idle → Done.
  - Additional accessor: `bool holdsCover() const;` true from a successful `offerCover` until the state leaves Sleeve (to Lit, or to Done through `updateStarted`).

- [ ] **Step 1: Write the failing tests.**

```cpp
void test_wrong_password_winds_down_to_idle() {     // credsReceived(0); joinFailed() at 2500: WindDown from 2500 to 4990, Idle at 5000; scene at WindDown t=1500: swirl 256, arc 0; t=2500: swirl 0
void test_wind_down_record_stops_smoothly() {       // angle step per 33 ms shrinks monotonically to 0 by t=1500 and is 0 after; no step exceeds the step just before WindDown
void test_join_failed_during_swirl_waits_for_swirl() { // joinFailed at 500: Swirl until 2000, then WindDown (never Joining)
void test_joining_times_out_after_60s() {           // no result: Joining at 2000+59990, WindDown at 2000+60000
void test_second_attempt_runs_the_show_again() {    // after Idle at 5000: credsReceived(9000) -> Swirl; scene swirl 0, angle 0; brightness 10
void test_creds_during_wind_down_restart_show() {   // credsReceived(3000) while WindDown: still WindDown until 5000, then Swirl at 5000 (not Idle)
void test_brightness_returns_to_ten_in_wind_down() {// saved 60: 60 through t=1500, non-increasing to 10 at t=2500
void test_waiting_times_out_to_fade_then_done() {   // Waiting for 600000: FadeOut; scene fade 127±2 at +500; Done at +1000; forcesOn() false throughout
void test_waiting_times_out_across_millis_wrap() {  // same, with credsReceived at 0xFFFF0000 so every later time has wrapped
void test_playing_times_out_after_30s() {           // no cover: Playing for 30000, then FadeOut, then Done; forcesOn() true in Playing, false in FadeOut
void test_rejected_link_in_playing_fades_at_once() {// setLink(Rejected) in Playing: FadeOut on the next advance
void test_rejected_link_in_needle_drop_waits() {    // setLink(Rejected) at NeedleDrop+300: NeedleDrop until 1400, then FadeOut
void test_cover_before_link_ends_show() {           // offerCover in Waiting returns false; state Done
void test_cover_in_wind_down_or_fade_ends_show() {  // both return false; state Done
void test_abandon_cover_in_sleeve_goes_lit() {      // offerCover true; Sleeve; abandonCover at Sleeve+1000: Lit, !holdsCover(); Done 120000 later
void test_abandon_cover_in_playing_goes_lit() {     // held in NeedleDrop, abandonCover before Sleeve: Lit
void test_power_command_ends_lit_only() {           // in Waiting: no change; in Lit: Done
void test_update_ends_show_from_every_state() {     // for each of Swirl..FadeOut and Lit: updateStarted() -> Done; in Idle: stays Idle
void test_update_in_sleeve_drops_cover() {          // holdsCover() true in Sleeve; after updateStarted(): Done and !holdsCover()
void test_holds_cover_ends_with_sleeve() {          // true from offerCover through Sleeve; false at Lit
```

- [ ] **Step 2: Run** the suite. Expected: the new tests fail.
- [ ] **Step 3: Implement** the rules above.
- [ ] **Step 4: Run** the suite and the whole native set. Expected: all pass.
- [ ] **Step 5: Commit** `feat(fw): setup show failures, timeouts and interruptions`.

---

### Task 5: The device layer and the main loop

**Files:**
- Create: `firmware/src/hw/setup_show_hw.h`, `firmware/src/hw/setup_show_hw.cpp`
- Modify: `firmware/src/hw/provisioning.h`, `firmware/src/hw/provisioning.cpp` (`onProvEvent`, `startHotspot`), `firmware/src/main.cpp` (`tick`, `setup`, `loop`)

**Interfaces:**
- Consumes: `setup_show::Show` (Tasks 3–4), `show_render::renderRow`, `panel::drawFrame`, `setup_qr_hw::bits()`/`modules()`, `SharedState`.
- Produces (`hw/provisioning.h`, namespace `prov`): each returns true once per event and clears it; all three are cleared when the hotspot starts.

```cpp
bool takeCredsReceived();   // NETWORK_PROV_WIFI_CRED_RECV
bool takeJoinOk();          // NETWORK_PROV_WIFI_CRED_SUCCESS
bool takeJoinFailed();      // NETWORK_PROV_WIFI_CRED_FAIL
```

- Produces (`hw/setup_show_hw.h`, namespace `setup_show_hw`):

```cpp
void begin(SharedState& state);
// Main loop, every iteration. Feeds events to the show, and while it is drawing, draws one frame
// when 33 ms have passed since the last. Returns true while the show owns the panel: the caller
// must then draw nothing and leave brightness alone.
bool loop(uint32_t nowMs);
// Any task. Needle drop to the end of Lit: the display counts as on.
bool forcesOn();
// Spotify task only. Offers the first cover for the sleeve slide and blocks, at most 6000 ms, until
// the panel holds exactly this cover and it has been published (hasCover, coverId, title), then
// returns true. Returns false when the show did not take it or gave up; the caller then draws and
// publishes it as before. px, id and title must stay valid until this returns.
bool presentCover(const uint16_t* px, const std::string& id, const std::string& title);
void onUpdateStarted();   // main loop task (web API, ArduinoOTA)
void onPowerCommand();    // main loop task (web API)
```

**Rules for this layer:**
- One `static setup_show::Show`, one `static` cover pointer with its id and title pointers, one "last frame" timestamp, one "last state" for logging. Every access to them from either task happens under `panel::Lock` (already recursive, and taken before `SharedState::mutex`).
- The show starts only when `prov::takeCredsReceived()` fires while `panel::shown() == panel::Shown::Setup` and `setup_qr_hw::modules() > 0`. The three `take…` calls are made every loop iteration so no event waits for a frame.
- `setLink` is fed each iteration from `SharedState::link`: `Linked` → `Link::Linked`, `NeedsRelink` → `Link::Rejected`, else `Link::None`.
- On entering Needle drop, call `wakeWorker(state)` so the Spotify task polls at once.
- A frame: `advance`, then if `drawing()`: `panel::setBrightnessPct(show.brightnessPct(now, settings.brightness))` and `panel::drawFrame` with `renderRow` over `scene(now)`.
- Leaving Sleeve for Lit with a cover held: under the panel lock, `panel::draw565(px)`, then under `StateLock` set `hasCover = true`, `coverId`, `title`; clear the held pointers. This is the only place the slide's cover is published.
- Wind down ending in Idle: call `panel::showSetupQr(...)` and set brightness to `SETUP_BRIGHTNESS_PCT`, so the frame `tick()` next sees is the code.
- Fade out or an interruption ending in Done: call `panel::blank()` (so `tick()` repaints whatever belongs there).
- Log `show: <name>` on each state change. On reaching Done, also `show: done, heap min <n>, slowest frame <m> ms` (`heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT)`).
- `presentCover` and `forcesOn` exist in this task; `presentCover`'s waiting loop is Task 6.

**`main.cpp`:**
- `loop()`: after the existing provisioning, web and OTA calls, `const bool showOwns = setup_show_hw::loop(now);`. `tick(showOwns)` still runs every `TICK_MS`. The final `delay` is 1 ms while `showOwns`, `LOOP_IDLE_MS` otherwise.
- `tick(bool showOwns)`: unchanged up to the power decision and its logging. `panelTarget` is called with `pd.on || setup_show_hw::forcesOn()`. When `showOwns`, return before the `update_receiver::active()` check, the content `switch` and `setBrightnessPct`.
- `setup()`: `setup_show_hw::begin(gState)` after `setup_qr_hw::build()`.

- [ ] **Step 1:** Add the three latches to provisioning (atomics set in `onProvEvent`, cleared beside `evPending = false` where the hotspot starts).
- [ ] **Step 2:** Write `setup_show_hw` per the rules, with `presentCover` returning false for now.
- [ ] **Step 3:** Change `main.cpp` as above.
- [ ] **Step 4: Verify.** `pio test -e native`: all pass. Device builds for `esp32dev` and `release`: both succeed. `git grep -n -E "malloc|new |std::vector|xSemaphoreCreate|xTaskCreate" -- firmware/src/hw/setup_show_hw.cpp firmware/src/core/setup_show.cpp firmware/src/core/show_render.cpp`: no matches.
- [ ] **Step 5: Commit** `feat(fw): run the setup show from the main loop`.

---

### Task 6: The first cover's hand-off, polling during the show, and the hooks

**Files:**
- Modify: `firmware/src/hw/setup_show_hw.cpp` (`presentCover`), `firmware/src/hw/spotify_task.cpp` (`showCover`, the `ready` test in `taskMain`), `firmware/src/hw/web_api.cpp` (`startUpdate`, `handlePower`), `firmware/src/hw/ota.cpp` (ArduinoOTA `onStart`)

**Interfaces:**
- Consumes: Task 5's `setup_show_hw` functions; `Show::offerCover`, `abandonCover`, `holdsCover`.
- Produces: no new names.

**Rules:**
- `presentCover`: under the panel lock call `offerCover(millis())`; if false, return false. If true, store `px`, `id`, `title` and release the lock. Then wait in steps of at most 50 ms (`ulTaskNotifyTake`, as `waitMs` does) until, checked under the panel lock, the pointers have been cleared by the main loop (return true if the state is Lit and the cover was published by it; false if the show reached Done another way), or 6000 ms have passed. At the cap, under the panel lock: call `abandonCover`, clear the pointers, return false.
- **The buffer rule (Review Focus 2):** the main loop reads the cover only inside a `panel::Lock` section in which it has just checked `holdsCover()` and that the pointer is set; the Spotify task clears the pointer only inside a `panel::Lock` section. So a frame is either drawn with a live buffer or not drawn from it at all. `onUpdateStarted` and any other path to Done clears the pointers under the lock too.
- `showCover` in `spotify_task.cpp`: first `if (setup_show_hw::presentCover(px, id, title)) return;` then the existing body unchanged. It is called with no lock held.
- `taskMain`: `on = gS->lastPower.on || setup_show_hw::forcesOn();`.
- `startUpdate`: once the update is accepted (`gUpd.accepted = true`), call `setup_show_hw::onUpdateStarted()`. `ota.cpp`'s `onStart` does the same.
- `handlePower`: after a valid command is applied, call `setup_show_hw::onPowerCommand()`.

- [ ] **Step 1:** Implement `presentCover`'s wait and the buffer rule.
- [ ] **Step 2:** Make the four edits in `spotify_task.cpp`, `web_api.cpp` and `ota.cpp`.
- [ ] **Step 3: Verify.** `pio test -e native`: all pass. Device builds for `esp32dev` and `release`: both succeed. Read `presentCover` and the main loop's frame code once more against the buffer rule, path by path (slide completes; cap reached mid-slide; update starts mid-slide; link rejected while held), and write one sentence per path in the commit body saying where the pointer is cleared.
- [ ] **Step 4: Commit** `feat(fw): first cover slides in through the setup show; show counts as on`.

---

### Task 7: Replay on the real panel, and tuning the look with the owner

**Files:**
- Modify: `firmware/src/hw/setup_show_hw.h`, `firmware/src/hw/setup_show_hw.cpp`, `firmware/src/hw/web_api.cpp`, `firmware/src/core/show_render.cpp` (levels only), `docs/api.md`

**Interfaces:**
- Consumes: everything above; `SharedState::coverReloadPending` and `wakeWorker` (the existing way to make the Spotify task redraw the saved cover, which now arrives through `presentCover`).
- Produces, inside `#ifdef DEV_LOG_KEY` only: `bool setup_show_hw::startReplay(bool fail);` and the route `POST /dev/show` (device key required; optional `?fail=1`; `204` when started, `409 {"error":"busy"}` when a show or replay is already running).

**Replay script** (times from the request): show the code with `panel::showSetupQr` at 10 % for 2000 ms; then `credsReceived`; `joinOk` at +1000 (or, with `fail`, `joinFailed` at +3000 and the replay ends when the show returns to Idle, after which `panel::blank()` lets `tick()` repaint); link `Linked` at +8000; on entering Playing set `coverReloadPending` and wake the Spotify task so the saved cover slides in; the replay ends, and the show is forced to Done, when Sleeve finishes (no 2-minute Lit) or Playing times out. During a replay the real provisioning and link inputs are ignored. Release builds contain none of this: `git grep` for `dev/show` in a release build's strings finds nothing.

- [ ] **Step 1:** Implement `startReplay` and the route; add a "Development builds only" line for `POST /dev/show` to `docs/api.md`.
- [ ] **Step 2: Verify builds.** `pio test -e native` passes; `esp32dev` and `release` build; `strings` on the release `firmware.bin` has no `dev/show`.
- [ ] **Step 3: On the device, with the owner watching** (display set up, a cover saved): run the replay several times, and once with `?fail=1`. Check against the reference side by side: the record reads clearly, the grooves and glint are visible but not grey mush, the label's bar shows the spin, the arm is distinct, the arc and gold ring are their colours, there is no brightness step at the start of the swirl or the end of the wind down, and no tearing.
- [ ] **Step 4: Tune levels** in `show_render.cpp`'s constant block only (not shapes or timings) until the owner is happy; rerun `pio test -e native -f test_show_render` after each change and update any test whose expected colour was a tuned constant, in the same commit.
- [ ] **Step 5:** Record the replay's `show: done` line (heap minimum, slowest frame) and the owner's verdict in `docs/acceptance-setup-show.md`. Commit `feat(fw): dev-only setup show replay; panel levels tuned`.

---

### Task 8: Device acceptance

**Files:**
- Modify: `docs/acceptance-setup-show.md`

- [ ] **Step 1: Find the heap baseline** recorded in the acceptance notes in Task 2, Step 6. If it is missing, stop and take it first (it needs a build without the show).
- [ ] **Step 2: A real first-time setup** on this branch's firmware, from the app, after a reset (`POST /reset`), with the owner watching the panel: scan, Wi-Fi, Spotify sign-in, first cover. Capture the serial log. Check: every `show:` state appears in order; the app completes first time with no error; the first cover slides in; the cover stays lit for 2 minutes whatever the time of day; the next track change is a one-frame swap; `heap min` is no more than 2 KB below the baseline; slowest frame is 20 ms or less.
- [ ] **Step 3: Wrong Wi-Fi password, then the right one.** After another reset: the record winds down and the code returns; the second attempt runs the show from the swirl and finishes.
- [ ] **Step 4: Write `docs/acceptance-setup-show.md`**: date, commits, the timeline of `show:` lines with times, the frame-time and heap numbers against the budgets, the owner's words on how it looks, and a "Not checked on the device" list (at least: the 10-minute and 30-second timeouts, a rejected Spotify link, an update arriving mid-show, the app's Home screen reading "off" during the 2 lit minutes).
- [ ] **Step 5: Final check.** `pio test -e native` passes; `esp32dev` and `release` build. Commit `docs: setup show device acceptance`.
