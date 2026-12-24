# Clock When Nothing Is Playing Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** While the display is on and nothing has played for a chosen time, show the clock instead of the last cover.

**Architecture:** A small pure `IdleWatch` remembers when playing was last known. `off_clock_hw` feeds it from Spotify's
last answer and the phone link and treats "idle" as a second reason to own the panel; leaving uses the existing
fade-out and redraw from flash. The app gets a switch and a choice of minutes on the clock card.

**Tech Stack:** C++17 (PlatformIO, Unity), Kotlin/Compose (JUnit, Paparazzi).

**Spec:** `docs/superpowers/specs/2026-12-24-idle-clock-design.md`

## Global Constraints

- Defaults: option off, 5 minutes. App choices 1, 5, 15, 30; the display accepts 1-240.
- With the option off nothing changes. Off stays black unless `clock.enabled`.
- Lock order: `panel::Lock` before `StateLock`. No heap in the clock module, static state under 256 bytes.
- `idle` missing or `null` in a PUT keeps the stored values.

## Review Focus

1. The idle clock must not stop the Spotify checks: `clockLeaving` is false while idle (Task 1).
2. Coming on from the dim night clock must not flash bright while it fades out: the brightness is held (Task 1/2).
3. An older app saving any setting must not wipe the option (Task 1).
4. Display off for a moment while music plays: no clock when it comes back on (Task 1).
5. A new album over the idle clock: the old cover must not flash up first (Task 1/2).

---

### Task 1: The rules (`firmware/src/core`)

**Files:** Create `idle_watch.h`, `test/test_idle_watch/test_main.cpp`. Modify `clock_policy.*`, `phone_link.*`,
`settings.*` and their tests.

**Produces:**
- `class IdleWatch { void update(int64_t nowMs, bool playing); bool idle(int64_t nowMs, uint32_t waitMs) const; }`:
  quiet since 0 (the start) until `update` says otherwise.
- `ClockPanelInputs::idle`; `clockWanted`: `previewing || (powerOn ? idle : enabled)`, other conditions unchanged.
- `uint8_t clockPanelPct(const ClockPanelInputs&, uint8_t clockPct, uint8_t coverPct)`: `coverPct` when on, idle and
  not previewing, else `clockBrightnessPct(clockPct)`.
- `coverGate(clockOwns, previewing, powerOn, idle)` and `clockLeaving(clockOwns, previewing, powerOn, idle)`: idle gives
  `Hidden` and `false`.
- `bool PhoneLink::saysPlaying(int64_t nowMs) const`: live, last message `playing`, not overruled, and not waiting for
  the new album's picture within `NO_PICTURE_MS` of the album.
- `ClockSettings::idleEnabled = false`, `idleMinutes = 5`; JSON `clock.idle`.

- [ ] Write the tests: idle after exactly the wait; playing resets it; a gap keeps the time; the policy table with
  `idle`; brightness; gate; leaving; `saysPlaying` over playing, paused, stopped, expiry, overruled, picture awaited,
  taken and never sent; settings round trip, `idle` absent/null kept, bad values refused, stored bad value lenient.
- [ ] Run them, see them fail; implement; run them, see them pass; commit.

### Task 2: On the device (`firmware/src/hw`)

**Files:** Modify `shared_state.h`, `off_clock_hw.*`, `spotify_task.cpp`, `docs/api.md`.

- [ ] `SharedState` gains `bool spotifyPlaying` and `IdleWatch idle`.
- [ ] `off_clock_hw`: one helper under both locks works out on/idle/previewing, clears `spotifyPlaying` while off, feeds
  the watch with `(on && spotifyPlaying) || phone.saysPlaying(now)`; `loop`, `leaving` and `beforeCover` use it. The
  brightness is worked out while the clock is wanted and held during the fade-out.
- [ ] `spotify_task`: set `spotifyPlaying` from the last answer after its cover has been handled, after an exception, and
  to false on unlink.
- [ ] Build `release`, then `release_s3` in a separate run, then `esp32dev`; note image sizes. Update `docs/api.md`. Commit.

### Task 3: The app

**Files:** Modify `ApiModels.kt`, `ClockViewModel.kt`, `ClockCard.kt`, `SettingsScreen.kt`, `StatusText.kt` and tests.

**Produces:** `IdleClock(enabled: Boolean, minutes: Int)`, `ClockSettings.idle: IdleClock? = null`,
`ClockUi.idle: IdleClock? = null`, `ClockViewModel.setIdleEnabled(Boolean)`, `setIdleMinutes(Int)`.

- [ ] Tests: model round trip with and without `idle`; switch and minutes save only `idle` with no preview; failure puts
  the control back; a display without `idle` keeps `idle` null and shows no row; status text while on; snapshots.
- [ ] Implement; run the unit tests and record only the clock snapshots; look at them; commit.

### Task 4: Whole-branch check

- [ ] All firmware tests, all app tests, app release/debug build, one fresh reviewer over the whole diff; fix findings.
