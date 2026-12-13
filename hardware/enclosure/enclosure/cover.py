"""The rear cover, the electronics tray under it, and the two clamp plates that hold the boards down.

All modelled where they sit on the finished unit. The cover prints with its
flat back on the bed; the tray and clamp plates print as modelled.
"""

from __future__ import annotations

from functools import lru_cache

import cadquery as cq

from . import layout
from .layout import Rect
from .params import Params
from .solids import hole_flare, slot_flare

PRINT_ROTATION_COVER = ((1, 0, 0), 180)  # flat back down
PRINT_ROTATION_TRAY = None
PRINT_ROTATION_CLAMP = None


def _wp(shape: cq.Shape) -> cq.Workplane:
    return cq.Workplane("XY").newObject([shape])


def _box(r: Rect, z0: float, z1: float) -> cq.Shape:
    return cq.Solid.makeBox(r.w, r.h, z1 - z0, cq.Vector(r.x0, r.y0, z0))


def _rounded(r: Rect, z0: float, z1: float, radius: float) -> cq.Shape:
    wp = cq.Workplane("XY").box(r.w, r.h, z1 - z0, centered=(True, True, False))
    if radius > 0:
        wp = wp.edges("|Z").fillet(radius)
    return wp.translate((r.cx, r.cy, z0)).val()


def _cyl(x: float, y: float, r: float, z0: float, z1: float) -> cq.Shape:
    return cq.Solid.makeCylinder(r, z1 - z0, cq.Vector(x, y, z0))


def _loop(points) -> cq.Wire:
    return cq.Wire.makePolygon([cq.Vector(*q) for q in points], close=True)


def _fuse_all(shapes) -> cq.Shape:
    shapes = list(shapes)
    return shapes[0].fuse(*shapes[1:]).clean() if len(shapes) > 1 else shapes[0]


# ---- rear cover ------------------------------------------------------------------------------


def label_rect(p: Params) -> Rect:
    """The engraved outline that marks where a label goes, below the keyholes."""
    cover = layout.cover_rect(p)
    w, h = p.label_size
    top = min(layout.keyhole_patch(p, x, y).y0 for x, y in layout.keyholes(p)) - p.vent_keep
    r = Rect(cover.cx - w / 2, top - h, cover.cx + w / 2, top)
    wells = [Rect.around(x, y, p.well_wall_r + 1.0) for x, y in layout.cover_screws(p).values()]
    if not cover.grown(-p.cover_wall - 2.0).contains(r) or any(r.overlaps(k) for k in wells):
        raise ValueError(f"the label outline (label_size {p.label_size}) does not fit on the rear cover below the keyholes")
    return r


def cover_slits(p: Params) -> list:
    """Vent slits in the cover's top and bottom walls: (x, "top" or "bottom")."""
    cover = layout.cover_rect(p)
    wells = list(layout.cover_screws(p).values())
    usb_x = layout.usb_port(p)[0]
    usb_keep = p.usb_opening[0] / 2.0 + p.usb_chamfer + 3.0 + p.vent_w / 2.0
    well_keep = p.well_wall_r + p.vent_w / 2.0 + 1.5
    reach = cover.w / 2.0 - p.cover_radius - 4.0
    out = []
    for wall, y in (("top", cover.y1), ("bottom", cover.y0)):
        near = [wx for wx, wy in wells if abs(wy - y) < p.well_inset + p.well_wall_r]
        k = 0
        while p.vent_pitch / 2.0 + k * p.vent_pitch <= reach:
            off = p.vent_pitch / 2.0 + k * p.vent_pitch
            k += 1
            pair = [cover.cx - off, cover.cx + off]
            if any(abs(x - wx) < well_keep for x in pair for wx in near):
                continue
            if wall == "bottom" and any(abs(x - usb_x) < usb_keep for x in pair):
                continue
            out += [(x, wall) for x in pair]
    return sorted(out)


