# Design: 3D-printed enclosure for the album display

Date: 2026-12-13. Status: approved 2026-12-13; implemented, awaiting owner measurements.

Changes since approval (the model in `hardware/enclosure/` is what was built;
where it and the text below differ, the model wins):

- The owner asked for STL files only (they slice on another computer), so no
  STEP files are exported and nothing is sliced in Cura.
- Insert positions now come from the maker's drawing of the module (the CAD
  drawing published for Adafruit product 4732), which the owner confirmed
  with calipers after a paper template showed the photo-scaled positions
  were 1 to 4 mm out. Two inserts sit exactly on the join between corner
  pieces; each belongs to one piece, whose tab carries it across the join.
- Two identical feet, each hooking under the frame and holding it 2 mm off
  the shelf, in place of one foot; the cable drops between them.
- Screw bosses are on the inside of the back plates, reaching into the
  panel's back cavity (this adds a measurement: the cavity's depth).
- The wall joins alternate: top-left and bottom-right have pockets, the
  other two have tongues and drop in from behind.
- The rear cover encloses all three connectors; its USB-C opening is a notch
  up from its rim; its screws are M3 countersunk in wells.
- The boards sit on a tray under toe-clamp plates, one per board. There is
  no slide slot to adjust the power board; change its numbers and reprint
  the tray instead.
- Four corner templates, one per corner, not two: the insert pattern is not
  exactly the same on opposite corners.
- If the USB-C opening cannot sit on the cover's bottom wall, the build
  stops with a message; there is no side-wall fallback.

## Intent

Today the album display is a bare 64×64 LED panel with an ESP32 and a USB-C
power board hanging off the back on jumper wires. The owner wants a printed
enclosure that makes it look like a finished product: something they would
put on a shelf, and could eventually sell copies of. So it has to look
finished from every side, and be repeatable to print and assemble.

It will be printed on the owner's Anycubic Kossel Pulley. The owner asked
that it not need tight tolerances to print well.

Success: the owner prints six parts with no supports, screws them onto the
panel with ordinary M3 screws, and ends up with a matte black framed display
that stands on a shelf leaning slightly back (or hangs on a wall), with one
USB-C cable leaving the back and no wiring visible.

## Goals

- Looks like a product: a slim matte black frame around the picture, bulk
  hidden behind, clean back, deliberate-looking joins.
- Every part fits the printer and prints flat with **no supports**.
- Forgiving to print: no snap fits, no press fits, generous clearances,
  screw holes with slop.
- Holds the panel by its own threaded inserts, not friction or glue.
- Stands on a shelf and can also hang on a wall.
- Electronics reachable by removing one rear cover.
- Parametric source, so a measurement can be corrected and the parts
  regenerated.

## Non-goals

- No diffuser sheet in this version. The front recess is sized so a 3 mm
  sheet can be added later (see "Front recess").
- No battery, buttons, speaker, or sensors.
- No change to the firmware, app, or wiring.
- No design for volume manufacturing (injection moulding, packaging).
- Not designed around the carrier PCB
  (`2026-12-04-esp32-panel-carrier-pcb-design.md`, still a draft). The rear
  cover only has to leave room for it.

## Anti-goals (would make this a failure even if it "works")

- Visible seams that look like a print that was too big for the bed,
  rather than a design line.
- Any part that needs supports, or a fit that only works on a well-tuned
  printer.
- Screw holes that miss the panel's inserts because positions were scaled
  from a photo.
- Covering any LEDs. The pixels run to within about 1.5 mm of the panel's
  edge.
- A back that looks unfinished, or a cable that leaves from somewhere
  awkward.
- Trapping heat.

## Constraints (facts)

### Printer and tools

