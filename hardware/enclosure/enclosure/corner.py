"""The four corner pieces: the frame round the panel and the plate across its back.

Each piece is modelled where it sits on the finished unit and printed with the
back plate's outer face on the bed.
"""

from __future__ import annotations

import math
from functools import lru_cache

import cadquery as cq

from . import layout
from .solids import hole_flare, rect_flare, slot_hole_flare
from .params import Params

PIECES = ("TL", "TR", "BL", "BR")
PRINT_ROTATION_CORNER = ((1, 0, 0), 180)  # back face down

# Joins in the frame wall. Each is the "left" join (wall at x = -outer, tongue pointing +y) moved
# round: turned half a turn, or mirrored in the line y = x. Tongue pieces: BL and TR; the other two
# have a pocket at both ends, so they go on the panel first and the tongue pieces drop in from behind.
JOINS = {
    "left": ("BL", "TL", False, 0),
    "bottom": ("BL", "BR", True, 0),
    "right": ("TR", "BR", False, 180),
    "top": ("TR", "TL", True, 180),
}

_BIG = 400.0


def _box(x0, y0, x1, y1, z0, z1) -> cq.Shape:
    return cq.Solid.makeBox(x1 - x0, y1 - y0, z1 - z0, cq.Vector(x0, y0, z0))


def _rect_box(r: layout.Rect, z0: float, z1: float) -> cq.Shape:
    return _box(r.x0, r.y0, r.x1, r.y1, z0, z1)


def _prism_xz(points, y0: float, y1: float) -> cq.Shape:
    """A polygon drawn in (x, z), pushed from y0 to y1."""
    wire = cq.Wire.makePolygon([cq.Vector(x, y0, z) for x, z in points], close=True)
    return cq.Solid.extrudeLinear(cq.Face.makeFromWires(wire), cq.Vector(0, y1 - y0, 0))


def _place(shape: cq.Shape, mirrored: bool, turn: float) -> cq.Shape:
    if mirrored:
        shape = shape.mirror(cq.Vector(1, -1, 0).normalized(), cq.Vector(0, 0, 0))
    if turn:
        shape = shape.rotate(cq.Vector(0, 0, 0), cq.Vector(0, 0, 1), turn)
    return shape


def _shell(p: Params) -> cq.Shape:
    """Frame wall and back plate in one, before it is split into four."""
    oh, ih = p.outer_half, p.inner_half
    body = (
        cq.Workplane("XY")
        .box(2 * oh, 2 * oh, p.back_plate - p.z_rim, centered=(True, True, False))
        .edges("|Z")
        .fillet(p.corner_radius)
        .faces("<Z")
        .chamfer(p.rim_chamfer)
        .translate((0, 0, p.z_rim))
    )
    return body.val().cut(_box(-ih, -ih, ih, ih, p.z_rim - 1.0, 0.0))


def _tongue(p: Params) -> cq.Shape:
    """The "left" join's tongue: the inner half of the wall carried on past the join."""
    x_in = -p.inner_half
    x_t = x_in - p.lap_half
    roof = p.z_rim + p.lap_front_solid  # the pocket's roof where it meets the wall's inner face
    drop = p.clearance * math.sqrt(2.0)  # clearance measured square to the 45 degree faces
    pts = [(x_t, p.back_plate), (x_in, p.back_plate), (x_in, roof + drop), (x_t, roof + p.lap_half + drop)]
    return _prism_xz(pts, -0.5, p.lap_len)


def _pocket(p: Params) -> cq.Shape:
    """What the "left" join's pocket piece gives up. Its roof slopes at 45 degrees so it prints."""
    x_in = -p.inner_half
    x_po = x_in - p.lap_half - p.clearance
    roof = p.z_rim + p.lap_front_solid
    pts = [
        (x_po, p.back_plate + 1.0),
        (x_in + p.clearance, p.back_plate + 1.0),
        (x_in + p.clearance, roof),
        (x_in, roof),
        (x_po, roof + p.lap_half + p.clearance),
    ]
    return _prism_xz(pts, -0.5, p.lap_len + p.clearance)


def _grooves(p: Params) -> cq.Shape:
    """Small V cuts down the outside of each join and across the rim, so the joins look meant."""
    s, oh = p.seam_chamfer, p.outer_half
    side = cq.Wire.makePolygon(
        [cq.Vector(-oh - 1.0, -s - 1.0, p.z_rim - 1.0), cq.Vector(-oh - 1.0, s + 1.0, p.z_rim - 1.0),
         cq.Vector(-oh + s, 0, p.z_rim - 1.0)],
        close=True,
    )
    down = cq.Solid.extrudeLinear(cq.Face.makeFromWires(side), cq.Vector(0, 0, p.back_plate - p.z_rim + 2.0))
    rim = cq.Wire.makePolygon(
        [cq.Vector(-oh - 1.0, -s - 1.0, p.z_rim - 1.0), cq.Vector(-oh - 1.0, s + 1.0, p.z_rim - 1.0),
         cq.Vector(-oh - 1.0, 0, p.z_rim + s)],
        close=True,
    )
    across = cq.Solid.extrudeLinear(cq.Face.makeFromWires(rim), cq.Vector(p.frame_wall + 2.0, 0, 0))
    one = down.fuse(across)
    return cq.Compound.makeCompound([_place(one, m, t) for _, _, m, t in JOINS.values()])


