"""Every dimension of the enclosure, in one place.

All lengths are millimetres. Values marked PROVISIONAL are estimates that the
owner still has to measure (see the design spec, "Measurements needed"). Change
a value here, then run `python build.py` to regenerate every part.

"Photo" coordinates are how the owner measured the panel: looking at the
panel's back as in the ruler photo, L = distance from the left edge and
T = distance from the top edge.
"""

from __future__ import annotations

from dataclasses import dataclass

DOWN_EDGES = ("left", "right", "top", "bottom")
INPUT_HEADERS = ("A", "B")


@dataclass(frozen=True)
class Params:
    # ---- panel (owner's measurements) -------------------------------------
    panel_size: float = 192.0
    panel_thickness: float = 14.7
    # (L, T) of the eight threaded inserts, from the maker's drawing of this module (the CAD
    # drawing published for Adafruit product 4732): two rows of three 85 mm either side of the
    # centre line with the holes 73 mm apart, and one hole on each other side, 85 mm out and
    # 12 mm off the centre line. The owner confirmed it with calipers on the panel itself.
    inserts_photo: tuple = (
        (23.0, 11.0),
        (96.0, 11.0),
        (169.0, 11.0),
        (11.0, 84.0),
        (181.0, 108.0),
        (23.0, 181.0),
        (96.0, 181.0),
        (169.0, 181.0),
    )
    # Centres of the connectors, (L, T). PROVISIONAL.
    header_a_photo: tuple = (60.0, 44.0)  # HUB75E header nearer the photo's top (silkscreen J1)
    header_b_photo: tuple = (60.0, 153.0)  # HUB75E header nearer the photo's bottom
    power_header_photo: tuple = (122.0, 123.0)
    header_size: tuple = (25.0, 10.0)  # along L, along T
    power_header_size: tuple = (15.0, 13.0)
    # Areas where the panel's back is open to its circuit board, (L0, T0, L1, T1). PROVISIONAL.
    open_areas_photo: tuple = ((14.0, 16.0, 80.0, 176.0), (112.0, 16.0, 178.0, 176.0))
    cavity_depth: float = 9.0  # back face of the panel's frame down to its circuit board. PROVISIONAL.
    component_allowance: float = 3.0  # height kept clear above the circuit board for small parts
    back_proud: float = 1.5  # how far a connector may stand above the frame's back face. PROVISIONAL.
    down_edge: str = "left"  # which photo edge is at the bottom in use. PROVISIONAL.
    input_header: str = "A"  # which HUB75E header the jumper wires plug into. PROVISIONAL.

    # ---- electronics (PROVISIONAL until measured) --------------------------
    jumper_plug_h: float = 16.0  # jumper plugs above the frame's back face
    power_plug_h: float = 15.0
    esp32_size: tuple = (54.0, 28.0, 23.0)  # length, width, height with jumper wires on its pins
    power_board_size: tuple = (30.0, 20.0, 12.0)  # length (port end first), width, height
    usb_opening: tuple = (13.0, 7.5)  # width, height of the hole for the USB-C plug
    usb_plug_len: float = 35.0
    usb_min_height: float = 45.0  # opening to shelf, at least
    cable_d: float = 6.0
    usb_port_z: float = 3.2  # centre of the USB-C socket above the tray
    screw_head_d: float = 8.0  # room kept clear round each panel screw (head and washer)
    screw_head_h: float = 3.5

    # ---- frame --------------------------------------------------------------
    clearance: float = 0.4
    frame_wall: float = 3.6
    recess: float = 3.0  # frame front stands this far proud of the LED face
    back_plate: float = 2.4
    corner_radius: float = 5.0
    rim_chamfer: float = 0.6
    bed_chamfer: float = 0.4
    seam_chamfer: float = 0.3
    lap_len: float = 6.0
    lap_front_solid: float = 4.0  # front part of the wall that is a plain butt joint
    panel_hole_d: float = 4.4
    clear_hole_d: float = 3.4
    pilot_d: float = 2.7
    boss_d: float = 7.0
    inside_boss_h: float = 4.0
    tab_trigger: float = 6.0  # an insert this close to a seam gets a tab
    tab_reach: float = 8.0
    tab_width: float = 16.0
    vent_w: float = 2.0
    vent_len: float = 14.0
    vent_pitch: float = 6.0
    vent_gap: float = 4.0  # between one row of slots and the next
    vent_keep: float = 8.0  # slots stay this far from joins, screws and connectors
    header_margin: float = 3.0

    # ---- rear cover and tray ------------------------------------------------
    cover_h: float = 28.0
    cover_wall: float = 2.0
    cover_radius: float = 8.0
    cover_chamfer: float = 2.0
    well_d: float = 7.0
    well_floor: float = 3.0
    keyhole_spacing: float = 60.0
    keyhole_head_d: float = 8.5
    keyhole_slot_w: float = 4.5
    keyhole_slot_len: float = 8.0
    keyhole_wall: float = 4.0
    keyhole_patch: float = 16.0
    keyhole_clear: float = 8.0
    label_size: tuple = (50.0, 30.0)
    label_groove_w: float = 0.8
    label_groove_d: float = 0.4
    usb_chamfer: float = 1.0  # round the outside of the USB-C opening
    slit_rim: float = 6.0  # vent slits in the cover walls start this far above its rim
    tray_t: float = 2.0
    rib: float = 1.6
    rib_h: float = 3.0
    board_clear: float = 0.5
    clamp_overlap: float = 4.0  # how far a clamp plate reaches over the end of its board
    clamp_t: float = 3.0
    clamp_finger: float = 5.0  # the power board's clamp presses only on this much of each corner, leaving its wires free
    esp32_clamp_h: float = 5.0  # top of the ESP32's circuit board above the tray (it lies pins-up). PROVISIONAL.
    power_clamp_h: float = 1.6  # top of the power board's circuit board above the tray. PROVISIONAL.
    toe_zone: float = 9.0  # strip of tray beyond one end of each board, for its clamp
    lug_w: float = 9.0  # strip of tray beside the power board, for a tray screw

    # ---- feet (two the same) --------------------------------------------------
    lean_deg: float = 8.0
    foot_spacing: float = 100.0  # centre to centre; the cable drops between them
    foot_flange_w: float = 44.0  # the part that screws to the back
    foot_flange_t: float = 3.0
    foot_flange_h: float = 32.0
    foot_screw_edge: float = 6.0  # screw centres below the top of the flange
    foot_screw_offset: float = 14.0  # screw centres either side of the fin
    foot_depth: float = 45.0  # how far the fin reaches behind the back plate
    foot_tip_h: float = 6.0
    prong_w: float = 12.0  # thickness of the fin
    foot_lift: float = 2.0  # how far the feet hold the frame's rear-bottom edge above the shelf
    foot_setback: float = 3.0  # the feet stop this far behind the front of the frame
    panel_mass_g: float = 270.0  # PROVISIONAL
    pla_density: float = 1.24  # g per cm3

    # ---- test prints ------------------------------------------------------------
    template_t: float = 0.8
    template_lip: float = 1.2
    template_lip_h: float = 4.0
    template_mark: float = 5.0  # square holes that tell the two templates apart
    coupon_len: float = 30.0  # length of frame wall on each half of the fit coupon
    coupon_plate: float = 22.0  # width of back plate on each half

    # ---- printing rules -------------------------------------------------------
    min_wall: float = 1.2
    max_bridge: float = 10.0
    max_overhang_deg: float = 45.0
    bed_circle_d: float = 160.0

    # ---- derived ----------------------------------------------------------------
    @property
    def half(self) -> float:
        """Half the panel's width."""
        return self.panel_size / 2.0

    @property
    def outer_size(self) -> float:
        return self.panel_size + 2.0 * (self.clearance + self.frame_wall)

    @property
    def outer_half(self) -> float:
        return self.outer_size / 2.0

    @property
    def inner_half(self) -> float:
        """Half the width of the opening the panel sits in."""
        return self.half + self.clearance

    @property
    def z_face(self) -> float:
        """The LED face. z = 0 is the back face of the panel's plastic frame."""
        return -self.panel_thickness

    @property
    def z_rim(self) -> float:
        """The front of the frame."""
        return -(self.panel_thickness + self.recess)

    @property
    def well_wall_r(self) -> float:
        """Outer radius of the column round a cover screw well."""
        return self.well_d / 2.0 + self.cover_wall

    @property
    def well_inset(self) -> float:
        """Centre of a cover screw well, in from the cover's outer face."""
        return self.well_d / 2.0 + max(self.cover_wall, self.cover_chamfer + self.min_wall)

    @property
    def lap_half(self) -> float:
        """Thickness of each half of the half-lap join in the frame wall."""
        return (self.frame_wall - self.clearance) / 2.0

    def validate(self) -> None:
        """Raise ValueError naming the first parameter that breaks a rule."""
        if self.down_edge not in DOWN_EDGES:
            raise ValueError(f"down_edge must be one of {DOWN_EDGES}, got {self.down_edge!r}")
        if self.input_header not in INPUT_HEADERS:
            raise ValueError(f"input_header must be one of {INPUT_HEADERS}, got {self.input_header!r}")
        for name in ("frame_wall", "back_plate", "cover_wall", "tray_t", "rib", "foot_flange_t", "well_floor"):
            if getattr(self, name) < self.min_wall:
                raise ValueError(f"{name} is {getattr(self, name)} mm, thinner than min_wall {self.min_wall} mm")
        if self.lap_half < self.min_wall:
            raise ValueError(
                f"frame_wall {self.frame_wall} mm leaves {self.lap_half:.2f} mm per half of the half-lap join, "
                f"thinner than min_wall {self.min_wall} mm"
            )
        for name in ("clearance", "recess", "panel_size", "panel_thickness", "cover_h", "lap_len"):
            if getattr(self, name) <= 0:
                raise ValueError(f"{name} must be positive, got {getattr(self, name)}")
        if self.boss_d - self.pilot_d < 2 * self.min_wall:
            raise ValueError(f"boss_d {self.boss_d} mm leaves a wall thinner than min_wall round pilot_d {self.pilot_d}")
        if self.inside_boss_h > self.cavity_depth - self.component_allowance:
            raise ValueError(
                f"inside_boss_h {self.inside_boss_h} mm does not fit cavity_depth {self.cavity_depth} mm "
                f"less component_allowance {self.component_allowance} mm"
            )
        if self.lap_front_solid + self.rim_chamfer >= self.panel_thickness + self.recess:
            raise ValueError("lap_front_solid leaves no height for the half-lap join")
        if len(self.inserts_photo) != 8:
            raise ValueError(f"inserts_photo must list 8 inserts, got {len(self.inserts_photo)}")
        for L, T in self.inserts_photo:
            if not (0 < L < self.panel_size and 0 < T < self.panel_size):
                raise ValueError(f"inserts_photo entry ({L}, {T}) is outside the panel")
