# Clock when off: five retro clock faces for the dark hours — design

Date: 2026-12-21. Builds on `2026-12-03-album-display-software-design.md` (power, schedule, settings),
`2026-12-10-setup-show-design.md` (the animation renderer and its budgets) and
`2026-12-04-qr-setup-and-vinyl-lounge-design.md` (the Vinyl lounge look). Look reference:
`2026-12-21-off-mode-clock-mockups.html` (open it in a browser).

## Intent

The owner's words: "design an option where off mode shows a very cool design retro clock that is inspired by this
music theme it should have slick animations this should be an option i can turn on to display dimly or whatever
brightness i choose on the off mode".

Today "off" (by the night schedule or switched by hand) means panel brightness 0 with the last cover kept in the
frame buffer: a black square. The owner wants the display to be useful and good-looking while it is off: a clock in
the app's Vinyl lounge style, dim by default, at a brightness they choose.

The owner was shown five animated faces on a simulated 64×64 panel (Flip, Long player, Mixtape, Hi-fi, Sunset) and
chose **all five, with a picker**. The owner also said "assuming this won't take up too much of my storage": see
"Budgets".

Our reading, stated to the owner and not corrected: this is for a bedside or living-room display that should not be
a black square at night.

## Goals

- A "Clock when off" option, off by default. With it off, nothing about the display changes.
- With it on, whenever the display is off and knows the time, the panel shows the chosen clock face at the clock's
  own brightness, separate from the cover brightness.
- Five faces, chosen in the app: Flip, Long player, Mixtape, Hi-fi, Sunset, as in the look reference.
- 12-hour or 24-hour time, chosen in the app.
- The owner can see a face and a brightness on the real panel while choosing them, even when the display is on.
- Motion is smooth on the real panel, and the faces keep their colours at the low brightness a dark room needs.

## Non-goals

- Alarms, timers, a seconds read-out in digits, weather, or any information other than time, weekday and day of
  month.
- A clock while the display is on (other than the short preview).
- Different faces or brightness by time of day, or a brightness that follows room light.
- Faces drawn or sent by the phone. The display draws them by itself, with the phone away.
- Any change to the schedule, the power rules, Spotify checking or the phone link.
- Publishing a release. That is its own step with the owner, after the device checks.

## Anti-goals (failure even if it "works")

- A wrong time on the panel. If the display does not know the time, it stays dark.
- The clock lighting the panel when the option is off, or brighter than the owner's setting.
- A cover flashing up at the clock's brightness, or the clock flashing over a cover, for even one frame.
- A face whose digits cannot be read across a dark room at the default brightness.
- Losing heap that Spotify's connection needs (see "Budgets"), or making the app wait on the display.
- An older app wiping the clock settings when it saves brightness or the schedule.

## Constraints found in the code

- **Off today** is `panelTarget()` returning brightness 0 (`firmware/src/core/display_policy.cpp`), applied by
  `tick()` in `firmware/src/main.cpp` every 200 ms. The frame is kept.
- **Not knowing the time** is already a power reason (`PowerReason::ClockNotSynced`, off).
- **While off, nothing is fetched**: the Spotify task does not poll and the phone's pictures are refused
  (`spotify_task.cpp`, `web_api.cpp`), so no TLS session is open while the clock runs.
- **Animation already has a home**: the setup show renders a frame row by row with no frame copy
  (`show_render::renderRow`, `panel::drawFrame`), driven from the main loop under `panel::Lock` at 33 ms a frame
  (`setup_show_hw.cpp`). Its measured frames were under 20 ms (`docs/acceptance-setup-show.md`).
- **Dimming is global**: `panel::setBrightnessPct` scales the whole panel (50 % ceiling, `core/brightness.cpp`), so a
  dim clock is drawn in full 8-bit colour. At 1 % the driver gets 1 of 255. How the panel renders dim colours at the
  lowest levels is not known and is a device check.
- **Settings are one JSON object**, saved whole (`core/settings.cpp`); `PUT /settings` requires every field. The app
  reads, changes one thing and writes the whole object back from three places (home brightness, schedule, setup).
- **Coming back on is already handled**: when the panel holds anything but a cover, `tick()` keeps it dark and asks
  the Spotify task to redraw the saved cover.
- **Room**: release 11's firmware is 1,563,696 bytes; the slot is 1,966,080, so 402,384 bytes are free.

## Approaches considered

The owner talks about outcomes and left the how to us; these are our calls.

