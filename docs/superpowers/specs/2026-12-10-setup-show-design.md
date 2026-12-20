# Setup show: the display's animations after the QR scan — design

Date: 2026-12-10. Branch `claude/qr-setup-animations-d7675d`. Builds on
`2026-12-04-qr-setup-and-vinyl-lounge-design.md` (the setup QR) and `docs/acceptance-qr-setup.md` (how a real
first-time setup runs today). Look reference: `2026-12-10-setup-show-reference.html` (open it in a browser).

## Intent

The owner's words: "i would like to make a really clean setup process so can you have the display after doing the qr
code do some really cool animations". And on scope: "this is primarily about the panel however we may add some stuff
to the app later".

Today the display's part in setup ends the moment the code is scanned. The QR vanishes when the Wi-Fi details arrive,
the panel is then dark or shows a grey checkerboard for about 30 seconds, and the first cover pops in with no
transition. The owner wants that stretch to feel like part of the product: the display itself shows that setup is
moving along, and the first cover arrives with a flourish.

The owner was shown three animated directions on a simulated panel (record player, pixel arcade, glow) and chose
**record player**, which matches the app's Vinyl lounge look. The owner then approved the real-time behaviour in the
"Behaviour" section below, including the failure and long-wait cases ("Yes, looks right").

## Goals

- From the moment Wi-Fi details arrive until the first cover is showing, the panel plays one continuous show:
  the code swirls into a record, the record spins while the display joins Wi-Fi, a gold pulse marks "online", the
  needle drops when Spotify links, and the first cover slides in like a record sleeve.
- Each step on the panel is tied to the real event, so the display is an honest progress indicator.
- Failure and stalls are visible and never leave the panel stuck (wrong Wi-Fi password, no Spotify sign-in, no cover).
- Motion is smooth to the eye on the real panel.

## Non-goals

- Any change to the Android app (the owner may add app-side polish later; separate work).
- Animations outside first-time setup: cover changes, Change Wi-Fi (fallback hotspot), a Spotify relink, power
  on/off, or after a restart.
- Replacing the grey checkerboard "no cover" screen with the record. A natural follow-up, not part of this.
- Any change to the QR code itself, the provisioning protocol, the local API contract, or how often Spotify is
  polled. (When polling is allowed does change during the show; see "The show counts as on".)
- Publishing a firmware release.

## Anti-goals (failure even if it "works")

- The QR code scanning any worse than today. Before the scan it must be pixel-for-pixel what `panel::showSetupQr`
  draws now, perfectly still, at `SETUP_BRIGHTNESS_PCT`.
- Setup becoming slower or less reliable because of the show: a delayed Wi-Fi join, a missed or slow answer to the
  app's requests, a watchdog reset, or an out-of-memory failure during the Spotify link.
- Losing the clean one-frame cover swap for every cover after the first. The owner has said this matters to them.
- A panel stuck in the show. Every state has a way out that does not depend on the phone.
- Visible stutter, tearing, a brightness jump, or a flash of full-brightness white.
- Setup codes, Wi-Fi details or tokens appearing in any log.

## Constraints

- **Memory is the tightest resource**, and the show runs at the tightest moment (hotspot and station both up, then
  TLS to Spotify). The show allocates nothing from the heap, keeps no copy of a frame, and adds no task. Fixed
  tables go in flash as constants. The owner has ruled out giving up the panel's double buffer or colour depth to
  find memory (2026-12-03).
- The panel driver is `ESP32-HUB75-MatrixPanel-DMA` 3.1.3, 64×64, 8-bit colour, double-buffered, brightness behind a
  50 % ceiling. Frames are drawn pixel by pixel into the back buffer and flipped.
- Core logic stays Arduino-free in `firmware/src/core/` and is tested natively (`pio test -e native`). Device builds
  go through `tools/wsl_build.sh`.
- Existing native tests keep passing. `secrets.h` is never committed.
- Work is committed on this branch. Nothing is pushed or merged without the owner.

## Approaches considered

**How the frames are produced.**

1. **Drawn live by the main loop.** While the show is active the loop renders a frame about 30 times a second from a
   pure function of (state, time in state, pixel). No new memory, no new task, and the existing rule "the main loop
   decides what the panel shows" still holds. A slow web request can cost a frame or two. **Chosen** (our call; the
   owner left the engineering to us).
2. A dedicated animation task. Better isolated from web requests, but its stack is 3–4 KB of heap gone for good at
   the moment memory is shortest, and it adds a third party to the panel locking.
