"""Small prints to make before the long ones.

Four corner templates check where the panel's threaded inserts and connectors really are. A
two-piece fit coupon, cut from the real corner pieces at a join, checks how
this printer's joins, screw holes and USB-C opening come out.
"""

from __future__ import annotations

from functools import lru_cache

import cadquery as cq

from . import corner, layout
from .layout import Rect
from .params import Params

TEMPLATES = ("TL", "TR", "BL", "BR")  # one for each corner: the insert pattern is not quite the same on any two
PRINT_ROTATION_TESTPRINT = ((1, 0, 0), 180)  # like the corner pieces: back face down


def _box(r: Rect, z0: float, z1: float) -> cq.Shape:
    return cq.Solid.makeBox(r.w, r.h, z1 - z0, cq.Vector(r.x0, r.y0, z0))


def _wp(shape: cq.Shape) -> cq.Workplane:
    return cq.Workplane("XY").newObject([shape])


# ---- corner templates -------------------------------------------------------------------


def _check(which: str) -> None:
    if which not in TEMPLATES:
        raise ValueError(f"which must be one of {TEMPLATES}, got {which!r}")


def _template_plate(p: Params, which: str) -> Rect:
    """A quadrant of the panel's back, carried a little past the centre lines and over the panel's edges."""
    out = p.inner_half + p.template_lip
    x0, x1 = (-out, p.tab_reach) if which[1] == "L" else (-p.tab_reach, out)
    y0, y1 = (-p.tab_reach, out) if which[0] == "T" else (-out, p.tab_reach)
    return Rect(x0, y0, x1, y1)


def _template_windows(p: Params, which: str) -> list:
    """Cut-outs for every connector the template lies over, so it sits flat and shows where they are."""
    plate = _template_plate(p, which)
    return [w for w in layout.windows(p).values() if w.overlaps(plate)]


def template_marks(p: Params, which: str) -> list:
    """Centres of the square holes that name the template: one for TL, two for TR, three for BL, four for BR."""
    _check(which)
    plate = _template_plate(p, which)
    n = TEMPLATES.index(which) + 1
    pitch = 2.5 * p.template_mark
    busy = _template_windows(p, which) + [Rect.around(x, y, 4.0) for x, y in layout.inserts(p)]
    sx = -1 if which[1] == "L" else 1
    sy = 1 if which[0] == "T" else -1
    half_row = (n - 1) * pitch / 2.0
    best = None
    step = 5.0
    cy = sy * 3 * p.template_mark
    while abs(cy) < p.inner_half - 3 * p.template_mark:
        cx = sx * (half_row + 3 * p.template_mark)
        while abs(cx) + half_row < p.inner_half - 3 * p.template_mark:
            spots = [(cx + (k - (n - 1) / 2.0) * pitch, cy) for k in range(n)]
            free = not any(Rect.around(x, y, p.template_mark).overlaps(q) for x, y in spots for q in busy)
            if free:
                score = (cx - plate.cx) ** 2 + (cy - plate.cy) ** 2
                if best is None or score < best[0]:
                    best = (score, spots)
            cx += sx * step
        cy += sy * step
    if best is None:
        raise ValueError(
            f"no room on corner template {which} for its {n} marks; check template_mark, header_a_photo, "
            f"header_b_photo, power_header_photo, inserts_photo"
        )
    return best[1]


@lru_cache(maxsize=8)
def _template(p: Params, which: str) -> cq.Shape:
    _check(which)
    p.validate()
    plate = _template_plate(p, which)
    t, ih = p.template_t, p.inner_half
    body = cq.Workplane("XY").box(plate.w, plate.h, t, centered=(False, False, False)).faces(">Z").chamfer(p.bed_chamfer)
    body = body.translate((plate.x0, plate.y0, 0.0)).val()
    side = Rect(plate.x0, plate.y0, -ih, plate.y1) if which[1] == "L" else Rect(ih, plate.y0, plate.x1, plate.y1)
    end = Rect(plate.x0, ih, plate.x1, plate.y1) if which[0] == "T" else Rect(plate.x0, plate.y0, plate.x1, -ih)
    body = body.fuse(_box(side, -p.template_lip_h, 0.1), _box(end, -p.template_lip_h, 0.1)).clean()
    cuts = [
        cq.Solid.makeCylinder(p.clear_hole_d / 2.0, t + 2.0, cq.Vector(x, y, -1.0))
        for x, y in layout.inserts_by_corner(p)[which]
    ]
    cuts += [_box(w, -1.0, t + 1.0) for w in _template_windows(p, which)]
    cuts += [_box(Rect.around(x, y, p.template_mark / 2.0), -1.0, t + 1.0) for x, y in template_marks(p, which)]
    return body.cut(*cuts).clean()


def corner_template(p: Params, which: str) -> cq.Workplane:
    """A thin plate that hooks over one corner of the panel, with a hole where each insert should be."""
    return _wp(_template(p, which))


# ---- fit coupon ----------------------------------------------------------------------------


def _coupon_half_len(p: Params) -> float:
    """Length of each half: coupon_len, or more when a wider USB-C opening needs the room."""
    return max(p.coupon_len, p.tab_reach + p.usb_opening[0] + 9.0)


def _coupon_clip(p: Params) -> Rect:
    n = _coupon_half_len(p)
    return Rect(-p.outer_half - 1.0, -n, -p.inner_half + p.coupon_plate, n)


def coupon_boss(p: Params) -> tuple:
    """A screw boss like the cover's, added to the coupon so a screw can be tried in it."""
    return (-p.inner_half + 12.4, p.coupon_len - 10.0)


def coupon_usb_stub(p: Params) -> Rect:
    """Footprint of a short piece of cover wall, standing on the coupon, with the USB-C opening in it."""
    x = -p.inner_half + 12.4
    y1 = -p.tab_reach - 1.5
    return Rect(x - p.cover_wall / 2.0, y1 - p.usb_opening[0] - 7.0, x + p.cover_wall / 2.0, y1)


def _usb_notch_depth(p: Params) -> float:
    return p.tray_t + p.usb_port_z + p.usb_opening[1] / 2.0  # as deep as the real one is above the cover's rim


def coupon_stub_height(p: Params) -> float:
    return _usb_notch_depth(p) + 4.0


@lru_cache(maxsize=4)
def _coupon(p: Params) -> tuple:
    clip = _coupon_clip(p)
    a = corner._corner(p, "TL", clip, (coupon_boss(p),))
    b = corner._corner(p, "BL", clip)
    stub = coupon_usb_stub(p)
    h = coupon_stub_height(p)
    hw = p.usb_opening[0] / 2.0
    wall = _box(stub, -h, 0.1)
    notch = _box(Rect(stub.x0 - 1.0, stub.cy - hw, stub.x1 + 1.0, stub.cy + hw), -h - 1.0, -h + _usb_notch_depth(p))
    return a, b.fuse(wall.cut(notch)).clean()


def fit_coupon(p: Params) -> list:
    """Two pieces that join exactly as two corner pieces do: [the pocket half, the tongue half]."""
    return [_wp(s) for s in _coupon(p)]