**Where the faces come from.**
1. Drawn by code on the display from the current time, in the style of the setup show. Small (shapes and a tiny
   font, no pictures), works with the phone away, any time can be drawn without stored state. **Chosen.**
2. Stored pictures and sprite sheets in flash. Easy to author, but five faces with flip and roll frames cost far
   more storage, which the owner asked us to keep down, and every tweak means new art.
3. The phone renders frames and sends them. The clock would stop when the phone leaves or sleeps. Rejected.

**How a frame is built.**
1. Row by row, each shape clipped to the row being drawn, into the 192-byte row buffer `panel::drawFrame` already
   uses. No frame copy, no heap. **Chosen**: it matches the setup show's rule and costs no RAM.
2. A whole-frame buffer (12 KB RGB, or 8 KB RGB565). Simpler drawing code, but either a permanent 8–12 KB of the
   tight 8-bit heap or an allocation every time the display goes off.

**Where the clock settings live.**
1. An optional `clock` object inside the existing settings. One save path, one storage key, and the app's
   read-change-write carries it along. **Chosen.**
2. A separate route and storage key. Cleaner separation, but a second copy of the save and validation plumbing in
   firmware and app for four small values.

## Behaviour

### When the clock is on the panel

The clock owns the panel when all of these hold:

- the option is on (`clock.enabled`), **or** a preview is running;
- the power decision is off (not needed for a preview);
- the time is known (the clock is synced);
- the panel is not showing the setup code, the setup show is not running, and no update is being received;
- the saved cover has been restored after a start (`bootCoverDone`), so the start-up cover draw cannot land on top
  of the clock.

Otherwise everything is as today. In particular: with the option off, off is dark; a display that has just been
powered up at night stays dark until it has the time, then the clock appears; when the saved Wi-Fi cannot be reached
the clock keeps running from the display's own clock, and gives way to the setup code exactly when today's rules
show the code.

This decision is pure logic with its own inputs struct and tests, beside `panelTarget()`.

### Going off, coming on

- **Display goes off, clock option on**: the cover goes dark at once, as today. The clock then fades in over 800 ms.
  The fade multiplies the face's pixels (the renderer's own fade value) with the panel already at the clock's
  brightness: at low brightness the panel's percent steps are too coarse to fade with.
- **Display comes on**: the clock fades out over 400 ms, the panel is blanked at brightness 0, and today's path
  redraws the saved cover and restores the cover brightness. A power command from the app is answered at once; the
  fade is not something the app waits for.
- **Option switched off, or face or 12/24-hour changed, while the clock is showing**: the change shows on the next
  frame as a plain cut. No cross-fade, and no flip or roll is owed for a digit that changed only because the
  setting did.
- **If the fade does not work on the panel** (at a few percent there may be too few levels to fade through; see the
  early device check), the clock cuts in and out instead. The fade is a nicety, not a requirement.

### Preview

`POST /clock/preview` shows the saved clock settings on the panel for 10 s, whatever the power state and whether or
not the option is on, then puts back what belongs there (the cover through today's redraw path, or dark, or the
clock itself). Each call restarts the 10 s. The app calls it after every change on the clock card, so the owner
watches the panel while choosing. While a preview runs the display still counts as on or off exactly as the power
decision says (Spotify checking is not affected).

- **A cover that arrives during a preview wins.** Any cover draw (a new album from Spotify or the phone, a redraw)
  ends the preview: in one step under the panel lock the preview stops, the cover is drawn and the panel is at the
  cover brightness. The cover is never held back for the preview and never seen at the clock's brightness.
- Refused with `409 {"error":"busy"}` while the setup hotspot is up, the setup show or its replay is running, or an
  update is in progress, and with `409 {"error":"clock_not_set"}` while the display does not know the time.
- A preview is best effort for the app: a refused or failed preview is not shown to the owner as an error.

### What "off" means elsewhere

Unchanged. `power.on` stays false while the clock shows; no polling, no phone pictures. `GET /state` gains
`"clockShowing": true|false` so the app can say so. An update received while the display is off leaves the panel
dark as today (the clock stops for it and comes back if the update fails).

## The faces

The look reference is the source for shapes, colours and motion: each face is one function there
(`faceFlip`, `faceRecord`, `faceTape`, `faceHifi`, `faceSunset`), drawing from the time alone, with no state kept
between frames. The firmware port keeps that property: a frame is a pure function of (face, local time to the
millisecond, 12/24-hour, fade). Colours are the Vinyl lounge palette already used by the setup show (orange
217,98,43; mustard 224,165,38; cream 243,230,204; teal 111,179,170).

