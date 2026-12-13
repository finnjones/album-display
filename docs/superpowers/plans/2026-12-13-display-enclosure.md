# Display Enclosure Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A parametric CadQuery model that generates every printed part of the album display's enclosure (four corner pieces, rear cover, tray, foot, test prints) as STL files, with scripted checks that each part fits the owner's printer and the assembly fits the panel.

**Architecture:** One frozen `Params` dataclass holds every number. `layout.py` turns the owner's measurements (taken on the panel's back, in "photo" coordinates) into one unit coordinate system and decides where the cover, tray and foot go. Each part module is a pure function `Params -> cadquery solid` in assembled position; `assembly.py` lists the parts with their print orientation; `checks.py` and `build.py` verify and export. Blender renders the exported STLs.

**Tech Stack:** Python 3.10, CadQuery 2.7.0 (cadquery-ocp 7.8.1), trimesh 5.2.5, numpy, pytest 9.2; Blender 4.5.2 (headless, for preview images only). No slicing: the owner slices on another computer (owner's instruction, 2026-12-13).

**Spec:** `docs/superpowers/specs/2026-12-13-display-enclosure-design.md` (approved by the owner 2026-12-13; the owner also confirmed PLA). Wiring context: `docs/wiring.md`.

## Global Constraints

- Everything lives under `hardware/enclosure/`. Nothing under `firmware/`, `android/` or `tools/` is touched. Never open or search `firmware/include/secrets.h`; use `git grep` if firmware must be searched at all.
- Python runs from a virtual environment at `hardware/enclosure/.venv` (ignored by git). Nothing is installed into the system Python. No Blender upgrade.
- Commands run from `hardware/enclosure/`. Python: `.venv/Scripts/python.exe`. Tests: `.venv/Scripts/python.exe -m pytest -q`.
- Bed rule: every part, in its print orientation, has a footprint that fits a **160 mm circle** (bed is 170 mm round).
- Print rules: no supports; no overhang steeper than **45°** from vertical; no bridge longer than **10 mm**; no wall thinner than **1.2 mm**; a chamfer on every edge that touches the bed.
- Fit rules: **0.4 mm** clearance wherever parts nest or slide past each other and between frame and panel; faces meant to butt (the visible ends of the joins) are modelled touching; no snap fits or press fits.
- Fixings are **M3 only**. Panel-screw holes are **4.4 mm**; screws into printed plastic use **2.7 mm** pilot holes in bosses at least **7 mm** across.
- Fixed dimensions from the spec: panel **192 × 192 × 14.7 mm**; outer frame **200 × 200 mm**, corner radius **5 mm**; frame wall **3.6 mm**; front recess **3 mm**; back plate **2.4 mm**; rear cover about **28 mm** tall; lean **8°**; half-lap overlap **6 mm**; seam chamfer **0.3 mm**; keyhole wall **4 mm**; label outline **50 × 30 mm**; USB-C plug allowance **35 mm** long, opening at least **45 mm** above the shelf.
- Every number above, and every other dimension, is a named field of `Params`. No part module contains a bare dimension.
- Material is PLA. Layer height assumed 0.2 mm, nozzle 0.4 mm.
- The owner's measurements are provisional (spec, "Measurements needed"). The model must regenerate cleanly when they change.
- Work on `master` in the main checkout, following the repo's existing practice. Commit only files this plan creates or changes; never push, stash, reset or switch branches; leave `docs/superpowers/specs/2026-12-04-esp32-panel-carrier-pcb-design.md` alone. Commit messages use the repo's style (`feat(hw): …`, `docs: …`, `chore: …`) and end with the implementing model's `Co-Authored-By` line.
- Nothing is sent to the printer. The owner prints.

## Review Focus

1. **A measurement changes** (an insert moves 2 mm, the input header is the other one, a different edge is "down", the power board is larger): the model still builds and every check still passes, or fails with a message naming the parameter. → Task 7 parametrised test.
2. **Something on the panel's back stands proud** of its frame (header shrouds, power header): the back plate must not sit on it. → Task 2 keep-outs include a proud allowance; Task 3 tests the relief; Task 7 interference check.
3. **The USB-C plug can't be pushed in** because the foot, the shelf or the frame is in the way. → Task 4 and Task 5 test a plug-and-cable keep-out solid.
4. **A screw can't be reached** in the documented assembly order (under the foot, under the tray, behind a wall). → Task 7 access-cylinder test.
5. **Elephant's foot or a slightly oversized print closes a fit.** → Task 1 `bed_chamfer_ok` check applied to every part in Task 7; Task 6 fit coupon lets the owner measure their printer before the long prints.

## File Map

| Path | Responsibility |
|---|---|
| `hardware/enclosure/requirements.txt` | pinned Python packages |
| `hardware/enclosure/enclosure/params.py` | `Params`, defaults, validation |
| `hardware/enclosure/enclosure/layout.py` | photo-to-unit coordinates; insert, header and keep-out positions; cover, tray and foot placement |
| `hardware/enclosure/enclosure/panel.py` | stand-in solids: panel, headers, plugs, ESP32, power board, USB plug and cable |
| `hardware/enclosure/enclosure/corner.py` | the four corner pieces |
| `hardware/enclosure/enclosure/cover.py` | rear cover and tray |
| `hardware/enclosure/enclosure/foot.py` | foot |
| `hardware/enclosure/enclosure/testprints.py` | corner templates and fit coupon |
| `hardware/enclosure/enclosure/assembly.py` | part list with print orientation, screws, assembly order |
| `hardware/enclosure/enclosure/checks.py` | bed fit, interference, overhang, bridge, bed chamfer, mesh checks |
| `hardware/enclosure/build.py` | generate, check, export `stl/`, write `out/report.txt` |
| `hardware/enclosure/render.py` | Blender script: four views to `renders/` |
| `hardware/enclosure/tests/test_*.py` | one test file per module |
| `hardware/enclosure/README.md` | parts, hardware to buy, print settings, assembly, how to change a measurement |

## Coordinate systems (used by every task)

- **Photo frame:** how the owner measured. Looking at the panel's back as in the owner's ruler photo, `L` = mm from the left edge, `T` = mm from the top edge.
- **Unit frame:** the finished unit seen from the back. Origin at the panel's centre; `x` to the right, `y` up, `z` towards the viewer (rearward). The back face of the panel's plastic frame is `z = 0`; the LED face is `z = -14.7`; the front of the frame rim is `z = -17.7`; the back plate occupies `0 ≤ z ≤ 2.4`.
- `Params.down_edge` names which photo-frame edge is at the bottom in use. Mapping `(L, T) -> (x, y)`:
  `bottom`: `(L-96, 96-T)`; `left`: `(T-96, L-96)`; `top`: `(96-L, T-96)`; `right`: `(96-T, 96-L)`.
- Default `down_edge = "left"` (the firmware has no rotation setting, and the panel's silkscreen reads upright that way). Default `input_header = "A"` (the header nearer the photo's top, silkscreened J1). Both are provisional until the owner confirms.
- Corner pieces are named by unit-frame quadrant seen from the back: `TL`, `TR`, `BL`, `BR`.

---

### Task 1: Environment, parameters and checks

**Files:**
- Create: `hardware/enclosure/requirements.txt`, `enclosure/__init__.py`, `enclosure/params.py`, `enclosure/checks.py`, `tests/test_params.py`, `tests/test_checks.py`
- Modify: `.gitignore` (add `hardware/enclosure/.venv/`, `hardware/enclosure/out/`, `__pycache__/`, `.pytest_cache/`)

**Interfaces:**
- Produces: `Params` (frozen dataclass; `Params()` is the default; `dataclasses.replace` makes variants) with `validate() -> None` raising `ValueError` naming the offending field. Fields carry every value in Global Constraints plus: `inserts_photo: tuple[tuple[float, float], ...]` (the spec's eight `(L, T)` pairs), `header_a_photo=(60.0, 44.0)`, `header_b_photo=(60.0, 153.0)`, `power_header_photo=(122.0, 123.0)`, `header_size=(25.0, 10.0)`, `power_header_size=(15.0, 13.0)`, `back_proud=1.5`, `jumper_plug_h=16.0`, `power_plug_h=15.0`, `esp32_size=(54.0, 28.0, 25.0)`, `power_board_size=(30.0, 20.0, 12.0)`, `usb_opening=(13.0, 7.5)`, `cover_wall=2.0`, `boss_h=6.0`, `foot_depth=45.0`, `foot_width=140.0`, `cable_gap=30.0`, `keyhole_spacing=60.0`, `down_edge`, `input_header`.
- Produces in `checks.py`: `min_circle_diameter(solid) -> float` (smallest circle round the XY footprint); `interference(a, b) -> float` (shared volume, mm³); `overhang_faults(solid, max_deg, max_bridge) -> list[str]` (downward faces steeper than `max_deg` from vertical that are above the bed and are not bridges of `max_bridge` or less); `bed_chamfer_ok(solid) -> bool` (cross-section at 0.05 mm above the bed lies inside the cross-section at 0.6 mm); `mesh_faults(solid) -> list[str]` (not watertight, not a single volume).

- [ ] **Step 1: Create the venv and install.** `python -m venv .venv`, then `.venv/Scripts/python.exe -m pip install -r requirements.txt` with `cadquery==2.7.0`, `trimesh==5.2.5`, `numpy`, `pytest==9.2.0`. Check: `.venv/Scripts/python.exe -c "import cadquery; print(cadquery.__version__)"` prints `2.7.0`.
- [ ] **Step 2: Failing tests.**

```python
# test_params.py
def test_defaults_validate():            Params().validate()
def test_eight_inserts():                assert len(Params().inserts_photo) == 8
def test_thin_wall_rejected():           # replace(frame_wall=1.0) -> ValueError mentioning "frame_wall"
def test_bad_down_edge_rejected():       # replace(down_edge="up") -> ValueError mentioning "down_edge"
def test_outer_size_is_200():            # panel 192 + 2*(0.4 + 3.6) == 200.0

# test_checks.py  (cq boxes as fixtures)
def test_circle_of_100_square():         # box 100x100x5 -> 141.4 ± 0.1
def test_interference_overlap():         # two 10 mm cubes offset 5 mm in x -> 500 ± 1
def test_interference_touching_is_zero():
def test_overhang_flags_t_shape():       # 30 mm overhanging arm -> one fault
def test_overhang_allows_8mm_bridge():   # slot bridged over 8 mm -> no fault
def test_overhang_allows_45_chamfer():
def test_bed_chamfer_detects_square_edge()   # plain box -> False; box with 0.4 bottom chamfer -> True
def test_mesh_faults_clean_box():        # []
```

- [ ] **Step 3: Run; expect import errors.**
- [ ] **Step 4: Implement `params.py` and `checks.py`.** Overhang check: tessellate at 0.05 mm, take triangles whose normal is within 45° of straight down and whose centroid is more than 0.05 mm above the part's lowest point, group them by adjacency, and treat a group as a bridge when the short side of its minimum-area XY rectangle is `max_bridge` or less and it is bounded by solid on both long sides.
- [ ] **Step 5: Run tests; expect all pass.**
- [ ] **Step 6: Commit** — `chore(hw): enclosure CAD environment, parameters and print checks`.

### Task 2: Layout and stand-in solids

**Files:**
- Create: `enclosure/layout.py`, `enclosure/panel.py`, `tests/test_layout.py`, `tests/test_panel.py`

**Interfaces:**
- Consumes: `Params`.
- Produces in `layout.py`: `to_unit(p, L, T) -> tuple[float, float]`; `inserts(p) -> list[tuple[float, float]]`; `quadrant_of(x, y) -> str`; `inserts_by_corner(p) -> dict[str, list[tuple[float, float]]]`; `input_header(p)`, `output_header(p)`, `power_header(p)` each `-> Rect` (`Rect` = `x0, y0, x1, y1` in unit frame); `cover_rect(p) -> Rect`; `tray_rect(p) -> Rect`; `usb_port(p) -> tuple[float, float, float]` (centre of the opening on the cover's bottom wall); `cover_screws(p) -> dict[str, tuple[float, float]]` (one per corner); `foot_screws(p) -> list[tuple[float, float]]`; `open_areas(p) -> list[Rect]` (where the panel's back is open to its circuit board: photo-frame `L` 14–80 and 112–178, `T` 16–176, converted).
- Produces in `panel.py`: `panel_body(p)`, `header_keepouts(p)` (each header's footprint raised `back_proud` above `z = 0`), `plug_keepouts(p)` (jumper plugs over the input header to `jumper_plug_h`; power plug to `power_plug_h`), `esp32_keepout(p)`, `power_board_keepout(p)`, `usb_plug_keepout(p)` (13 × 7.5 mm plug, 35 mm long, pointing down from `usb_port`, plus a 6 mm cable continuing to the shelf and bending rearward), `shelf_plane(p)` (the shelf as a thick slab in unit coordinates for the 8° lean).

- [ ] **Step 1: Failing tests.**

```python
def test_to_unit_all_four_edges():
    # (L,T)=(0,0): bottom -> (-96, 96); left -> (-96,-96); top -> (96,-96); right -> (96, 96)
def test_insert_pattern_is_180_symmetric():   # every (x,y) has a partner within 2.5 mm of (-x,-y)
def test_two_inserts_per_corner():            # for each of the four down_edge values
def test_default_corner_assignment():
    # down=left: BL holds the inserts near (-87, -73) and (-13, -86.5);
    # exactly two inserts (near (-86.5, 2) in TL and (86, -2) in BR) lie within 3 mm of a centre line (the tab cases)
def test_cover_encloses_input_and_power_headers():   # both Rects inside cover_rect shrunk by cover_wall
def test_cover_excludes_nothing_needed():            # tray_rect inside cover_rect; esp32 and power board fit in tray_rect
def test_cover_fits_bed():                           # diagonal of cover_rect + 2*corner allowance <= 160
def test_cover_centre_is_left_right_centred_within_8mm():
def test_cover_screws_one_per_corner():
def test_usb_port_at_least_45_above_shelf():
def test_input_header_b_moves_cover():               # replace(input_header="B") -> cover_rect differs, still encloses
def test_panel_body_dimensions():                    # 192 x 192, z from -14.7 to 0
def test_keepouts_do_not_overlap_each_other():
```

- [ ] **Step 2: Run; expect failures.**
- [ ] **Step 3: Implement.** `cover_rect` is the bounding box of the input header, the power header and `tray_rect`, grown by 3 mm plus `cover_wall`, then widened symmetrically about `x = 0` only as far as the 160 mm circle allows. `tray_rect` is placed in the free space inside the cover with the power board against the cover's bottom wall. If no placement satisfies the bed rule or the 45 mm rule, raise `ValueError` naming the parameters involved.
- [ ] **Step 4: Run tests; expect all pass.**
- [ ] **Step 5: Commit** — `feat(hw): enclosure layout and panel stand-ins`.

### Task 3: Corner pieces

**Files:**
- Create: `enclosure/corner.py`, `tests/test_corner.py`

**Interfaces:**
- Consumes: `layout.*`, `panel.*`, `Params`.
- Produces: `corner_piece(p, which: str) -> cq.Workplane` in assembled position, `which` in `("TL", "TR", "BL", "BR")`; `PRINT_ROTATION_CORNER` (the transform that puts the back plate's outer face on the bed).

Geometry decisions:
- Frame wall from `z = -17.7` to `z = 2.4`, outer face on the 200 mm square with 5 mm corner radius, inner face 0.4 mm off the panel. A 0.6 mm chamfer on the front outer edge; bed chamfer on the back outer edge.
- Back plate `0 ≤ z ≤ 2.4` over the piece's quadrant, with: a 4.4 mm hole at each of its two inserts; openings over the input header and the power header (each header `Rect` grown 3 mm); a 1.2 mm deep relief on the inside over the output header; vent slots 2 mm wide, 14 mm long, in two rows inside `open_areas`, none within 8 mm of a hole, boss or seam.
- Where an insert lies within 6 mm of a seam, the owning piece's plate carries a tab reaching 8 mm past the seam, 16 mm wide, and the neighbour has the matching notch with 0.4 mm clearance.
- Wall join at each seam: the outer faces and the front 4 mm of the wall butt at the centre line with a 0.3 mm chamfer on each visible edge. Below that, the inner half of one piece's wall extends 6 mm past the centre as a tongue into a pocket in the other, 0.4 mm clearance, tongue top and pocket roof cut at 45°. Going round the unit anticlockwise from the back, each piece has a tongue on its leading end and a pocket on its trailing end.
- Bosses on the outside of the plate, 7 mm across and 6 mm tall, with blind 2.7 mm pilots: one at `cover_screws(p)[which]`; on `BL` and `BR` one at each `foot_screws` position; two for the tray wherever `tray_rect` falls.

- [ ] **Step 1: Failing tests** (each parametrised over the four pieces unless noted):

```python
def test_single_solid_and_clean_mesh()
def test_z_extent():                       # zmin == -17.7, zmax == 2.4 + 6.0 (boss), plate top at 2.4
def test_footprint_fits_bed():             # min_circle_diameter(print pose) <= 160
def test_two_panel_screw_holes_at_inserts():   # point at each insert, z=1.2, is outside the solid; 4 mm away is inside
def test_no_interference_with_panel_or_keepouts()   # panel_body, header_keepouts, plug_keepouts
def test_output_header_relief_exists():    # point 0.6 mm above z=0 over the output header is outside the solid
def test_no_front_lip():                   # no material with |x|,|y| < 96.4 at z < -14.7
def test_neighbours_do_not_interfere():    # interference(piece, next piece) < 0.01 for all four seams
def test_visible_seam_closed():            # distance between neighbours at the outer face <= 0.01
def test_lap_overlaps_6mm():               # at each seam a probe 3 mm past the centre, mid wall height, inner half, is inside the tongue piece
def test_seam_is_mid_side():               # outer-face seam at x == 0 or y == 0 within 0.01
def test_print_pose_has_no_overhang_faults()
def test_bed_chamfer_ok()
def test_cover_boss_present_in_each_piece()
```

- [ ] **Step 2: Run; expect failures.**
- [ ] **Step 3: Implement `corner_piece`.** Build the full ring and plate once, cut features, then intersect with the quadrant (plus tab, minus notch, plus tongue, minus pocket).
- [ ] **Step 4: Run tests; expect all pass.**
- [ ] **Step 5: Commit** — `feat(hw): enclosure corner pieces`.

### Task 4: Rear cover and tray

**Files:**
- Create: `enclosure/cover.py`, `tests/test_cover.py`

**Interfaces:**
- Consumes: `layout.cover_rect`, `tray_rect`, `usb_port`, `cover_screws`, `panel.*`.
- Produces: `rear_cover(p) -> cq.Workplane`, `tray(p) -> cq.Workplane` (assembled position); `PRINT_ROTATION_COVER` (flat back on the bed), `PRINT_ROTATION_TRAY`.

Geometry decisions:
- Cover: rounded rectangle on `cover_rect`, corner radius 8 mm, from `z = 2.4` to `z = 2.4 + 28`, wall and back `cover_wall` thick, 2 mm chamfer round the back edge. Its rim sits on the back plates.
- Four screw wells, 7 mm bore, from the back face down to a 3 mm floor resting on each cover boss; 3.4 mm hole through the floor.
- USB-C opening `usb_opening` through the bottom wall at `usb_port`, with a 1.5 mm chamfered surround on the outside.
- Vent slots (2 × 14 mm) in the top and bottom walls, clear of the wells and the USB opening.
- Two keyhole slots in the back, `keyhole_spacing` apart, centred left to right in the upper third, 8.5 mm entry and 4.5 mm slot running upward, with the back thickened to 4 mm in a 16 mm patch round each. The space behind each patch is kept clear to 8 mm depth (checked against the tray and keep-outs).
- Label outline: a 0.4 mm wide, 0.3 mm deep groove tracing a 50 × 30 mm rectangle with 2 mm corner radius on the back face, below the keyholes.
- Tray: a 2 mm plate on `tray_rect` with a pocket outline (1.6 mm ribs, 0.5 mm clearance) for the ESP32 and for the power board, a slot letting the power board slide 4 mm towards the USB opening, one clamp-bar boss pair per board, and two 3.4 mm holes over the tray bosses. The clamp bars are two extra small solids returned by `clamp_bars(p) -> list[cq.Workplane]`.

- [ ] **Step 1: Failing tests.**

```python
def test_cover_fits_bed_and_clean_mesh()
def test_cover_height_28()
def test_cover_clears_all_keepouts():        # plugs, esp32, power board, header keep-outs: interference < 0.01
def test_cover_does_not_touch_corner_pieces_except_at_rim()   # interference < 0.01 with each piece
def test_four_wells_over_four_bosses():      # well axis within 0.05 of each cover_screws position
def test_usb_opening_through_bottom_wall():  # probe at usb_port is outside the solid
def test_usb_plug_keepout_clear_of_cover()
def test_keyholes_clear_inside():            # 8 mm clear behind each, against tray and keep-outs
def test_keyhole_wall_is_4mm()
def test_label_groove_is_bridgeable():       # overhang_faults == [] in print pose
def test_cover_print_pose_no_overhang_faults()
def test_cover_bed_chamfer_ok()
def test_tray_holds_boards():                # keep-out footprints inside pockets with 0.5 clearance
def test_tray_fits_bed_no_overhang()
```

- [ ] **Step 2: Run; expect failures.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run tests; expect all pass.**
- [ ] **Step 5: Commit** — `feat(hw): enclosure rear cover and electronics tray`.

### Task 5: Foot

**Files:**
- Create: `enclosure/foot.py`, `tests/test_foot.py`

**Interfaces:**
- Consumes: `layout.foot_screws`, `panel.shelf_plane`, `panel.usb_plug_keepout`.
- Produces: `foot(p) -> cq.Workplane` (assembled position); `PRINT_ROTATION_FOOT` (mounting flange on the bed); `lean_angle(p) -> float` (degrees, computed from the foot's and frame's contact points).

Geometry decisions:
- A 3 mm flange lying on the back plates across the bottom two corner pieces, `foot_width` wide and 25 mm tall, with two countersunk 3.4 mm holes at `foot_screws`.
- Two prongs, 12 mm wide, one at each end of the flange, reaching `foot_depth` rearward. Their undersides lie on the shelf plane for an 8° lean. A gusset joins each prong to the flange.
- The flange is cut away over the middle `cable_gap` to its lower edge, so the cable can pass.
- A 10 mm flat on the underside of each prong tip for a stick-on bumper.

- [ ] **Step 1: Failing tests.**

```python
def test_lean_is_8_degrees():                # 8.0 ± 0.2
def test_foot_fits_bed_and_clean_mesh()
def test_foot_clear_of_cover_and_corner_pieces()    # interference < 0.01
def test_cable_gap_clear():                  # usb_plug_keepout does not intersect the foot
def test_foot_does_not_go_below_shelf():     # interference(foot, shelf_plane) < 0.01
def test_centre_of_mass_between_contacts():  # panel 0.27 kg + parts at PLA density: CoM projects inside the support span with >= 10 mm margin
def test_foot_print_pose_no_overhang_faults()
def test_foot_bed_chamfer_ok()
```

- [ ] **Step 2: Run; expect failures.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run tests; expect all pass.**
- [ ] **Step 5: Commit** — `feat(hw): enclosure foot`.

### Task 6: Test prints

**Files:**
- Create: `enclosure/testprints.py`, `tests/test_testprints.py`

**Interfaces:**
- Consumes: `layout.inserts_by_corner`, `corner.corner_piece` (for the join profile), `Params`.
- Produces: `corner_template(p, which: str) -> cq.Workplane` for `which` in `("TL", "TR")`; `fit_coupon(p) -> list[cq.Workplane]` (two solids that join).

Geometry decisions:
- Corner template: a 0.6 mm plate covering the quadrant, a lip 1.2 mm thick and 4 mm tall along its two outer edges that hooks over the panel's corner (0.4 mm clearance), a 3.4 mm hole at each insert, and its name embossed 0.3 mm deep. `TL` is also used on the opposite corner (`BR`), and `TR` on `BL`.
- Fit coupon: two 40 mm lengths of frame wall with a strip of back plate, cut from two neighbouring corner pieces at a seam so the join is the real one; one of them also carries one cover boss with its pilot, one 4.4 mm panel-screw hole, and a 20 mm stub of cover wall with the USB-C opening.

- [ ] **Step 1: Failing tests.**

```python
def test_template_holes_match_inserts():         # both templates; also against the opposite corner rotated 180°
def test_template_fits_bed_and_prints_flat()
def test_coupon_halves_join_like_real_seam():    # interference < 0.01; outer faces flush within 0.01
def test_coupon_has_boss_hole_and_usb_opening()
def test_coupon_fits_bed_no_overhang()
```

- [ ] **Step 2: Run; expect failures.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run tests; expect all pass.**
- [ ] **Step 5: Commit** — `feat(hw): enclosure corner templates and fit coupon`.

### Task 7: Assembly checks and export

**Files:**
- Create: `enclosure/assembly.py`, `build.py`, `tests/test_assembly.py`, `tests/test_variants.py`
- Generates (committed): `stl/*.stl`

**Interfaces:**
- Consumes: every part function and print rotation.
- Produces: `Part` (name, solid in assembled position, print rotation, removal order); `parts(p) -> list[Part]`; `test_parts(p) -> list[Part]`; `Screw` (head position, axis, length, which parts it passes through, assembly step); `screws(p) -> list[Screw]`; `check_all(p) -> list[str]` (empty when everything passes). `build.py` CLI: `python build.py` writes `stl/<name>.stl` in print orientation and `out/report.txt`; exits non-zero if `check_all` returns anything.
- Part names: `corner_tl`, `corner_tr`, `corner_bl`, `corner_br`, `rear_cover`, `tray`, `clamp_bar_esp32`, `clamp_bar_power`, `foot`, `template_tl`, `template_tr`, `coupon_a`, `coupon_b`.
- Assembly order: corner pieces onto panel (8 screws) → wiring → tray (2 screws) and clamp bars → rear cover (4 screws) → foot (2 screws).

- [ ] **Step 1: Failing tests.**

```python
# test_assembly.py
def test_every_part_fits_bed()
def test_no_pair_of_parts_interferes()            # all pairs, plus panel and every keep-out, < 0.01 mm³
def test_every_part_prints_without_support()      # overhang_faults == []
def test_every_part_has_bed_chamfer()
def test_every_part_mesh_clean()
def test_screw_access():       # a 6 mm cylinder, 30 mm long, from each screw head outward, hits only parts fitted in a later step
def test_no_screw_hidden_under_foot_or_tray_that_must_come_out_first()
def test_total_depth():        # assembled zmax - zmin == 17.7 + 2.4 + 28 within 0.5
def test_check_all_empty_for_defaults()

# test_variants.py  (Review Focus 1)
@pytest.mark.parametrize("down_edge", ["left", "right", "top", "bottom"])
@pytest.mark.parametrize("input_header", ["A", "B"])
def test_variant_builds_and_passes(down_edge, input_header):   # check_all == []
def test_inserts_shifted_2mm_still_pass()        # every insert moved +2/-2 mm along its edge
def test_larger_power_board_passes_or_names_parameter()   # (40, 30, 15): passes, or ValueError mentions "power_board_size"
def test_taller_wiring_grows_cover_not_breaks()  # jumper_plug_h=20 with cover height raised to match
```

- [ ] **Step 2: Run; expect failures.**
- [ ] **Step 3: Implement `assembly.py` and `build.py`.** Fix whatever the variant tests expose in earlier modules, with a test in that module's own file for each fix.
- [ ] **Step 4: Run the whole suite; expect all pass.** Then `python build.py`; expect exit 0, thirteen STL files and `out/report.txt` listing each part's bed circle, height and volume.
- [ ] **Step 5: Commit** — `feat(hw): enclosure assembly checks and print files`.

### Task 8: Preview images (owner review gate)

**Files:**
- Create: `render.py`
- Generates (committed): `renders/front.png`, `renders/back.png`, `renders/side.png`, `renders/exploded.png`

- [ ] **Step 1: Export assembled-position STLs** for the render (`build.py --assembled` writes `out/assembled/<name>.stl`, plus `out/assembled/panel.stl` from `panel_body`).
- [ ] **Step 2: Write `render.py`** for `blender.exe --background --python render.py`: import the STLs, matte black material on printed parts, the panel face as a 64 × 64 emissive grid showing a bundled test image, neutral studio lighting, 1600 × 1200, Cycles at 128 samples. The exploded view offsets parts along `z` in assembly order.
- [ ] **Step 3: Run it.** Expect four PNG files. Open each and confirm: frame joins visible only as fine lines; no part floating or intersecting; USB opening on the bottom of the cover; foot under the cover with the cable gap in the middle.
- [ ] **Step 4: Commit** — `feat(hw): enclosure renders`.
- [ ] **Step 5: Stop and show the owner the four renders.** Nothing in Task 9 is final until they have seen them.

### Task 9: Guide

**Files:**
- Create: `hardware/enclosure/README.md`
- Modify: `docs/superpowers/specs/2026-12-13-display-enclosure-design.md` (status line only: "approved 2026-12-13; implemented, awaiting owner measurements")

- [ ] **Step 1: Write the README** with these sections, in the repo's plain style: what's in the folder; parts to print (name, file, bed circle and height from `out/report.txt`; orientation is as exported); hardware to buy (M3 screw lengths per location computed from `screws(p)`, washers, bumpers); print settings (PLA, 0.2 mm layers, 3 walls, 20 % infill, no supports, brim only if corners lift); **print order** (two corner templates → fit coupon → one corner piece → the rest) with what to check at each stage and which parameter to change if it's off; assembly steps in the order from `assembly.py`; wall hanging; the optional upgrade to M3 heat-set inserts in the bosses; how to change a measurement (`params.py`, then `python build.py`); the list of measurements still provisional, copied from the spec with their current values.
- [ ] **Step 2: Check it against the model.** Every part name, screw count and length in the README matches `parts(p)` and `screws(p)`; every command in it runs.
- [ ] **Step 3: Commit** — `docs: enclosure print and assembly guide`.