def _well_cut(p: Params, x: float, y: float) -> list:
    """Screw well: wide bore from the back, a 45 degree seat (prints without support), then the screw hole."""
    z0, z1 = p.back_plate, p.back_plate + p.cover_h
    cone_h = (p.well_d - p.clear_hole_d) / 2.0
    seat = z0 + p.well_floor - cone_h
    return [
        _cyl(x, y, p.clear_hole_d / 2.0, z0 - 1.0, seat + 0.01),
        cq.Solid.makeCone(p.clear_hole_d / 2.0, p.well_d / 2.0, cone_h, cq.Vector(x, y, seat)),
        _cyl(x, y, p.well_d / 2.0, z0 + p.well_floor - 0.01, z1 + 1.0),
        hole_flare(x, y, p.well_d / 2.0, z1, -1, p.bed_chamfer),
    ]


def _keyhole_cut(p: Params, x: float, y: float) -> list:
    z0, z1 = p.back_plate + p.cover_h - p.keyhole_wall - 1.0, p.back_plate + p.cover_h + 1.0
    hw = p.keyhole_slot_w / 2.0
    bed = p.back_plate + p.cover_h
    return [
        _cyl(x, y - p.keyhole_slot_len, p.keyhole_head_d / 2.0, z0, z1),
        _box(Rect(x - hw, y - p.keyhole_slot_len, x + hw, y), z0, z1),
        _cyl(x, y, hw, z0, z1),
        # room for the squashed first layer, all round the keyhole
        hole_flare(x, y - p.keyhole_slot_len, p.keyhole_head_d / 2.0, bed, -1, p.bed_chamfer),
        hole_flare(x, y, hw, bed, -1, p.bed_chamfer),
        slot_flare(x - hw, x + hw, y - p.keyhole_slot_len, y, bed, -1, p.bed_chamfer),
    ]


def _usb_cut(p: Params) -> list:
    """A notch up from the cover's rim (so nothing has to bridge it), flared on the outside."""
    cover = layout.cover_rect(p)
    x, y, z = layout.usb_port(p)
    hw, top = p.usb_opening[0] / 2.0, z + p.usb_opening[1] / 2.0
    low = p.back_plate - 1.0
    notch = _box(Rect(x - hw, y - 1.0, x + hw, y + p.cover_wall + 0.5), low, top)
    c = p.usb_chamfer
    e = 0.5  # the flare starts a little outside the wall so the cut is clean
    outer = _loop([(x - hw - c - e, y - e, low), (x + hw + c + e, y - e, low), (x + hw + c + e, y - e, top + c + e), (x - hw - c - e, y - e, top + c + e)])
    inner = _loop([(x - hw, y + c, low), (x + hw, y + c, low), (x + hw, y + c, top), (x - hw, y + c, top)])
    return [notch, cq.Solid.makeLoft([outer, inner])]


def _slit_cuts(p: Params) -> list:
    cover = layout.cover_rect(p)
    z0 = p.back_plate + p.slit_rim
    hw = p.vent_w / 2.0
    out = []
    for x, wall in cover_slits(p):
        y = cover.y1 - p.cover_wall if wall == "top" else cover.y0
        out.append(_box(Rect(x - hw, y - 1.0, x + hw, y + p.cover_wall + 1.0), z0, z0 + p.vent_len))
    return out


def _label_cut(p: Params) -> cq.Shape:
    r, g = label_rect(p), p.label_groove_w / 2.0
    z1 = p.back_plate + p.cover_h
    return _rounded(r.grown(g), z1 - p.label_groove_d, z1 + 1.0, 2.0 + g).cut(
        _rounded(r.grown(-g), z1 - p.label_groove_d - 1.0, z1 + 2.0, 2.0 - g)
    )


@lru_cache(maxsize=8)
def _cover(p: Params) -> cq.Shape:
    p.validate()
    c, w = layout.cover_rect(p), p.cover_wall
    z0, z1 = p.back_plate, p.back_plate + p.cover_h
    outer = (
        cq.Workplane("XY")
        .box(c.w, c.h, p.cover_h, centered=(True, True, False))
        .edges("|Z")
        .fillet(p.cover_radius)
        .faces(">Z")
        .chamfer(p.cover_chamfer)
        .translate((c.cx, c.cy, z0))
        .val()
    )
    body = outer.cut(_rounded(c.grown(-w), z0 - 1.0, z1 - w, max(p.cover_radius - w, 0.5)))
    adds = [_cyl(x, y, p.well_wall_r, z0, z1 - w + 0.1) for x, y in layout.cover_screws(p).values()]
    adds += [_box(layout.keyhole_patch(p, x, y), z1 - p.keyhole_wall, z1 - w + 0.1) for x, y in layout.keyholes(p)]
    body = body.fuse(*adds).clean()
    cuts = []
    for x, y in layout.cover_screws(p).values():
        cuts += _well_cut(p, x, y)
    for x, y in layout.keyholes(p):
        cuts += _keyhole_cut(p, x, y)
    cuts += _usb_cut(p) + _slit_cuts(p) + [_label_cut(p)]
    # the cutters overlap one another, so they go in as separate tools, not as one compound
    return body.cut(*cuts).clean()