def _plate_cuts(p: Params) -> cq.Shape:
    """Everything that goes through the back plate: panel screw holes, connector openings, vents."""
    z0, h = -1.0, p.back_plate + 2.0
    holes = cq.Workplane("XY").pushPoints(layout.inserts(p)).circle(p.panel_hole_d / 2.0).extrude(h)
    solids = [s.translate(cq.Vector(0, 0, z0)) for s in holes.vals()]
    solids += [_rect_box(w, z0, z0 + h) for w in layout.windows(p).values()]
    slots = layout.vents(p)
    if slots:
        cut = (
            cq.Workplane("XY")
            .pushPoints([(s.cx, s.cy) for s in slots])
            .slot2D(p.vent_len, p.vent_w, 90)
            .extrude(h)
        )
        solids += [s.translate(cq.Vector(0, 0, z0)) for s in cut.vals()]
    out = []
    for s in solids:
        out += s.Solids()
    return cq.Compound.makeCompound(out)


def _quadrant(p: Params, which: str) -> cq.Shape:
    x0, x1 = (-_BIG, 0.0) if which[1] == "L" else (0.0, _BIG)
    y0, y1 = (0.0, _BIG) if which[0] == "T" else (-_BIG, 0.0)
    return _box(x0, y0, x1, y1, -_BIG, _BIG)


@lru_cache(maxsize=16)
def _parts(p: Params) -> tuple:
    return _shell(p), _plate_cuts(p), _grooves(p)


@lru_cache(maxsize=64)
def _corner(p: Params, which: str, clip: layout.Rect = None, extra_bosses: tuple = ()) -> cq.Shape:
    """One corner piece. With `clip`, only the part of it inside that rectangle (for the fit coupon)."""
    if which not in PIECES:
        raise ValueError(f"which must be one of {PIECES}, got {which!r}")
    p.validate()
    shell, cuts, grooves = _parts(p)
    body = shell.intersect(_quadrant(p, which))
    keep = _rect_box(clip, -_BIG, _BIG) if clip is not None else None
    if keep is not None:
        body = body.intersect(keep)

    # back plate: a tab where a panel screw sits beside a join, a notch for the neighbour's tab
    for tab in layout.tabs(p):
        if tab.owner == which:
            add = _rect_box(tab.rect, 0.0, p.back_plate)
            body = body.fuse(add if keep is None else add.intersect(keep))
        elif tab.neighbour == which:
            body = body.cut(_rect_box(tab.notch, -1.0, p.back_plate + 1.0))

    # frame wall: half-lap joins
    for tongue_piece, pocket_piece, mirrored, turn in JOINS.values():
        if tongue_piece == which:
            add = _place(_tongue(p), mirrored, turn)
            body = body.fuse(add if keep is None else add.intersect(keep))
        elif pocket_piece == which:
            body = body.cut(_place(_pocket(p), mirrored, turn))
    body = body.clean()

    # chamfer the whole outline that touches the bed, before any holes are cut in it
    bed = cq.Workplane("XY").newObject([body]).faces(">Z").edges().vals()
    body = body.chamfer(p.bed_chamfer, None, bed)

    body = body.cut(cuts)
    # holes that open on the bed face get a little room for the squashed first layer
    bp, c = p.back_plate, p.bed_chamfer
    flares = [hole_flare(x, y, p.panel_hole_d / 2.0, bp, -1, c) for x, y in layout.inserts(p)]
    flares += [rect_flare(w.cx, w.cy, w.w, w.h, bp, -1, c) for w in layout.windows(p).values()]
    slots = layout.vents(p)
    if slots:
        one = slot_hole_flare(0.0, 0.0, p.vent_len, p.vent_w, bp, -1, c)
        flares += [one.translate(cq.Vector(s.cx, s.cy, 0)) for s in slots]
    body = body.cut(cq.Compound.makeCompound(flares))

    # screw bosses hang from the inside of the plate into the panel's hollow back
    r = p.boss_d / 2.0
    for x, y in list(layout.boss_points(p)) + list(extra_bosses):
        if layout.quadrant_of(x, y) != which:
            continue
        if clip is not None and not clip.grown(-r).contains_point(x, y):
            continue
        boss = cq.Solid.makeCylinder(r, p.inside_boss_h + 0.2, cq.Vector(x, y, -p.inside_boss_h))
        pilot = cq.Solid.makeCylinder(p.pilot_d / 2.0, p.inside_boss_h + p.back_plate + 2.0,
                                      cq.Vector(x, y, -p.inside_boss_h - 1.0))
        body = body.fuse(boss).cut(pilot).cut(hole_flare(x, y, p.pilot_d / 2.0, p.back_plate, -1, p.bed_chamfer))

    return body.cut(grooves).clean()


def corner_piece(p: Params, which: str) -> cq.Workplane:
    """One corner piece, where it sits on the finished unit. `which` is TL, TR, BL or BR, seen from the back."""
    return cq.Workplane("XY").newObject([_corner(p, which)])
