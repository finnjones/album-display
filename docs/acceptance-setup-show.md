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

## Heap baseline

Not taken yet (needs one first-time setup on firmware without the show). To be filled in before the
show is first flashed.

## Flashing this board over USB (note for later device steps)

- The board does not enter download mode by itself: hold BOOT, tap EN, release BOOT, then flash with
  the tool told not to reset first.
- Send the flashing tool's output to a file with UTF-8 output forced. Piping it through another
  program made it crash part-way on Windows after it had erased the bootloader region (recovered by
  flashing again; saved settings were unaffected).