def rear_cover(p: Params) -> cq.Workplane:
    return _wp(_cover(p))


# ---- tray and clamp plates ----------------------------------------------------------------------


def _boards(p: Params) -> tuple:
    return ((layout.esp32_spot(p), p.esp32_clamp_h), (layout.power_spot(p), p.power_clamp_h))


@lru_cache(maxsize=8)
def _tray(p: Params) -> cq.Shape:
    p.validate()
    z0 = p.back_plate
    zt = z0 + p.tray_t
    plate = _fuse_all(_box(r, z0, zt) for r in layout.tray_rects(p) + layout.tray_lugs(p))
    plate = plate.chamfer(p.bed_chamfer, None, _wp(plate).faces("<Z").edges().vals())
    adds, cuts = [], []
    for spot, h in _boards(p):
        adds.append(_box(spot.toe, zt - 0.1, zt + h))  # the block the clamp plate screws to
        adds += [_box(r, zt - 0.1, zt + max(p.rib_h, h)) for r in layout.rib_rects(p, spot)]
        cuts += [_cyl(x, y, p.pilot_d / 2.0, z0 - 1.0, zt + h + 1.0) for x, y in layout.clamp_points(p, spot)]
    cuts += [_cyl(x, y, p.clear_hole_d / 2.0, z0 - 1.0, zt + 1.0) for x, y in layout.tray_screws(p)]
    flares = [hole_flare(x, y, p.clear_hole_d / 2.0, z0, +1, p.bed_chamfer) for x, y in layout.tray_screws(p)]
    body = plate.fuse(*adds).clean().cut(cq.Compound.makeCompound(cuts))
    return body.cut(cq.Compound.makeCompound(flares)).clean()


def tray(p: Params) -> cq.Workplane:
    return _wp(_tray(p))


@lru_cache(maxsize=8)
def _clamps(p: Params) -> tuple:
    out = []
    zt = p.back_plate + p.tray_t
    for n, (spot, h) in enumerate(_boards(p)):
        r = layout.clamp_rect(p, spot)
        bar = _box(r, zt + h, zt + h + p.clamp_t)
        if n == 1:  # power board: a gap in the middle, so the plate misses the wires soldered to that end
            k = spot.pocket
            f = p.clamp_finger
            gap = Rect(k.x0 + f, k.y1 - p.clamp_overlap - 1.0, k.x1 - f, k.y1) if spot.axis == "y" else Rect(
                k.x1 - p.clamp_overlap - 1.0, k.y0 + f, k.x1, k.y1 - f
            )
            if gap.w > 0 and gap.h > 0:
                bar = bar.cut(_box(gap, zt + h - 1.0, zt + h + p.clamp_t + 1.0)).clean()
        # chamfered after the gap is cut, so the gap's edges on the bed are chamfered too
        bar = bar.chamfer(p.bed_chamfer, None, _wp(bar).faces("<Z").edges().vals())
        cuts = [_cyl(x, y, p.clear_hole_d / 2.0, zt + h - 1.0, zt + h + p.clamp_t + 1.0) for x, y in layout.clamp_points(p, spot)]
        flares = [
            hole_flare(x, y, p.clear_hole_d / 2.0, zt + h, +1, p.bed_chamfer) for x, y in layout.clamp_points(p, spot)
        ]
        out.append(bar.cut(cq.Compound.makeCompound(cuts)).cut(cq.Compound.makeCompound(flares)).clean())
    return tuple(out)


def clamp_bars(p: Params) -> list:
    """Two plates: [the ESP32's, the power board's]."""
    return [_wp(s) for s in _clamps(p)]
