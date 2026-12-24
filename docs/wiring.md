# Wiring: ESP32 board to the HUB75E panel

For the classic ESP32 board. The ESP32-S3 board has different pins: see `docs/wiring-esp32-s3.md`.

Chosen 2026-12-03 (the owner had not wired the panel yet). This table is the
source for the pin map in `firmware/include/config.h`; change both together.

Use the panel's **input** connector (the arrow on the panel's back points away
from it). Wire each panel pin to the ESP32 board pin labelled in the right-hand
column (the board's silkscreen says `D25`, `D26` and so on; the number is the
GPIO).

| Panel pin | ESP32 pin | Notes |
| --- | --- | --- |
| R1 | D25 (GPIO 25) | |
| G1 | D26 (GPIO 26) | |
| B1 | D27 (GPIO 27) | |
| R2 | D14 (GPIO 14) | |
| G2 | D32 (GPIO 32) | Library default is GPIO 12; moved because 12 is a boot strapping pin |
| B2 | D13 (GPIO 13) | |
| A | D23 (GPIO 23) | |
| B | D19 (GPIO 19) | |
| C | D5 (GPIO 5) | |
| D | D17 (GPIO 17) | |
| E | D18 (GPIO 18) | Needed on 64×64 panels (HUB75**E**) |
| LAT (sometimes STB) | D4 (GPIO 4) | |
| OE | D15 (GPIO 15) | GPIO 15 is pulled high at reset, which keeps the panel blank while the ESP32 boots |
| CLK | D16 (GPIO 16) | |
| GND (any of the panel's GND pins) | GND | At least one ground wire is required |

The panel's 16-pin input connector, seen from the front of the connector with
the key notch on the left:

```
 R1  | G1
 B1  | GND
 R2  | G2
 B2  | E
 A   | B
 C   | D
 CLK | LAT
 OE  | GND
```

Wire G1/B1/G2/B2 to their labelled pins even though green and blue are exchanged
on this panel (the hardware notes said red/blue, but the colour-bars test showed
green/blue); the firmware corrects it (`COLOR_SWAP_GB` in `config.h`).

Panel power (the separate 5 V screw or plug terminal) comes from the 5 V
supply, not from an ESP32 pin.
