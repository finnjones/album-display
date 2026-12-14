# Album display enclosure

A printed enclosure for the 64 × 64 LED panel, the ESP32 and the USB-C power
board. Four corner pieces make a frame round the panel and a plate across its
back; a rear cover hides the electronics; two feet lean it back 8° on a shelf.
It also hangs on a wall.

Everything here is generated from one file of measurements,
`enclosure/params.py`. Several of those measurements are still estimates
(see [Measurements still to confirm](#measurements-still-to-confirm)), so
**print the test pieces first**.

## What's in this folder

| Path | What it is |
| --- | --- |
| `stl/` | The print files. Each is already turned the way it prints and centred on the bed. |
| `enclosure/params.py` | Every measurement and design number. Change things here. |
| `enclosure/` | The model: layout, corner pieces, cover, feet, test prints, checks. |
| `build.py` | Runs every check and writes `stl/` and `out/report.txt`. |
| `render.py` | Makes the preview pictures in `renders/` (runs inside Blender). |
| `paper_template.py` | Makes `paper/panel-back-template.pdf`, a true-size drawing of the panel's back to print on paper. |
| `tests/` | Tests for the model and the checks. |

## Parts to print

All in PLA. Every part fits a 160 mm circle (the bed is 170 mm) and prints
without supports. Print each file as it loads: do not turn it.

| File | Copies | Bed circle | Height | What it is |
| --- | --- | --- | --- | --- |
| `corner_tl.stl` | 1 | 143 mm | 20.1 mm | Frame corner, top left |
| `corner_tr.stl` | 1 | 147 mm | 20.1 mm | Frame corner, top right |
| `corner_bl.stl` | 1 | 147 mm | 20.1 mm | Frame corner, bottom left |
| `corner_br.stl` | 1 | 143 mm | 20.1 mm | Frame corner, bottom right |
| `tray.stl` | 1 | 107 mm | 7.0 mm | Holds the ESP32 and the power board |
| `clamp_bar_esp32.stl` | 1 | 35 mm | 3.0 mm | Plate that holds the ESP32 down |
| `clamp_bar_power.stl` | 1 | 28 mm | 3.0 mm | Plate that holds the power board down |
| `rear_cover.stl` | 1 | 156 mm | 28.0 mm | Cover over the electronics |
| `foot.stl` | **2** | 72 mm | 33.7 mm | Foot. Both feet are the same print. |

"Left" and "right" are as you look at the **back** of the unit with it the
right way up.

Test pieces, printed before any of the above:

| File | Bed circle | Height | What it checks |
| --- | --- | --- | --- |
| `template_tl.stl`, `template_tr.stl`, `template_bl.stl`, `template_br.stl` | 149 mm | 4.8 mm | Where the panel's screw inserts and connectors really are, one template for each corner |
| `coupon_a.stl`, `coupon_b.stl` | 44 mm | 20.1 mm | How joins, screw holes and the USB-C opening come out on this printer |

Printed solid, the enclosure is about 295 g of PLA and the test pieces about
55 g; with infill it is less.

## Hardware to buy

All screws are M3.

| Where | Screw | Count |
| --- | --- | --- |
| Corner pieces to the panel's inserts | M3 × 6 pan head, with an M3 washer | 8 |
| Tray to the back plates | M3 × 8 pan head | 3 |
| ESP32 clamp plate | M3 × 8 pan head | 2 |
| Power board clamp plate | M3 × 6 pan head | 2 |
| Rear cover | M3 × 8 **countersunk** | 4 |
| Feet | M3 × 8 pan head | 4 |

In total: 10 × M3 × 6 pan head, 9 × M3 × 8 pan head, 4 × M3 × 8 countersunk,
8 × M3 washers.

Optional: four thin stick-on rubber bumpers (10 mm or smaller) for under the
feet.

Screws that go into printed plastic cut their own thread in a 2.7 mm hole.
Drive them in gently the first time and stop when they seat.

## Print settings

- PLA, 0.4 mm nozzle, 0.2 mm layers.
- 3 walls, 20 % infill.
- No supports, on any part. If your slicer's preview shows it adding any, turn
  supports off rather than turning the part.
- No brim unless a corner lifts. The first layer's outline is already
  chamfered so a squashed first layer does not spoil the fit.
- The corner pieces print with the back plate on the bed, the cover with its
  flat back on the bed, and each foot lying on the face it stands on.

## Check on paper first

`paper/panel-back-template.pdf` is a true-size drawing of the panel's back:
the eight screw inserts, the three connectors and the edge that is assumed
to be at the bottom. The insert positions are settled (see the table of
measurements below); the connector positions are still estimates. Print it on A4 at actual size (100 %), check its 100 mm
bar with a ruler, cut it out and lay it on the panel. It checks the same
things as the four plastic corner templates and costs no filament; its
instructions are on the sheet. Remake it after changing a measurement with:

```powershell
.venv\Scripts\python.exe paper_template.py
```

If the paper template agrees with the panel, you can skip the plastic
templates in step 1 below.

## Print order, and what to check

1. **The four corner templates.** Each is a thin plate that hooks over one
   corner of the panel from behind. Square holes say which is which: one for
   top left, two for top right, three for bottom left, four for bottom
   right (left and right as you look at the back). On each:
   - Every round hole should sit over a threaded insert. If one is off
     centre by more than about half a millimetre, correct that insert's
     entry in `inserts_photo`.
   - Every rectangular cut-out should sit round a connector with a gap all
     the way round. If a connector touches an edge, correct
     `header_a_photo`, `header_b_photo` or `power_header_photo`.
   - The plate should lie flat. If something on the panel's back holds it
     up, see `back_proud` and `open_areas_photo`.
2. **The fit coupon.** `coupon_a` and `coupon_b` are a short length of two
   neighbouring corner pieces.
   - The two halves should slide together by hand and sit flush on the
     outside. Too tight or too loose: change `clearance` (0.4).
   - An M3 screw should thread into the round boss on `coupon_a` without
     splitting it. Too tight: raise `pilot_d` (2.7).
   - A USB-C plug should pass through the notch in the little wall on
     `coupon_b`. Too tight: widen `usb_opening`.
3. **One corner piece** (`corner_tl`). It should drop onto the back of the
   panel with the wall snug against the panel's sides, and both screws
   should start in their inserts. Check nothing on the panel's back holds
   the plate off (`back_proud`, `open_areas_photo`).
4. **Everything else.**

After changing a number, run the build again (below) and reprint only what
changed.

## Assembly

1. **Corner pieces.** With the panel face down on something soft, fit
   `corner_tl` and `corner_br` first, then drop `corner_bl` and `corner_tr`
   in from behind; their tongues slide into the first two. Fix each piece
   with two M3 × 6 screws and washers. The holes are oversize on purpose:
   leave the screws loose, square the frame up, then tighten.
2. **Wiring.** Plug in the jumper wires and the power lead.
3. **Tray.** Three M3 × 8 screws into the bosses on the back plates.
4. **Boards.** Lay the ESP32 in its pocket with its pins up and its USB
   socket at the walled end of the pocket (the wall has a gap in it for a
   cable); its other end goes under the clamp plate. Lay the power board in
   its pocket with the USB-C socket toward the bottom edge. Fit the two
   clamp plates (M3 × 8 for the ESP32's, M3 × 6 for the power board's; the
   power board's screws have only about 3 mm of plastic to bite into, so
   stop as soon as they are snug).
5. **Rear cover.** Four M3 × 8 countersunk screws down the wells in its
   corners. The USB-C opening is in the cover's bottom wall.
6. **Feet.** Each foot hooks under the frame and takes two M3 × 8 screws.
   The USB-C cable drops between the feet.

To take it apart, go in the reverse order. No screw is hidden under another
part.

## Wall hanging

Leave the feet off. The cover's back has two keyhole slots 60 mm apart. Put
two screws in the wall 60 mm apart and level, with heads up to 8 mm across
and shanks up to 4 mm, standing about 5 mm proud. The cable leaves from the
bottom of the cover.

## Optional: brass inserts

For units that will be opened often, the screw bosses are thick enough to
take M3 heat-set inserts in place of self-cut threads. Raise `pilot_d` to the
size your inserts ask for (usually about 4.0), rebuild, and check the report
still says all checks passed.

## Changing a measurement

One-time setup (Python 3.10 or newer):

```powershell
python -m venv .venv
```

```powershell
.venv\Scripts\python.exe -m pip install -r requirements.txt
```

Then edit `enclosure/params.py` and run:

```powershell
.venv\Scripts\python.exe build.py
```

This checks that every part still fits the bed, prints without supports and
clears every other part, then rewrites `out/report.txt` and `stl/`. If any
check fails, the report lists what failed and `stl/` is left untouched, so it
never holds a part that failed. If a measurement makes the design impossible
the build stops and names the numbers to look at. The full tests take about three minutes:

```powershell
.venv\Scripts\python.exe -m pytest -q
```

The preview pictures in `renders/` are made with Blender:

```powershell
.venv\Scripts\python.exe build.py --assembled out/assembled
```

```powershell
& "C:\Program Files\Blender Foundation\Blender 4.5\blender.exe" --background --python render.py
```

## Measurements still to confirm

The model builds with these estimates. They need checking against the real
parts before the final prints; the templates and coupon check several of
them for you.

| # | What to measure | Parameter | Value now |
| --- | --- | --- | --- |
| 1 | Positions of the eight inserts. **Settled:** taken from the maker's drawing of this module and confirmed with calipers on the panel (rows of three 73 mm apart and 11 mm in from the edge; side inserts 11 mm in and 12 mm off centre) | `inserts_photo` | see file |
| 2 | That an M3 screw threads into the inserts, and how deep it goes | screw length (M3 × 6) | about 3 mm of the screw goes into the insert |
| 3 | How far anything on the panel's back stands above its frame | `back_proud` | 1.5 mm |
| 3 | Where the panel's back is open, and how deep to its circuit board | `open_areas_photo`, `cavity_depth` | see file; 9 mm |
| 4 | Whether anything sticks out of the panel's four sides | (none allowed for) | assumed nothing |
| 5 | ESP32 board: length, width, height with wires on its pins | `esp32_size` | 54 × 28 × 23 mm |
| 5 | Height of the top of the ESP32's circuit board above the tray, lying pins-up | `esp32_clamp_h` | 5 mm |
| 6 | USB-C power board: length, width, height | `power_board_size` | 30 × 20 × 12 mm |
| 6 | Its circuit board's top above the tray, and the socket's centre | `power_clamp_h`, `usb_port_z` | 1.6 mm, 3.2 mm |
| 7 | Which HUB75E connector the jumpers plug into | `input_header` | "A" |
| 7 | How far the jumper plugs and power plug stand above the panel's back | `jumper_plug_h`, `power_plug_h` | 16 mm, 15 mm |
| 7 | Centres of the three connectors | `header_a_photo`, `header_b_photo`, `power_header_photo` | see file |
| 8 | Which edge of the panel is at the bottom when a cover shows the right way up | `down_edge` | "left" |
| 9 | USB-C cable: plug length and cable thickness | `usb_plug_len`, `cable_d` | 35 mm, 6 mm |
| 10 | Printer: nozzle size, heated bed | (print settings) | 0.4 mm assumed |
| – | Weight of the panel (only affects the balance figure) | `panel_mass_g` | 270 g |

`down_edge` and `input_header` matter most: they decide where the cover, the
USB-C opening and the feet go.

- `"left"` (as now) or `"right"` at the bottom: builds as it is.
- `"bottom"` with `input_header` "A": a foot would sit on a panel screw. The
  build says so; moving the feet closer (`foot_spacing` 90) fixes it.
- `"top"`, or `"bottom"` with `input_header` "B": the power connector ends up
  low on the panel, so the USB-C opening would be too close to the shelf for
  the plug and cable (40 mm or less; `usb_min_height` is 45). The build
  stops and says so. That needs a design change, not just a number.