3. Stored frames (a GIF or sprite sheet in flash). Rejected: the two best moments involve pictures that cannot be
   pre-recorded (the per-display QR code and the unknown first cover), and the 128 KB file system has no room.

**How the sleeve slide gets the cover's pixels.**

1. **Borrow them from the Spotify task**, which already holds the decoded 64×64 cover in memory at the moment it
   would draw it. **Chosen.**
2. Read `/cover.bin` back from flash into a second 8 KB buffer. Rejected: a new heap allocation right after a TLS
   session.

**Look.** Three directions were mocked up; the owner chose record player.

## Behaviour (approved by the owner)

Times are real time on the display. "Show brightness" is the display's saved brightness setting (60 % by default,
still behind the 50 % ceiling).

| State | Starts when | Panel | Ends |
|---|---|---|---|
| **Code** | First-time setup mode, as today | The QR code, still, 10 % | Wi-Fi details arrive → Swirl |
| **Swirl** | Wi-Fi details arrive | The code twists and shrinks into the centre while the record fades up; the record starts to turn; brightness rises smoothly to show brightness | After 2.0 s → Joining |
| **Joining** | Swirl ends | Record turning, an orange arc circling the rim | Wi-Fi joined, and at least 1.0 s in this state → Online. Join failed, or 60 s with neither result → Wind down |
| **Online** | The display has an address on the home Wi-Fi | The arc becomes a full gold ring that fades; one gold pulse runs outward from the label | After 1.1 s → Waiting |
| **Waiting** | Online ends | Record turning, tonearm parked down the right edge | Spotify linked → Needle drop. 10 minutes with no link → Fade out |
| **Needle drop** | The display holds a working Spotify link | The tonearm swings onto the record (0.7 s); the label flashes and a warm pulse spreads from the needle | After 1.4 s → Playing |
| **Playing** | Needle drop ends | Record turning, needle down | First cover ready → Sleeve. 30 s with no cover, or Spotify rejects the link → Fade out |
| **Sleeve** | The first cover is decoded and ready | The cover slides in from the left behind a thin cream leading edge, covering the record | After 2.3 s → Lit, cover showing |
| **Lit** | Sleeve ends | The cover, at show brightness, whatever the schedule or clock says. Otherwise normal operation: later covers swap in one frame, and brightness follows the setting | After 2 minutes → Done. An on/off command from the app ends it at once |
| **Wind down** | The Wi-Fi join failed (wrong password, network not found) | The arc disappears and the record slows to a stop (1.5 s); the swirl then runs backwards to the code (1.0 s) and brightness returns to 10 % | → Code; a new attempt starts the show again |
| **Fade out** | A wait ran out | The picture fades to black over 1.0 s | → Done |
| **Done** | — | Normal behaviour: schedule, cover or placeholder, exactly as today | The show does not run again until the display is set up afresh |

Rules that go with the table:

- **Events are remembered, animations are not cut short.** An event that arrives while an earlier step is still
  playing takes effect when that step finishes. (In the real run of 2026-12-07 the display was online 1 s after the
  Wi-Fi details arrived, which is inside the 2 s swirl.)
- **The record never jumps.** Its angle is continuous across every state change; it reaches 33⅓ rpm (one turn per
  1.8 s) by a steady 3 s ramp that begins with the swirl.
- **The show starts only from the code.** It begins when Wi-Fi details arrive while the panel is in first-time setup
  mode. Change Wi-Fi through the fallback hotspot shows no code and so never starts it.
  *Review note, 2026-12-18: unverified, and probably false. With the fallback hotspot up, the saved station
  details are likely absent from RAM, so the code is shown and new Wi-Fi details then start the show.
  The outcomes are harmless: with an existing Spotify link and the same song playing, the record turns
  for 30 s, fades, and the cover is reloaded; with a wrong password the old network is restored.*
  *2026-12-21, firmware 0.4.2: the fallback hotspot now does show the code, on purpose, and the show is told not to
  start then.*
- **It lives in memory only.** A restart in the middle of setup comes back to today's behaviour for whatever was
  saved (the code if no Wi-Fi was saved, otherwise the normal screens).
