"""The feet: two the same, screwed to the bottom of the back.

Each has a shoe that slips under the frame, a flange up the back, and a fin
reaching rearward. Their undersides share one sloping plane, so the unit leans
back, and that plane is the face they print on.
"""

from __future__ import annotations

import math
from functools import lru_cache

import cadquery as cq

from . import corner, cover, layout, panel
from .params import Params

SIDES = ("L", "R")


def foot_print_rotation(p: Params) -> tuple:
    """Turns the foot so the face that stands on the shelf lies on the bed."""
    return ((1, 0, 0), 90.0 + p.lean_deg)


def _prism(points_yz, x0: float, x1: float) -> cq.Shape:
    wire = cq.Wire.makePolygon([cq.Vector(x0, y, z) for y, z in points_yz], close=True)
    return cq.Solid.extrudeLinear(cq.Face.makeFromWires(wire), cq.Vector(x1 - x0, 0, 0))


@lru_cache(maxsize=16)
def _foot(p: Params, side: str) -> cq.Shape:
    if side not in SIDES:
        raise ValueError(f"side must be L or R, got {side!r}")
    p.validate()
    xc = layout.foot_centres(p)[SIDES.index(side)]
    hw, hf = p.foot_flange_w / 2.0, p.prong_w / 2.0
    bp = p.back_plate
    low = -p.outer_half  # the frame's underside
    top = low + p.foot_flange_h
    z_front = p.z_rim + p.foot_setback
    z_tip = bp + p.foot_depth
    zf = bp + p.foot_flange_t

    def shelf(z):
        return panel.shelf_y(p, z)

    shoe = _prism([(shelf(z_front), z_front), (low, z_front), (low, bp), (shelf(bp), bp)], xc - hw, xc + hw)
    flange = _prism([(shelf(bp), bp), (top, bp), (top, zf), (shelf(zf), zf)], xc - hw, xc + hw)
    fin = _prism(
        [(shelf(bp), bp), (top, bp), (top, zf), (shelf(z_tip) + p.foot_tip_h, z_tip), (shelf(z_tip), z_tip)],
        xc - hf,
        xc + hf,
    )
    body = shoe.fuse(flange, fin).clean()

    # chamfer the outline that touches the bed: easiest done with the foot turned the way it prints
    axis, deg = foot_print_rotation(p)
    o, a = cq.Vector(0, 0, 0), cq.Vector(*axis)
    turned = body.rotate(o, a, deg)
    bed = cq.Workplane("XY").newObject([turned]).faces("<Z").edges().vals()
    body = turned.chamfer(p.bed_chamfer, None, bed).rotate(o, a, -deg)

    holes = [
        cq.Solid.makeCylinder(p.clear_hole_d / 2.0, p.foot_flange_t + 2.0, cq.Vector(x, y, bp - 1.0))
        for x, y in layout.foot_screws(p)
        if abs(x - xc) < hw
    ]
    return body.cut(cq.Compound.makeCompound(holes)).clean()


def foot(p: Params, side: str = "L") -> cq.Workplane:
    """One foot where it sits on the finished unit. Both sides are the same print."""
    return cq.Workplane("XY").newObject([_foot(p, side)])


def _contacts(p: Params) -> tuple:
    """(y, z) of the foot's front and rear contact with the shelf, read off the solid."""
    verts = [(v.Y, v.Z) for v in _foot(p, "L").Vertices()]
    z_min, z_max = min(z for _, z in verts), max(z for _, z in verts)
    front = min((q for q in verts if q[1] < z_min + 0.5), key=lambda q: q[0])
    rear = min((q for q in verts if q[1] > z_max - 0.5), key=lambda q: q[0])
    return front, rear


def lean_angle(p: Params) -> float:
    """Degrees the unit leans back when it stands on its feet."""
    (yf, zf), (yr, zr) = _contacts(p)
    return math.degrees(math.atan2(yr - yf, zr - zf))


def balance(p: Params) -> tuple:
    """How far (mm) the centre of mass sits behind the feet's front edge, and ahead of their rear edge.

    Measured level, with the unit leaning. Counts the panel and every printed part.
    """
    masses = [(p.panel_mass_g, cq.Vector(0, 0, p.z_face / 2.0))]
    solids = [corner.corner_piece(p, w) for w in corner.PIECES]
    solids += [cover.rear_cover(p), cover.tray(p)] + cover.clamp_bars(p) + [foot(p, s) for s in SIDES]
    for s in solids:
        shape = s.val()
        masses.append((shape.Volume() / 1000.0 * p.pla_density, shape.Center()))
    total = sum(m for m, _ in masses)
    y = sum(m * c.y for m, c in masses) / total
    z = sum(m * c.z for m, c in masses) / total
    lean = math.radians(lean_angle(p))

    def level(yy, zz):  # distance rearward, measured along the level shelf
        return zz * math.cos(lean) + yy * math.sin(lean)

    (yf, zf), (yr, zr) = _contacts(p)
    return level(y, z) - level(yf, zf), level(yr, zr) - level(y, z)