| Face | What it shows | Every second | On the minute | On the hour |
| --- | --- | --- | --- | --- |
| **Flip** | Four split-flap cards, weekday and day above, AM/PM (12-hour only) | Orange, mustard and teal stripe band fills left to right; colon pulses | Changed flaps drop, 500 ms each, staggered 90 ms from the right; the band wipes out over 700 ms | as the minute |
| **Long player** | The setup show's record with an hour hand (mustard) and a minute hand (cream), twelve markers on the rim | Label and an orange arc turn once a minute | Minute hand steps with a small overshoot over 600 ms | Gold pulse runs out from the label over 1.8 s |
| **Mixtape** | A cassette above the time; label reads "SIDE A" (a.m.) or "SIDE B" (p.m.) and the weekday and day | Reels turn; colon pulses | Changed digits roll up, 450 ms, staggered 70 ms | Tape rewinds over 2.4 s (the packs swap sizes); at noon and midnight the cassette turns over (1.2 s) |
| **Hi-fi** | Tuner dial, green fluorescent seven-segment digits with unlit segments faintly visible, two meters | Meter needles kick on alternate half seconds; colon blinks | Changed segments cross-fade over 350 ms | Dial needle sweeps back over 1.4 s; the dial's band label reads AM or PM (12-hour only) |
| **Sunset** | Big digits over striped arcs rising from the bottom edge | Stripes roll outward at 1.2 px/s; a spark crosses the sky once a minute | Digits roll; stripes swell briefly | as the minute |

Common rules:

- 12-hour time shows no leading zero and (except on Flip and Hi-fi, whose blank first position is part of the look)
  centres the remaining digits; 24-hour time always shows four digits.
- Through the hour, the Mixtape's tape moves from the left reel to the right and the Hi-fi's needle crosses the
  dial, one pixel a minute.
- A jump in time (the time zone changed, a daylight-saving step, a resync) simply draws the new time; no animation
  is owed for it.

## Firmware

**Drawing** (`firmware/src/core/`, pure, no Arduino, tested on the host): a clock renderer with the same shape as
`show_render`: `renderRow(scene, y, rgb)` where the scene is plain numbers (face, hour, minute, second,
millisecond, weekday, day of month, 24-hour flag, fade). Shapes are clipped to the row. The per-pixel radius and
angle tables in `show_tables.h` are there for the record. How the code is split into files, integer or float maths,
and whether small tables are generated by a tool as `gen_show_tables.py` does, are the builder's.

**Time**: `wallclock` gains a call that returns local hour, minute, second, millisecond, weekday and day of month
(or "not synced").

**Owning the panel** (`firmware/src/hw/`): a small module in the pattern of `setup_show_hw`: called from the main
loop, draws under `panel::Lock` with `panel::drawFrame`, sets the clock brightness, and tells `loop()`/`tick()` it
owns the panel so `tick()` does not repaint or change brightness. It keeps no copy of a frame and allocates nothing.
The setup show, the setup code and updates take the panel from it; it never takes the panel from them.

**Nothing else draws while the clock owns the panel.** Every other draw path (the Spotify task's cover draws
including the redraw after a failed update, the placeholder, the update progress bar) must either not run or not be
visible while the clock owns the panel. The builder lists these paths in the plan and guards each; this is the
"flash for one frame" anti-goal.

**Frame pacing**: 30 frames a second while anything is animating quickly (the first 3 s of every minute), 15
otherwise. The main loop keeps serving the web API between frames as it does during the setup show.

**Settings**: `Settings` gains the clock values. JSON:

```json
"clock": {"enabled": false, "brightness": 8, "face": "flip", "hour24": false}
```

- `brightness` 1–100, the same scale as the cover brightness (before the 50 % ceiling). `face` is one of `flip`,
  `record`, `tape`, `hifi`, `sunset`. Defaults as shown.
- `GET /settings` always includes `clock`.
- `PUT /settings`: `clock` may be left out or `null`, and then the stored clock settings are kept (this is what
  keeps an older app from wiping them). When present, all four fields are required and checked; a bad value is
  `400` and nothing changes.
- Settings saved by older firmware have no `clock`: defaults apply.

**API** (`docs/api.md` updated with the above): `clock` in settings; `clockShowing` in `GET /state`;
`POST /clock/preview` → `204`, or `409` with `busy` or `clock_not_set`. `API_VERSION` stays 1: everything is additive, like the
Wi-Fi and phone-link fields before it.

