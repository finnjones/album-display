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

Release `firmware.bin` with all five faces (Task 10): **1,585,904 bytes**, +22,208 bytes over the baseline
(budget +49,152). The esp32dev build is 1,611,312 bytes. Both builds finish with no warnings from the clock files.
