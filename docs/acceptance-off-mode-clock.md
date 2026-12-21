# Clock when off: acceptance record

Device checks and measurements for the off-mode clock, filled in as the plan proceeds.

## Image size: baseline

Release `firmware.bin` at the starting commit (`f1c36fa`, release 11, firmware 0.5.0): **1,563,696 bytes**.

- OTA slot: 1,966,080 bytes.
- Budget for the whole feature: at most +49,152 bytes (48 KB) over this baseline.

## Image size: Flip only

Release `firmware.bin` with the clock wired to the panel and only the Flip face drawn (Task 5): **1,571,920 bytes**,
+8,224 bytes over the baseline (budget +49,152).

## Image size: all five faces

Release `firmware.bin` with all five faces (Task 10): **1,586,080 bytes**, +22,384 bytes over the baseline
(budget +49,152). The esp32dev build is 1,611,456 bytes. Both builds finish with no warnings from the clock files.

## Added by the whole-branch review

Checks to run on the device. Each says what result means a fix is needed.

- [ ] Switch the option off from the app, at night and with the display on. The clock should fade out and stay gone. Anything else (it lingers, or it appears for 10 seconds) is a bug.
- [ ] Start a preview with the display on, then wait it out. Time the dark gap between the clock fading out and the cover coming back. Over about 1 second, or any frame of an older cover, needs a fix.
- [ ] Hidden-cover path: skip to a new track, then within a second or two switch the display off by hand with the clock on, then switch it on again. The new cover must come back: never the older one, never at clock brightness.
- [ ] Bench (`-DSHOW_BENCH`): all five faces, plus the Mixtape turn-over line (`tape-turnover`, 12:00:00.0 to 12:00:01.2). Any max over 20 ms needs a fix.
- [ ] Stack: watch the "loop stack free" figure in the heap log through a night on Mixtape that crosses midnight. Under about 1 KB free, or any reset with a stack-overflow reason, needs a fix.
- [ ] Heap: note the lowest free 8-bit heap after a clock night and a morning of covers, and compare with the same check before the clock was switched on.
- [ ] Midnight: the weekday and the day change, Mixtape turns over, the Sunset stripes jump once (accepted), nothing stays stuck mid-animation. The 12-hour clock shows 12 at 00:xx and at 12:xx.
- [ ] Time zone change while the clock shows (save the schedule from a phone set to another zone). The new time is drawn on the next frame, with no flip owed and no freeze.
- [ ] 1 % is driver level 1 of 255 (`panelBrightness8`). Check it is visible at all and does not flicker; do the same at 2 % (level 2). This sets the lowest allowed brightness. If it is raised, do not raise the parse range.
- [ ] Fade at 3 % and 8 %: smooth or stepped? If "cut" is chosen, make the first preview frame use the clock brightness before it is drawn, then re-flash.
- [ ] Web responsiveness and warmth after a night with the 1 ms loop. The app's controls should answer as fast as in the day, and the enclosure should be no warmer than on a normal night.
- [ ] Update while off: dark throughout, and with a bad file the clock comes back. Start-up at night: dark until the time is known, then the clock.
- [ ] Drag the clock brightness slider during a preview with the display on. The panel follows the slider and never flashes to cover brightness.

Raising the lowest allowed brightness: change `CLOCK_MIN_BRIGHTNESS_PCT`, the app's `CLOCK_BRIGHTNESS_MIN` and `docs/api.md` together.
