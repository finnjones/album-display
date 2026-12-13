"""Small shapes shared by the part modules."""

from __future__ import annotations

import cadquery as cq


def hole_flare(x: float, y: float, r: float, z_bed: float, into: int, c: float) -> cq.Shape:
    """A cutter that widens a round hole by `c` where it meets the face that prints on the bed.

    The first layer of a print is squashed wider, which closes holes up; this gives it room.
    `into` is +1 when the part's material is above z_bed, -1 when it is below.
    """
    over = 0.2  # carried this far past the face, so the cut is clean
    if into > 0:
        return cq.Solid.makeCone(r + c + over, r, c + over, cq.Vector(x, y, z_bed - over))
    return cq.Solid.makeCone(r, r + c + over, c + over, cq.Vector(x, y, z_bed - c))


def slot_flare(x0: float, x1: float, y0: float, y1: float, z_bed: float, into: int, c: float) -> cq.Shape:
    """The same for a straight slot running along y between x0 and x1: widens its two long sides."""
    over = 0.2
    za, zb = (z_bed - over, z_bed + c) if into > 0 else (z_bed + over, z_bed - c)
    w = c + over
    pts = [(x0 - w, za), (x1 + w, za), (x1, zb), (x0, zb)]
    wire = cq.Wire.makePolygon([cq.Vector(x, y0, z) for x, z in pts], close=True)
    return cq.Solid.extrudeLinear(cq.Face.makeFromWires(wire), cq.Vector(0, y1 - y0, 0))


def rect_flare(cx: float, cy: float, w: float, h: float, z_bed: float, into: int, c: float) -> cq.Shape:
    """The same for a rectangular opening w x h centred on (cx, cy)."""
    over = 0.2
    g = 2 * (c + over)
    wp = cq.Workplane("XY").rect(w, h).workplane(offset=c + over).rect(w + g, h + g).loft(combine=True)
    return _stand(wp.val(), cx, cy, z_bed, into, c, over)


def slot_hole_flare(cx: float, cy: float, length: float, width: float, z_bed: float, into: int, c: float) -> cq.Shape:
    """The same for a round-ended slot standing along y, `length` long over all and `width` wide."""
    over = 0.2
    g = 2 * (c + over)
    wp = (
        cq.Workplane("XY").slot2D(length, width, 90).workplane(offset=c + over).slot2D(length + g, width + g, 90)
        .loft(combine=True)
    )
    return _stand(wp.val(), cx, cy, z_bed, into, c, over)


def _stand(flare: cq.Shape, cx: float, cy: float, z_bed: float, into: int, c: float, over: float) -> cq.Shape:
    """Put a flare modelled narrow-end-down at z = 0 onto a bed face."""
    if into > 0:  # material above the bed face: the wide end goes down
        flare = flare.mirror("XY").translate(cq.Vector(0, 0, c + over))
        return flare.translate(cq.Vector(cx, cy, z_bed - over))
    return flare.translate(cq.Vector(cx, cy, z_bed - c))