- Anycubic Kossel Pulley (delta). **Round bed, 170 mm diameter** (owner's
  figure; Cura's saved 160 mm is wrong). Height 260 mm per Cura, unconfirmed
  and not limiting here.
- Design rule: **every part's footprint must fit inside a 160 mm circle**
  (5 mm margin all round).
- Nozzle assumed 0.4 mm and bed assumed heated. Both unconfirmed.
- On the owner's PC: Blender 4.5.2, UltiMaker Cura 5.12, Python 3.10. No
  CAD library is installed yet.

### Panel (measured by the owner unless noted)

- 64×64 pixels, 3 mm pitch, HUB75E. Silkscreen `P3-32S-HL1.2`.
- **192 × 192 mm**, **14.7 mm thick** (LED face to back of the plastic
  frame, owner's caliper; a vendor spec for the same module type gives
  14.66 mm).
- Weight not measured. A vendor lists a similar module at 235 g. Expect the
  finished unit to weigh about 0.6 kg.
- Back: a black plastic frame. A solid border runs round the edge (the
  inserts sit in it) and a bar about 24 mm wide runs down the middle. The
  two large areas either side of the bar are open to the circuit board.
- **8 brass threaded inserts**, believed M3 (unconfirmed). The pattern is
  the same after a 180° turn.
- Insert positions below are **from the maker's drawing, confirmed by the
  owner's calipers** (they replace the photo-scaled estimates). Back view,
  oriented as in the owner's photo (power header in the right half),
  measured from the left and top outer edges:

  | Insert | From left | From top |
  | --- | --- | --- |
  | Top left | 23 | 11 |
  | Top centre | 96 | 11 |
  | Top right | 169 | 11 |
  | Left side | 11 | 84 |
  | Right side | 181 | 108 |
  | Bottom left | 23 | 181 |
  | Bottom centre | 96 | 181 |
  | Bottom right | 169 | 181 |

- Caliper checks so far: outer edge to the near wall of an insert hole is
  **9.05 mm**, so the hole centre is about 10.3 mm in from the edge if the
  thread is M3. One side insert's centre is **108 mm** from the far
  edge (caliper 108.09; the maker's drawing gives 107.85). The owner also
  measured about 23 mm from the edge to the first insert of a row and about
  73 mm between neighbours in a row, as the drawing says.
- Connectors, back view, ±2 mm from the photo. All three have their long
  side running left to right in that view:
  - two HUB75E headers (each about 25 × 10 mm) centred about 60 mm from the
    left, one about 44 mm from the top and one about 39 mm from the bottom.
    One is the input and one the output; **which is which is not yet
    recorded**;
  - a 4-pin power header centred about 122 mm from the left and 123 mm from
    the top.
- The maker of a commercial display warns these panels are fragile around
  the edges.
- Power: up to 4 A at 5 V at full white (vendor figures). The firmware caps
  brightness at 50 % for the owner's 3 A supply, so plan for about 10 W of
  heat at worst and much less showing a typical cover.

### Electronics behind the panel

- ESP32 dev board, 30-pin, about 54 × 28 mm (not yet measured with
  calipers).
- A separate USB-C power board feeding 5 V to panel and ESP32. **Size and
  shape unknown.**
- Wired by hand with jumper wires (`docs/wiring.md`).
- The existing docs say setup codes go on a label on the unit.

### What existing products and designs showed (researched 2026-12-13)

- Tuneshine (commercial album-art display): 160 mm square, 40 mm deep wood
  case, stands on its own edge, later added wall hanging, USB-C.
- Divoom Pixoo-64 (commercial): 17.8 mm deep matte black frame, detachable
  stand and a hanging slot.
- The most-printed 64×64 frame found puts a 3.5 mm glass sheet in front and
  credits it for the clean look, but needs supports.
- One printed housing holds its panel by friction and hot glue, and users
  asked how it stays in.
- Adafruit sticks 2.6 mm black diffusion acrylic straight onto the panel
  face.
- Guides on splitting prints: flat butt joints slip; use keys or pins with
  about 0.5 mm clearance and put seams where they look intended.
- The one manufacturer drawing found (Adafruit's) shows a different back
  frame from the owner's panel, so the owner's measurements are the source.

## Approaches considered

1. **Four corner pieces, a rear cover and a foot.** *(Chosen by the
   owner.)* Each corner piece is a quarter of the frame and back, about
   100 mm square, joined to its neighbours mid-side. Thin visible edge, the
   depth hidden in a smaller rear cover. Six prints. The cost is four
   visible joins, handled by making them a design line.
2. **Side rails with separate corner caps.** Eight frame pieces. The joins
   sit near the corners, which is a familiar look, but there are twice as
   many of them to align and more parts to print. Rejected: more joins for
   no gain.
3. **One deep block, like the Tuneshine.** The frame walls run the full
   depth (about 48 mm) and the unit stands on its own edge with no foot.
   Simplest shape, but tall flat printed walls show layer lines and
   warping, the prints are longer, and it reads as chunky from the side.
   Wood carries that look; printed plastic doesn't. Rejected.
4. **Rear pod only, no frame.** Fewest prints and no seams, but the panel's
   raw edges stay exposed and unprotected. Rejected: doesn't look like a
   product.

## The design (decided)

All dimensions below are the designer's calls unless marked as the owner's.
They are starting values in a parametric model, not final.

```
side view              front view                   back view
   ┌──┐                ┌────────┬────────┐          ┌────────┬────────┐
   │  ├────┐           │        ╎        │          │   ┌─────────┐   │
   │  │    │ rear      │    LED panel    │          │   │  rear   │   │
   │  │    │ cover     ├╌╌╌╌╌╌╌╌┼╌╌╌╌╌╌╌╌┤          ├───┤  cover  ├───┤
   │  ├────┘           │        ╎        │          │   └───[USB]─┘   │
   └──┘╲ foot          └────────┴────────┘          │   └─ foot ──┘   │
  ~20  ~28 mm            200 mm square              └────────┴────────┘
```

### Overall

- **200 × 200 mm** square from the front, outer corners rounded at about
  5 mm radius.
- A **4 mm border** around the picture: 3.6 mm wall plus 0.4 mm clearance
  to the panel on each side.
- Visible edge about **20 mm deep** (3 mm recess + 14.7 mm panel + 2.4 mm
  back plate). Rear cover adds about **28 mm** over a smaller area, inset
  from every edge, so the unit reads as thin from the side. About 48 mm
  deep in total. The rear cover's depth is provisional until the
  electronics are measured.
- Matte black PLA (designer's call; it hides layer lines best).

### Front recess (owner approved)

- The frame stands **3 mm proud** of the LED face. This protects the
  panel's fragile edges and makes a shallow shadow-box.
- Nothing overlaps the LED face. No front lip.
- A 3 mm sheet (for example black LED diffusion acrylic, 192 × 192 mm) can
  be dropped in later, flush with the frame front, stuck to the panel face
  with small adhesive pads. Not part of this version.

### Corner pieces (four)

- Each is an L of frame wall with a quarter of the back plate attached,
  about 100 × 100 mm, 141 mm corner to corner.
- Back plate about 2.4 mm thick. It sits against the back of the panel's
  plastic frame.
- Each is screwed into **two of the panel's inserts** from the back. The
  panel itself is what holds the four pieces in line.
- Because the insert pattern repeats after a 180° turn, opposite corners
  share the same screw positions. The four pieces still differ in their
  share of the wiring window and the foot fixings.
- Two inserts sit almost on the centre line (about 2 mm off it). Where
  that happens, the back plate of one piece carries a small tab across the
  centre line to take the screw and washer, and its neighbour has a
  matching notch. The join in the visible wall stays exactly mid-side.
- Together their back plates leave one **window** over the panel's input
  header, power header and the space between, which the rear cover closes.
- Vent slots in the back plates, placed over the two areas where the
  panel's back is open to the circuit board, one row low and one row high.
- Printed back-plate-down. No overhangs.

### Joins between corner pieces

- One join in the exact middle of each side, four in total.
- The wall is joined by a **half-lap**: each piece's wall thins to about
  half its thickness and the two halves overlap by about 6 mm, with 0.4 mm
  clearance between the overlapping faces. This lines the walls up and
  stops a gap showing through.
- The end faces that show on the front rim and outer wall are designed to
  touch. Each has a 0.3 mm chamfer, so the visible join is a fine V-groove
  about 0.7 mm wide, and a 0.2–0.3 mm misalignment disappears into it.
- The oversized screw holes let the pieces slide along the panel until the
  joins close up.
- No glue needed. The joins are held closed by the screws into the panel
  and by the rear cover.

### Rear cover (one)

- A rounded rectangle with a flat back, about 28 mm tall, with a chamfered
  outer edge. Its footprint must fit the 160 mm circle.
- **Position and size:** centred left to right. Placed top to bottom so it
  encloses the input header with its jumper plugs, the power header with
  its plug, the ESP32 and the power board. With the input header at the
  upper position that is roughly 104 × 108 mm, starting about 30 mm from
  the top. If the input turns out to be the lower header, the cover moves
  down to suit. The model takes the input header's position as a
  parameter.
- The unused output header stays under the back plate if it sits below the
  back face of the panel's frame. If it stands proud, the plate gets a
  small opening or raised bump over it.
- Screwed to all four corner pieces, one screw each, so it also ties them
  together. Countersunk screws, so the recesses for their heads print
  cleanly against the bed.
- **USB-C opening on its bottom face**, recessed, so the cable drops
  straight down for both shelf and wall use. The opening is oversized with
  a chamfered surround so the port doesn't have to line up exactly. Sized
  for a straight plug up to 35 mm long. It needs at least 45 mm between
  the opening and the shelf; if the cover has to sit too low for that, the
  opening moves to the cover's side face instead.
- The ESP32 and the power board sit on a **separate small tray** screwed
  inside, held by loose-fit pockets and a screwed clamp bar, not clips.
  The tray is the only part that depends on the two boards' exact sizes,
  so a wrong measurement means reprinting a 20-minute part, not the cover.
  The power board's position on the tray is adjustable by a slot so its
  port can be brought up to the opening.
- Vent slots top and bottom, so warm air rises through.
- Two keyhole slots in the flat back for wall hanging on two screws, with
  the wall thickened to about 4 mm around them. On a wall the unit rests
  on the cover's flat back, so the frame floats about 28 mm off the wall.
  The wall screws' heads need a clear pocket inside, kept free of the tray
  and wiring.
- The setup label goes on the flat back, in an area marked by a fine
  engraved outline about 50 × 30 mm. No recess, because a recess on the
  face printed against the bed would need bridging.
- Printed outer-face-down, so the back takes the bed's smooth finish.

### Foot (one)

- A low wedge screwed to the two bottom corner pieces with two screws,
  removable for wall hanging.
- It has a gap in the middle so the USB-C cable can pass down and out to
  the rear.
- The unit rests on its bottom frame edge and the foot's rear tips,
  leaning back about **8°**.
- Takes stick-on rubber bumpers (bought) for grip.

### Fixings

- **M3 only.** Eight screws into the panel's inserts, four for the rear
  cover, two for the foot, plus the tray's.
- Holes for the panel screws are oversized (about 4.4 mm) and used with M3
  washers, giving about ±0.7 mm of adjustment.
- Screws into printed parts thread directly into plain 2.7 mm pilot holes
  in thick bosses. Bosses are sized so the holes can be opened up for M3
  heat-set inserts if the owner wants that for units they sell.

### Tolerance rules for the whole model

- 0.4 mm clearance wherever one part nests inside or slides past another,
  and between the frame and the panel. Faces meant to butt together (the
  visible ends of the joins) are modelled touching.
- No snap fits, press fits, or sliding fits.
- No wall thinner than 1.2 mm; no unsupported overhang steeper than 45°;
  no bridge longer than 10 mm.
- A small chamfer on every edge that touches the bed, so a squashed first
  layer doesn't spoil a fit.
- Every clearance, wall and hole size is a named parameter in one place.

### How it's made (designer's calls)

- Parts are modelled in **CadQuery** (Python code that produces exact
  solids), installed into a virtual environment inside the project. Exact
  dimensions, clean STL and STEP output, and every number adjustable.
- **Blender 4.5.2** (already installed) is used only for product renders.
  No Blender upgrade is needed.
- Cura (already installed) for slicing.

## Deliverables

Under `hardware/enclosure/` in this repo:

- The CadQuery source and one parameters file.
- `stl/` and `step/`: one file per printed part.
- `test/` prints, to be printed before the real parts:
  - two thin **corner templates**, each a one-layer copy of a corner
    piece's back plate with a lip that hooks over the panel's corner. Each
    is tried on two opposite corners, so two prints check all eight screw
    positions. (One template for the whole back would not fit the bed.)
  - a small **fit coupon** with one half-lap join, one screw boss and the
    USB-C opening, to check clearances on the owner's printer.
- Renders: front, back, side and an exploded view.
- `README.md`: parts list, hardware to buy (screw lengths, washers,
  bumpers), print settings and orientation per part, assembly order, and
  how to change a measurement and regenerate.

## Verification the builder must do

- Scripted checks on the generated parts, run on every regeneration:
  - each part's footprint fits a 160 mm circle;
  - no part intersects another, or a stand-in solid for the panel, ESP32
    and power board, in the assembled position;
  - no overhang beyond 45° and no bridge beyond 10 mm in each part's print
    orientation;
  - minimum wall thickness met; meshes are closed and printable.
- Slice every part in Cura and confirm no supports are generated and
  nothing is flagged.
- Renders reviewed by the owner before anything is printed.
- Physical order: corner templates, then fit coupon, then one corner
  piece, then the rest. Adjust parameters after each if needed.

## Left to the builder

- Exact shapes of vents, chamfers, the foot and the tray.
- Screw lengths, once insert depth is known.
- The split of the wiring window between the four corner pieces.
- Render style.
- Whether a "fuzzy skin" slicer finish on the outer walls is worth
  recommending, after a test.

## Designer's calls settled after the builder check

- **Rear cover placement:** a centred 100 × 115 mm cover would have left
  one HUB75E header straddling its wall. The cover is now placed to
  enclose the input and power headers, and only the input header's
  position is still needed (see the measurements list).
- **Screws on the centre line:** handled with a tab and notch in the back
  plates, so the visible joins stay mid-side.
- **Join type:** half-lap, because a tongue in a slot can't fit in a
  3.6 mm wall without walls thinner than 1.2 mm.
- **Seam width:** butt faces touch and are chamfered, giving a groove of
  about 0.7 mm. The 0.4 mm clearance rule applies to nesting faces only.
- **Test template:** split into two corner templates, because the insert
  pattern spans about 173 mm and can't print in one piece.
- **Cable on a shelf:** the foot has a central gap for the cable, and the
  USB-C opening has a minimum height above the shelf.
- **Vents:** placed over the open areas of the panel's back, not over the
  solid border where they would move no air.
- **Features on the bed face:** countersunk screw recesses and an engraved
  label outline, in place of counterbores and a label recess that would
  need bridging.
- **Wall hanging:** about 0.6 kg on two keyholes and four M3 screws is a
  light load; the wall is thickened round the keyholes.

## Measurements needed from the owner before final parts

The model can be built and rendered with the provisional numbers above.
These are needed before printing real parts:

1. **Insert pattern:** done. Taken from the maker's drawing and confirmed
   by caliper (see the table above).
2. **Thread and depth:** confirm an M3 screw threads in, and how deep it
   goes before bottoming.
3. **Back clearance:** whether anything on the panel's back (each header's
   shroud, the power header, capacitors, corner posts) stands above the
   back face of the plastic frame, which item, and by how much.
4. **Panel sides:** whether anything sticks out of the panel's four side
   faces (tabs, pins, posts).
5. **ESP32:** length, width, and overall height including pins.
6. **USB-C power board:** length, width, height, where the port is, how
   the wires attach, and a photo.
7. **Wiring as it is now:** a photo of the wired-up back, showing which
   HUB75E header the jumper wires plug into, and how far the jumper plugs
   and the power plug stand above the panel's back.
8. **Which way is up:** which edge of the panel is at the bottom when a
   cover shows the right way up.
9. **USB-C cable:** whether the plug is straight or right-angled.
10. **Printer:** nozzle size and whether the bed is heated.
