# Wiring: ESP32-S3 board (HW-678) to the HUB75E panel

For the ESP32-S3 board only. The older classic ESP32 board uses `docs/wiring.md`; the two tables are not
interchangeable. This table is the source for the `BOARD_ESP32S3` pin map in `firmware/include/config.h`;
change both together.

The board calls itself HW-678 in its factory self-test. It has an ESP32-S3 with 16 MB flash and 8 MB octal PSRAM,
and a CH343 USB serial chip. No published pinout was found under that name, but a photo of the owner's board
(2026-12-24) shows the same header order as Espressif's ESP32-S3-DevKitC-1 v1.1, used below. **Wire by the numbers
printed on the board**, not by counting pins: the number is the GPIO.

Use the panel's **input** connector (the arrow on the panel's back points away from it). Unplug the panel's 5 V supply
and the USB cable before changing wires.

| Panel pin | Board pin (printed number) |
| --- | --- |
| R1 | 4 |
| G1 | 5 |
| B1 | 6 |
| R2 | 7 |
| G2 | 15 |
| B2 | 16 |
| A | 17 |
| B | 18 |
| C | 8 |
| D | 9 |
| E | 10 |
| LAT (sometimes STB) | 11 |
| OE | 12 |
| CLK | 13 |
| GND (any of the panel's GND pins) | GND (G) |

Wire G1/B1/G2/B2 to their labelled pins even though green and blue are exchanged on this panel; the firmware corrects
it (`COLOR_SWAP_GB` in `config.h`).

## Where they are on the board

All 14 signals are on one header. Antenna at the top, USB sockets at the bottom, seen from above:

```
          antenna
  3V3  |          | GND
  3V3  |          | TX
  RST  |          | RX
   4   | R1       | 1
   5   | G1       | 2
   6   | B1       | 42
   7   | R2       | 41
  15   | G2       | 40
  16   | B2       | 39
  17   | A        | 38
  18   | B        | 37   do not use
   8   | C        | 36   do not use
   3   | (skip)   | 35   do not use
  46   | (skip)   | 0
   9   | D        | 45
  10   | E        | 48
  11   | LAT      | 47
  12   | OE       | 21
  13   | CLK      | 20
  14   | (free)   | 19
  5V   |          | GND
  GND  | GND      | GND
           USB
```

The panel's 16-pin input connector, seen from the front of the connector with the key notch on the left:

```
 R1  | G1            4  | 5
 B1  | GND           6  | GND
 R2  | G2            7  | 15
 B2  | E            16  | 10
 A   | B            17  | 18
 C   | D             8  | 9
 CLK | LAT          13  | 11
 OE  | GND          12  | GND
```

## Pins to leave alone

- 35, 36, 37: used inside the module by the 8 MB of PSRAM.
- 0, 3, 45, 46: read by the chip as it starts, so a panel wire on them could stop it starting.
- 19, 20: the chip's own USB. TX, RX (43, 44): the USB serial link.
- 38 or 48: the board's RGB LED, depending on the board version.

## Power and start-up

- Panel power (the separate 5 V screw or plug terminal) comes from the 5 V supply, not from an ESP32 pin.
- The panel's ground and the board's ground must be joined.
- On the old board the OE pin was pulled high at reset, which kept the panel dark while it started. No pin in this set
  does that, so the panel may flash briefly at power-on. If it bothers you, fit a 10 kΩ resistor from OE (12) to 3V3.