## App

- **Model**: `Settings` gains `clock: ClockSettings? = null`. Every place that reads settings and writes them back
  carries it through untouched. `DisplayState` gains `clockShowing: Boolean = false`.
- **A "Clock when off" card on the Settings screen**, in the Vinyl lounge style, shown only when the display's
  settings include `clock` (older display firmware: the card is absent):
  - a switch, "Show a clock when the display is off";
  - the five faces as a row of thumbnails with their names, the chosen one marked;
  - a brightness slider, 1–100 %, sent the way the home brightness slider is (at most one request in flight, always
    the newest value);
  - a "24-hour time" switch.
  The face, brightness and 24-hour controls stay usable with the main switch off, so the owner can choose before
  switching it on. After each successful save the app asks for a preview.
- **Thumbnails** are five 64×64 pictures exported from the look reference at one fixed time, drawn unsmoothed.
- **Home status**: when the display is off and `clockShowing` is true, the status line says the clock is showing
  (wording the builder's, in the existing plain style).
- Errors use the existing "Couldn't reach the display" handling; a failed save puts the control back.

## Budgets

- **Storage**: the whole feature adds at most 48 KB to the firmware image (402 KB is free today). The build reports
  the before and after sizes. The app grows by the five thumbnails (a few KB).
- **RAM**: no heap allocation, no frame copy, no new task. Static state under 256 bytes.
- **Frame time**: at most 20 ms to render and draw one frame of any face (aim for 12), the setup show's budget,
  measured with the existing bench approach.
- **Heap**: the lowest free 8-bit heap after a night of clock and a morning of covers is no lower than today's
  figure for the same check.

## Testing and checks

- **Firmware, on the host**: settings parse and serialise with `clock` present, absent, null and invalid; the
  "clock owns the panel" decision over its inputs; each face at fixed times, including mid-animation moments, the
  12/24-hour forms, the hour and noon changes, and fade. Golden frames exported from the look reference and compared
  within a small tolerance are our suggested way to hold the port to the reference; the builder may choose pixel
  assertions in the style of `test_show_render` instead.
- **App**: model round trips with and without `clock`; the card's view model (save, failure, preview after save,
  slider sending); Paparazzi snapshots of the card, light and dark, and of the screen without the card.
- **Early device check, before the other four faces are ported**: Flip alone, with the fade, on the real panel at
  1 %, 3 %, 8 % and 30 % in a dark room. This is where we learn how the panel renders dim colours at low
  brightness (the driver applies its own CIE 1931 table to pixel values, and brightness is a separate global
  scale), and it sets the slider's lowest value, the default, the dim levels the faces may use and whether the
  fade stays. Everything before it is host-testable; the other faces are tuned from what it shows.
- **On the device, with the owner** (the display is in its enclosure; flashing is agreed with the owner first):
  - each face at 1 %, 3 %, 8 %, 30 % and 100 %: colours distinct, dim parts visible, digits readable across the
    room. Every level a face depends on sits in one block of constants per face, as in `show_render.cpp`, so tuning
    touches only that. If the lowest percents crush the colours, the slider's bottom end is raised to the lowest
    level that holds, and the default follows;
  - schedule off and on, manual off and on, option on and off, start-up at night, Wi-Fi away, an update while off:
    no flash of the wrong picture in any of them;
  - frame time, image size and heap against the budgets, recorded.

## Time zone

No new guard is needed. The time zone is `UTC0` only until setup, and setup writes the real one; the clock option is
off by default and only the app, which has by then set the time zone, can switch it on.

## Left to the builder

File and function names; integer or float maths; how the digit shapes and the 3×5 letters are stored; the exact
frame-pacing mechanism; the export hook added to the look reference for golden frames and thumbnails; the home
status wording; the card's exact layout within the Vinyl lounge components; the order of work.

## Our calls, for the owner to check

These were not discussed and are ours:

- The clock shows for both kinds of off (schedule and by hand).
- Defaults: option off, Flip, 8 %, 12-hour.
- The preview on the panel while choosing (10 s).
- The card lives on the Settings screen.
- The home screen says when the clock is showing.
- An update received while the display is off stays dark, as today.
- 30/15 frames a second.
- A cover arriving during a preview ends the preview.
- A preview on a display that does not know the time is refused, and the app stays quiet about it.
- If the fade cannot be made smooth at low brightness, the clock cuts in and out.
- One face (Flip) is checked on the real panel before the other four are built.
