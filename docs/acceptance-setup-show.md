# Setup show — device acceptance

Later tasks add sections to this file.

## Frame time (2026-12-11)

Measured with commit `6e43ede`: the `release` environment built with `-DSHOW_BENCH`, flashed over USB.
60 frames per scene at 10 % brightness. Each timing covers all 64 rows of rendering, the pixel writes
and the buffer flip. Wi-Fi was connecting in the background during the run. Limit from the design:
20 ms per frame.

| Scene | Run 1 avg (ms) | Run 1 max (ms) | Run 2 avg (ms) | Run 2 max (ms) |
|---|---|---|---|---|
| swirl | 12.7 | 14.5 | 12.7 | 14.7 |
| arc | 10.5 | 11.0 | 10.5 | 11.0 |
| tap | 11.6 | 12.2 | 11.6 | 12.2 |
| sleeve | 9.9 | 10.5 | 9.9 | 10.5 |
| fade | 10.5 | 11.0 | 10.5 | 11.0 |
| brightness change | 4.2 | 4.5 | 4.2 | 4.4 |

Run 2 was after a restart. Run 1 heap figures, taken at the end of the benchmark before the firmware's
normal start-up finished: free heap 66820 B, lowest so far 63644 B, loop task stack free 5932 B. Run 2
figures were identical.

**Result: every scene's slowest frame is under 20 ms, so the gate passes.** A brightness change is
under the 5 ms limit, so brightness may change on every frame. The slowest swirl frame plus a
brightness change is about 19 ms, which leaves about 1 ms; the real figure is checked again in the
final acceptance run.

The owner watched run 2 on the panel: no tearing or flicker seen.

Measurement note: the brightness average includes one call that changes nothing (the first), so the
average reads slightly low; the max is unaffected.

## Not measured (display sealed in its enclosure)

On 2026-12-18 the display was closed into its enclosure before the remaining bench steps, so there is
no USB or serial access. These were therefore NOT measured or checked on the device:

- The heap baseline during a setup without the show, and so the heap low-water during setup against
  the 2 KB budget.
- The slowest frame in the real show (only the renderer's test patterns were timed, above).
- The timeline of `show:` log lines in a real setup.
- The developer replay (`POST /dev/show`): it was never run on the panel.
- Colour and brightness levels: they were not tuned on the panel.
- The cover hand-off between the two tasks, the 6 s cap, an update or power command in the middle of
  the show, the 10-minute and 30-second timeouts, a rejected Spotify link, and the app's Home screen
  reading "off" during the 2 lit minutes.

Everything under `firmware/src/hw/` that this feature added was reviewed task by task and as a whole
branch, and builds, but has not run on the panel as a whole.

## What was checked without the device

- Native tests: 212 passed, 1 skipped.
- Both firmware builds (`esp32dev` and `release`) succeed.
- The whole-branch review on 2026-12-18 found no crash, hang, deadlock or update-blocking problem.

## What to watch in the first real setup

Suggested: one run with a wrong Wi-Fi password first, then one with the right one.

1. The cover should slide out of the sleeve. If it appears with no slide, or the record spins for about
   6 s and the cover then pops in, the hand-off fell back.
2. No flicker or banding while the code swirls, and no step in brightness when the swirl starts or when
   the code returns after a wrong password.
3. The hand-overs: the code to the first swirl frame looks identical; after a wrong password the code
   comes back still, at its usual dim level; the cover does not flash or jump when the slide ends.
4. After the needle drops, the cover should arrive within a few seconds. A 30 s wait and then a fade
   means nothing was playing or recently played, or polling did not start.
5. The app finishes setup the first time with no error.
6. The cover stays lit for 2 minutes even outside schedule hours.
7. The grooves may read too dark or too light on the real panel.

## Owner's run

Not yet filled in.

- Date:
- Release:
- What was seen (in the owner's words):

## Flashing this board over USB (note for later device steps)

- The board does not enter download mode by itself: hold BOOT, tap EN, release BOOT, then flash with
  the tool told not to reset first.
- Send the flashing tool's output to a file with UTF-8 output forced. Piping it through another
  program made it crash part-way on Windows after it had erased the bootloader region (recovered by
  flashing again; saved settings were unaffected).