- **The show counts as "on", for the panel and for Spotify** (the owner's decision, 2026-12-11: "Cover, then
  2 min"). A fresh display uses the default schedule (off 22:30, on 07:00) and reads the clock as UTC until the app
  sends the time zone at its last setup step, and before the clock has synced it counts as off. The Spotify task
  only polls while the display is on, so without this rule a setup at the wrong time of day would never fetch a
  first cover. From Needle drop until Lit ends, the Spotify task's "is the display on" test is true regardless of
  the schedule and clock, and the panel is lit. Lit lasts 2 minutes so the app's last step has time to send the
  real time zone; after that, and after Fade out, the normal power rules apply at once.
- **A firmware update wins.** If an update starts during the show, the show ends immediately (Done, no animation)
  and the update owns the panel as today. The main loop cannot see an upload in progress by polling
  (`update_receiver::active()` is only true inside the web handler, which runs on the same task), so the code that
  starts an update (`startUpdate` in `hw/web_api.cpp`, and ArduinoOTA's start in development builds) tells the show
  directly. Updates are refused while the hotspot is up, so this can only happen from about Waiting onward.
- **A rejected Spotify link ends the show quietly.** Saving the link makes the status read "linked" at once; a bad
  token only shows as "needs relink" on the first poll. If that happens during Needle drop or Playing, the show goes
  to Fade out after the current animation instead of sitting out the 30 s (our call).
- **A cover offered at the wrong moment never gets lost.** The slide is only played for a cover offered during
  Needle drop or Playing. A cover offered in any earlier state, or during Wind down or Fade out, ends the show at
  once (Done) and is drawn the normal way. (Our call. A display in first-time setup has no saved cover and no link, because a factory reset
  wipes both along with the Wi-Fi details, so this is a safety rule, not an expected path.)
- **Only the first cover slides.** When Sleeve finishes (the start of Lit), the panel holds exactly the frame `panel::draw565` would
  have drawn for that cover, and the cover is published (`hasCover`, `coverId`, `title`) as `showCover` does today.
  Every later cover uses the existing one-frame swap, untouched.

## The look

`2026-12-10-setup-show-reference.html` is the reference for shapes, colours and motion; its `renderA` function
states the geometry exactly. In summary, on the 64×64 grid with the centre at (31.5, 31.5):

- **Record:** spindle hole radius 2; orange label (`#D9622B`) to radius 9 carrying a mustard (`#E0A526`) bar and a
  small dark mark, which turn with the record so the spin is visible; grooves from radius 10 to 27 as alternating
  dim rings with one fixed glint (light catching the vinyl) and a faint sheen that turns; a lighter rim at 27–28.
- **Status ring:** radius 29 to 31.2, outside the record. Orange circling arc while joining; full gold ring and an
  outward pulse when online.
- **Tonearm:** pivot at (60, 3), arm 27.5 long. Parked it points straight down the right edge, clear of the record;
  playing it rests on the grooves at about (45, 26).
- **Swirl:** the code is sampled through a twist that grows toward the centre and a zoom-out, while its white fades
  and the record fades up beneath it.
- **Sleeve:** the cover enters from the left with eased motion; a one-pixel cream edge leads it.

The reference's timeline is compressed and fixed; the table above governs real timing. Its colour values are
starting points chosen on a monitor. On the real panel, at 8-bit depth through the driver's brightness curve, the
dim greys of the grooves will read darker than on screen. **The builder tunes levels on the device until the
record reads as clearly as the reference does**, without changing the design.

## How it is built (our calls)

- **A pure core module** (`firmware/src/core/`, Arduino-free): the show's state machine, fed with the time and the
  events listed below, and a renderer that gives the colour of any pixel for a given state and time, given read
  access to the QR module bits and, during Sleeve, the cover's pixels.
- **A thin device layer** that, while the show is active, draws a frame into the panel's back buffer and flips it
  on a steady beat, and sets brightness. Target 30 frames a second; 20 is the floor.
- **The main loop stays the owner of the panel decision.** While the show is active, `tick()` does not draw the
  pattern, the placeholder or request a cover reload, and does not set brightness; when the show is Done it
  behaves exactly as today. The loop keeps running provisioning, the web API and OTA between frames.
- **Events** come from what the firmware already knows: Wi-Fi details received, join succeeded and join failed
  (the provisioning events behind `evPending`, `evOk` and the failure path in `hw/provisioning.cpp`, exposed
  through new read-only accessors), online (`prov::online()`), Spotify linked (`SharedState::link`), and first
  cover ready (the Spotify task, at the point where it calls `showCover`).
- **The cover hand-off.** During the show, the Spotify task does not draw the first cover itself. It offers its
  pixel buffer to the show and waits, without holding the panel lock or the state lock, until the slide has
  finished; only then does it release the buffer and carry on to save the cover. The wait is capped at 6 s (the
  rest of Needle drop, the 2.3 s slide, and a margin). If the cap is reached, the show goes to Lit and the Spotify task
  draws the cover the normal way; if the show cannot take the cover at all (see the rule above), the show goes to
  Done and the cover is drawn the normal way. The Spotify task does nothing else
  during the wait; a poll or a link request delayed by up to 6 s is acceptable here.
- **The loop runs faster while the show is active.** Today the panel decision runs every 200 ms. During the show
  the loop reads the show's events and draws on every frame; outside the show its timing is unchanged.
- **A way to replay the show on the real panel without a factory reset**, in development builds only: an
  authenticated request that plays the whole show on a scripted timeline, using the current cover for the slide.
  It exists for tuning the look and for showing the owner; release builds do not contain it.
- **Serial log:** one line per state change (`show: <state>`), plus one line when the show reaches Done giving the
  lowest free heap seen since boot and the slowest frame, for the budgets below. Never any secret.

## Budgets the builder must meet

- **Frame time.** Rendering and drawing one frame takes at most 20 ms on the device (aim for 12), so the main
  loop is never held longer than that by the show. This is the main technical risk: a full frame is 4,096 pixel
  writes at 8 bitplanes each plus the per-pixel maths. **Measure it on the device before building the rest.** If a
  full redraw is too slow, make it cheaper first (radius and angle tables in flash, integer maths, redrawing only
  what changes) before touching the look. If 20 frames a second still cannot be reached, stop and bring measured
  numbers to the owner.
- **Memory.** No heap allocation by the show. Static RAM for its state under 256 bytes. Constant tables in flash
  up to 16 KB. The lowest free heap seen during a complete first-time setup is no more than 2 KB below the
  same measurement on the firmware before this change. (The existing `heap:` line prints only every 10 minutes, so
  take the "before" figure with a temporary log line at the first cover, and the "after" figure from the show's
  Done line.)
- **Responsiveness.** The app's requests during setup (status polls on the hotspot, `GET /info`, the Spotify link
  request) are answered as promptly as before; a complete setup from the app succeeds first time.
- **Brightness changes** are smooth to the eye: no step when the swirl begins or when Wind down returns to the
  code, and at no point is a large white area shown above the code's 10 %.

## Testing

Native tests for the core module:

- The happy path with the real run's timing (details at 0 s, online at 1 s, linked at 28 s, cover at 32 s): the
  expected state at each moment.
- Early events are held: online during Swirl, cover ready during Needle drop.
- Wrong password: Joining → Wind down → Code, and a second attempt runs the show again from Swirl.
- Each wait runs out: 10 minutes in Waiting and 30 seconds in Playing lead to Fade out, then Done. Done is final.
- An update starting in any state leads straight to Done.
- A rejected link during Needle drop or Playing leads to Fade out; 60 s in Joining with no result leads to Wind down.
- With the clock unsynced, or the schedule saying off: polling is allowed from Needle drop until Lit ends and the
  panel is lit through Lit; 2 minutes after Sleeve the normal power decision applies; an on/off command during Lit
  ends it at once.
- A cover offered during Needle drop is held and slides in from Playing; a cover offered before Needle drop, or
  during Wind down or Fade out, ends the show at once.
- Time wrap-around of the millisecond clock does not disturb a running show.
- Renderer: in Code, every pixel equals what `setup_qr::lit` gives (white or black); the last Sleeve frame equals
  the cover's pixels exactly, converted as `draw565` converts them; at the start of Swirl the frame equals the code
  and at its end no code pixel remains; the label's angle is the same on both sides of every state change.

On the device:

- Frame time and heap figures against the budgets above, recorded.
- The replay request, watched by the owner on the real panel, for the look.
- One real first-time setup from the app after a reset, start to first cover, watched by the owner; and one
  attempt with a wrong Wi-Fi password followed by the right one.
- Results written to `docs/acceptance-setup-show.md`, including anything not checked.

## What's left to the builder

File and function names; the exact shape of the state machine and renderer interfaces; integer versus float maths
and table layout; how brightness is ramped (the driver's brightness, scaled pixel values, or both); whether
`panel::Shown` gains a value for the show; the mechanism of the cover hand-off within the rules above; the form of
the development replay request; whether to add an off-device frame dump for comparing against the reference; and
level tuning on the panel.

## Done means

- Native tests pass, old and new.
- The budgets above are met on the device, with numbers recorded.
- The owner has watched a real first-time setup on the display, from scan to first cover, and is happy with how it
  looks; recorded in the acceptance notes.
