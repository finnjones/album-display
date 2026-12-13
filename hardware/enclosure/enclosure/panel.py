"""Stand-in solids for things the enclosure has to fit round.

Nothing here is printed. These are the panel, its connectors, the plugs, the
circuit boards, the USB-C plug and cable, and the shelf: the checks test the
printed parts against them.
"""

from __future__ import annotations

import math

import cadquery as cq

from . import layout
from .params import Params


def _box(r: layout.Rect, z0: float, z1: float) -> cq.Workplane:
    return cq.Workplane("XY").box(r.w, r.h, z1 - z0, centered=(False, False, False)).translate((r.x0, r.y0, z0))


def panel_body(p: Params) -> cq.Workplane:
    """The panel, hollow at the back where its circuit board shows."""
    h = p.half
    body = _box(layout.Rect(-h, -h, h, h), p.z_face, 0.0)
    free = p.cavity_depth - p.component_allowance  # depth that is certain to be empty
    for area in layout.open_areas(p):
        body = body.cut(_box(area, -free, 1.0))
    return body


def header_keepouts(p: Params) -> list:
    """Each connector's footprint, as far as it may stand above the panel's back."""
    rects = (layout.input_header(p), layout.output_header(p), layout.power_header(p))
    return [_box(r, 0.0, p.back_proud) for r in rects]


def plug_keepouts(p: Params) -> list:
    """The jumper plugs on the input connector, and the power plug."""
    return [
        _box(layout.input_header(p).grown(1.0), 0.0, p.jumper_plug_h),
        _box(layout.power_header(p).grown(1.0), 0.0, p.power_plug_h),
    ]


def esp32_keepout(p: Params) -> cq.Workplane:
    z = p.back_plate + p.tray_t
    return _box(layout.esp32_spot(p).board, z, z + p.esp32_size[2])


def power_board_keepout(p: Params) -> cq.Workplane:
    z = p.back_plate + p.tray_t
    return _box(layout.power_spot(p).board, z, z + p.power_board_size[2])


def panel_screw_keepouts(p: Params) -> list:
    """Head and washer of each screw that holds a corner piece to the panel."""
    return [
        cq.Workplane("XY").circle(p.screw_head_d / 2.0).extrude(p.screw_head_h).translate((x, y, p.back_plate))
        for x, y in layout.inserts(p)
    ]


def shelf_y(p: Params, z: float) -> float:
    """Height of the shelf at depth z, in the unit's own (leaning) coordinates."""
    return -p.outer_half - p.foot_lift + (z - p.back_plate) * math.tan(math.radians(p.lean_deg))


def usb_plug_keepout(p: Params) -> cq.Workplane:
    """The USB-C plug pushed into the cover from below, and its cable bending back along the shelf."""
    x, y, z = layout.usb_port(p)
    w, t = p.usb_opening
    plug = cq.Workplane("XY").box(w, p.usb_plug_len + p.cover_wall, t, centered=(True, False, True))
    plug = plug.translate((x, y - p.usb_plug_len, z))
    r = p.cable_d / 2.0
    lean = math.radians(p.lean_deg)
    elbow_y = shelf_y(p, z) + (r + 0.5) / math.cos(lean)
    elbow_pt = cq.Vector(x, elbow_y, z)
    drop = cq.Solid.makeCylinder(r, (y - p.usb_plug_len) - elbow_y, elbow_pt, cq.Vector(0, 1, 0))
    elbow = cq.Solid.makeSphere(r).translate(elbow_pt)
    run = cq.Solid.makeCylinder(r, 60.0, elbow_pt, cq.Vector(0, math.sin(lean), math.cos(lean)))
    return cq.Workplane("XY").newObject([plug.val().fuse(drop, elbow, run).clean()])


def shelf_plane(p: Params) -> cq.Workplane:
    """The shelf, as a thick slab. The unit leans back, so in its own coordinates the shelf tilts."""
    slab = cq.Workplane("XY").box(600.0, 200.0, 600.0, centered=(True, False, True)).translate((0, -200.0, 0))
    return slab.rotate((0, 0, 0), (1, 0, 0), -p.lean_deg).translate((0, -p.outer_half - p.foot_lift, p.back_plate))
