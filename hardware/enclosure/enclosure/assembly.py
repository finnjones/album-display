"""The whole unit: which parts there are, how each prints, the screws, and the checks.

`check_all` is the gate: it returns a list of problems in plain words, empty
when every part prints on the owner's printer and the assembly fits together.
"""

from __future__ import annotations

from dataclasses import dataclass

import cadquery as cq

from . import checks, corner, cover, foot, layout, panel, testprints
from .params import Params


@dataclass(frozen=True)
class Part:
    name: str
    solid: cq.Shape  # where it sits on the finished unit
    rotation: tuple  # how to turn it for printing (None: as modelled)
    step: int  # assembly step at which it goes on; 0 for test prints
    copies: int = 1
    export: bool = True  # False for a second copy that exists only so the checks see it in place
    min_wall: float = None  # thinnest wall this part may have; None for the printer's usual limit


@dataclass(frozen=True)
class Screw:
    use: str  # panel, tray, clamp, cover or foot
    x: float
    y: float
    z: float  # where the head seats; the screwdriver comes from +z
    length: float
    head: str  # pan or countersunk
    step: int
    washer: bool = False


def parts(p: Params) -> list:
    """Printed parts in assembly order: corner pieces, tray, clamp plates, rear cover, feet."""
    out = [Part(f"corner_{w.lower()}", corner._corner(p, w), corner.PRINT_ROTATION_CORNER, 1) for w in corner.PIECES]
    out.append(Part("tray", cover._tray(p), cover.PRINT_ROTATION_TRAY, 2))
    esp32, power = cover._clamps(p)
    out.append(Part("clamp_bar_esp32", esp32, cover.PRINT_ROTATION_CLAMP, 3))
    out.append(Part("clamp_bar_power", power, cover.PRINT_ROTATION_CLAMP, 3))
    out.append(Part("rear_cover", cover._cover(p), cover.PRINT_ROTATION_COVER, 4))
    out.append(Part("foot", foot._foot(p, "L"), foot.foot_print_rotation(p), 5, copies=2))
    out.append(Part("foot_right", foot._foot(p, "R"), foot.foot_print_rotation(p), 5, export=False))
    return out


def test_parts(p: Params) -> list:
    """Small prints to make first."""
    rot = testprints.PRINT_ROTATION_TESTPRINT
    out = [
        Part(f"template_{w.lower()}", testprints._template(p, w), rot, 0, min_wall=p.template_t)  # thin on purpose
        for w in testprints.TEMPLATES
    ]
    a, b = testprints._coupon(p)
    return out + [Part("coupon_a", a, rot, 0), Part("coupon_b", b, rot, 0)]


test_parts.__test__ = False  # not a pytest test, despite the name


def screws(p: Params) -> list:
    out = []
    bp = p.back_plate
    zt = bp + p.tray_t
    out += [Screw("panel", x, y, bp, 6.0, "pan", 1, washer=True) for x, y in layout.inserts(p)]
    out += [Screw("tray", x, y, zt, 8.0, "pan", 2) for x, y in layout.tray_screws(p)]
    for spot, h in cover._boards(p):
        length = 8.0 if h + p.tray_t + p.clamp_t >= 9.0 else 6.0
        out += [Screw("clamp", x, y, zt + h + p.clamp_t, length, "pan", 3) for x, y in layout.clamp_points(p, spot)]
    out += [Screw("cover", x, y, bp + p.well_floor, 8.0, "countersunk", 4) for x, y in layout.cover_screws(p).values()]
    out += [Screw("foot", x, y, bp + p.foot_flange_t, 8.0, "pan", 5) for x, y in layout.foot_screws(p)]
    return out


def stand_ins(p: Params) -> list:
    """(name, solid, parts allowed to touch it) for everything the printed parts must clear."""
    out = [("panel", panel.panel_body(p), ())]
    out += [(f"connector {n}", s, ()) for n, s in zip(("in", "out", "power"), panel.header_keepouts(p))]
    out += [(f"{n} plugs", s, ()) for n, s in zip(("jumper", "power"), panel.plug_keepouts(p))]
    out.append(("ESP32 board", panel.esp32_keepout(p), ("clamp_bar_esp32",)))
    out.append(("power board", panel.power_board_keepout(p), ("clamp_bar_power",)))
    out.append(("USB-C plug and cable", panel.usb_plug_keepout(p), ()))
    out += [(f"panel screw {n + 1}", s, ()) for n, s in enumerate(panel.panel_screw_keepouts(p))]
    out.append(("shelf", panel.shelf_plane(p), ()))
    return [(n, checks.shape_of(s), allowed) for n, s, allowed in out]


def print_problems(p: Params, items: list) -> list:
    out = []
    for part in items:
        if not part.export:
            continue
        pose = checks.print_pose(part.solid, part.rotation)
        d = checks.min_circle_diameter(pose)
        if d > p.bed_circle_d:
            out.append(f"{part.name}: needs a {d:.1f} mm circle on the bed, over the {p.bed_circle_d} mm limit")
        out += [f"{part.name}: {f}" for f in checks.mesh_faults(part.solid)]
        out += [f"{part.name}: {f}" for f in checks.thin_walls(part.solid, part.min_wall or p.min_wall)]
        out += [f"{part.name}: {f}" for f in checks.overhang_faults(pose, p.max_overhang_deg, p.max_bridge)]
        for x, y, length in checks.bed_chamfer_gaps(pose):
            out.append(f"{part.name}: {length:.0f} mm of the outline on the bed is not chamfered, near ({x:.1f}, {y:.1f}) on the bed")
    return out


def fit_problems(p: Params, items: list) -> list:
    out = []
    for i, a in enumerate(items):
        for b in items[i + 1:]:
            v = checks.interference(a.solid, b.solid)
            if v >= 0.01:
                out.append(f"{a.name} and {b.name} overlap by {v:.1f} mm^3")
    for name, solid, allowed in stand_ins(p):
        for a in items:
            if a.name in allowed:
                continue
            v = checks.interference(a.solid, solid)
            if v >= 0.01:
                out.append(f"{a.name} overlaps the {name} by {v:.1f} mm^3")
    return out


def screw_problems(p: Params, items: list) -> list:
    """Each screw must be reachable with a screwdriver past everything already fitted when it goes in."""
    out = []
    for s in screws(p):
        driver = cq.Solid.makeCylinder(3.0, 30.0, cq.Vector(s.x, s.y, s.z + 0.05))
        for part in items:
            if part.step <= s.step and checks.interference(driver, part.solid) >= 0.01:
                out.append(f"{s.use} screw at ({s.x:.1f}, {s.y:.1f}) cannot be reached: {part.name} is in the way")
    return out


def depth(p: Params) -> float:
    """Front of the frame to the back of the cover: the unit's depth on a wall."""
    zs = []
    for part in parts(p):
        if part.name.startswith("foot"):
            continue
        verts, _ = checks._mesh(part.solid)
        zs += [verts[:, 2].min(), verts[:, 2].max()]
    return float(max(zs) - min(zs))


def check_all(p: Params, prints: bool = True, fits: bool = True) -> list:
    """Every problem found, in plain words. Empty means the design is good to print."""
    p.validate()
    items = parts(p)
    out = []
    if prints:
        out += print_problems(p, items + test_parts(p))
    if fits:
        out += fit_problems(p, items)
        out += screw_problems(p, items)
    return out
