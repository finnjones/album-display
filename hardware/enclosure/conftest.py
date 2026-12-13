import math

from enclosure import checks


def hole_is_flared_at_bed(obj, x, y, r, z_bed, into, extra=0.2):
    """True when a hole of radius r is wider right at the bed face (z_bed) than 0.6 mm into the part.

    `into` is +1 when the part's material is above z_bed, -1 when below. A squashed first layer
    then cannot close the hole up.
    """
    for k in range(8):
        a = k * math.pi / 4
        px, py = x + (r + extra) * math.cos(a), y + (r + extra) * math.sin(a)
        deep = checks.is_inside(obj, (px, py, z_bed + into * 0.6))
        shallow = checks.is_inside(obj, (px, py, z_bed + into * 0.1))
        if deep and not shallow:
            return True
    return False
