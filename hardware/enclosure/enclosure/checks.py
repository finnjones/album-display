"""Print and fit checks on CadQuery solids.

Each check takes a solid in the pose it will be printed in (resting on its
lowest face) unless it says otherwise.
"""

from __future__ import annotations

import math

import cadquery as cq
import numpy as np
import trimesh

TESS_TOL = 0.05
TESS_ANG = 0.2
BED_CHAMFER_MAX = 0.8  # a face that starts on the bed and ends below this is a bed chamfer
FACET_TOL_DEG = 2.0  # flat facets on a curved face wobble about its true slope


def shape_of(obj) -> cq.Shape:
    """Accept a Workplane or a Shape and return the Shape."""
    if isinstance(obj, cq.Workplane):
        vals = [v for v in obj.vals() if isinstance(v, cq.Shape)]
        if len(vals) == 1:
            return vals[0]
        return cq.Compound.makeCompound(vals)
    return obj


def _mesh(obj):
    verts, tris = shape_of(obj).tessellate(TESS_TOL, TESS_ANG)
    v = np.array([(p.x, p.y, p.z) for p in verts], dtype=float)
    t = np.array(tris, dtype=int)
    return v, t


def is_inside(obj, point, tol: float = 1e-6) -> bool:
    """True when the point lies inside any solid of the shape."""
    vec = cq.Vector(*point)
    return any(s.isInside(vec, tol) for s in shape_of(obj).Solids())


# ---- bed fit -----------------------------------------------------------------


def _hull(points: np.ndarray) -> np.ndarray:
    pts = np.unique(np.round(points, 4), axis=0)
    pts = pts[np.lexsort((pts[:, 1], pts[:, 0]))]
    if len(pts) <= 2:
        return pts

    def cross(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])

    lower: list = []
    for p in pts:
        while len(lower) >= 2 and cross(lower[-2], lower[-1], p) <= 0:
            lower.pop()
        lower.append(p)
    upper: list = []
    for p in pts[::-1]:
        while len(upper) >= 2 and cross(upper[-2], upper[-1], p) <= 0:
            upper.pop()
        upper.append(p)
    return np.array(lower[:-1] + upper[:-1])


def _circle_from(points):
    if len(points) == 0:
        return (0.0, 0.0, 0.0)
    if len(points) == 1:
        return (points[0][0], points[0][1], 0.0)
    if len(points) == 2:
        (ax, ay), (bx, by) = points
        return ((ax + bx) / 2, (ay + by) / 2, math.hypot(ax - bx, ay - by) / 2)
    (ax, ay), (bx, by), (cx, cy) = points
    d = 2 * (ax * (by - cy) + bx * (cy - ay) + cx * (ay - by))
    if abs(d) < 1e-12:
        pairs = [(points[0], points[1]), (points[0], points[2]), (points[1], points[2])]
        return max((_circle_from(list(pr)) for pr in pairs), key=lambda c: c[2])
    ux = ((ax**2 + ay**2) * (by - cy) + (bx**2 + by**2) * (cy - ay) + (cx**2 + cy**2) * (ay - by)) / d
    uy = ((ax**2 + ay**2) * (cx - bx) + (bx**2 + by**2) * (ax - cx) + (cx**2 + cy**2) * (bx - ax)) / d
    return (ux, uy, math.hypot(ax - ux, ay - uy))


def _in_circle(c, p, eps=1e-7):
    return math.hypot(p[0] - c[0], p[1] - c[1]) <= c[2] + eps


def _min_circle(points: np.ndarray):
    """Smallest enclosing circle (incremental algorithm; points are a small hull)."""
    pts = [tuple(p) for p in points]
    rng = np.random.default_rng(0)
    rng.shuffle(pts)
    c = (0.0, 0.0, 0.0)
    for i, p in enumerate(pts):
        if i == 0 or not _in_circle(c, p):
            c = (p[0], p[1], 0.0)
            for j, q in enumerate(pts[:i]):
                if not _in_circle(c, q):
                    c = _circle_from([p, q])
                    for r in pts[:j]:
                        if not _in_circle(c, r):
                            c = _circle_from([p, q, r])
    return c


def min_circle(obj) -> tuple:
    """(centre x, centre y, diameter) of the smallest circle round the part's footprint on the bed."""
    v, _ = _mesh(obj)
    cx, cy, r = _min_circle(_hull(v[:, :2]))
    return cx, cy, 2.0 * r


def min_circle_diameter(obj) -> float:
    return min_circle(obj)[2]


def z_range(obj) -> tuple:
    """Exact (lowest, highest) z of a solid.

    The kernel's ordinary bounding box goes loose by hundredths of a millimetre once a
    curved part has been meshed; this one is measured from the surfaces themselves.
    """
    from OCP.Bnd import Bnd_Box
    from OCP.BRepBndLib import BRepBndLib

    box = Bnd_Box()
    BRepBndLib.AddOptimal_s(shape_of(obj).wrapped, box, False, False)
    _, _, z0, _, _, z1 = box.Get()
    return z0, z1


# ---- interference --------------------------------------------------------------


def interference(a, b) -> float:
    """Volume (mm^3) the two solids share. Zero when they only touch."""
    sa, sb = shape_of(a), shape_of(b)
    ba, bb = sa.BoundingBox(), sb.BoundingBox()
    if (
        ba.xmax < bb.xmin or bb.xmax < ba.xmin
        or ba.ymax < bb.ymin or bb.ymax < ba.ymin
        or ba.zmax < bb.zmin or bb.zmax < ba.zmin
    ):
        return 0.0
    common = sa.intersect(sb)
    return float(sum(s.Volume() for s in common.Solids()))


# ---- overhangs and bridges -------------------------------------------------------


def _groups(tri_idx: np.ndarray, verts: np.ndarray) -> list:
    """Group triangles that share a vertex position."""
    keys = {}
    parent = {}

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a

    def union(a, b):
        ra, rb = find(a), find(b)
        if ra != rb:
            parent[ra] = rb

    tri_keys = []
    for tri in tri_idx:
        ks = []
        for vi in tri:
            k = tuple(np.round(verts[vi], 3))
            if k not in keys:
                keys[k] = len(keys)
                parent[keys[k]] = keys[k]
            ks.append(keys[k])
        union(ks[0], ks[1])
        union(ks[0], ks[2])
        tri_keys.append(ks[0])
    out: dict = {}
    for n, k in enumerate(tri_keys):
        out.setdefault(find(k), []).append(n)
    return list(out.values())


def _min_rect(points: np.ndarray):
    """Minimum-area rectangle round 2D points: (centre, unit axis u, unit axis v, extent u, extent v)."""
    hull = _hull(points)
    if len(hull) < 3:
        u = np.array([1.0, 0.0])
        if len(hull) == 2:
            d = hull[1] - hull[0]
            n = np.linalg.norm(d)
            u = d / n if n > 1e-9 else u
        v = np.array([-u[1], u[0]])
        pu, pv = points @ u, points @ v
        c = u * (pu.max() + pu.min()) / 2 + v * (pv.max() + pv.min()) / 2
        return c, u, v, pu.max() - pu.min(), pv.max() - pv.min()
    best = None
    for i in range(len(hull)):
        d = hull[(i + 1) % len(hull)] - hull[i]
        n = np.linalg.norm(d)
        if n < 1e-9:
            continue
        u = d / n
        v = np.array([-u[1], u[0]])
        pu, pv = hull @ u, hull @ v
        eu, ev = pu.max() - pu.min(), pv.max() - pv.min()
        if best is None or eu * ev < best[0]:
            c = u * (pu.max() + pu.min()) / 2 + v * (pv.max() + pv.min()) / 2
            best = (eu * ev, c, u, v, eu, ev)
    return best[1:]


def _supported(obj, centre, axis, other, extent, other_extent, z) -> bool:
    """True when both ends of a span along `axis` rest on solid just below height z.

    Each end is probed a little way beyond the span, at two distances: where the span is the
    roof of a round hole, the nearer probe can land on the curve itself.
    """
    samples = 7
    for sign in (-1.0, 1.0):
        best = 0
        for beyond in (0.3, 0.8):
            hits = 0
            for k in range(samples):
                frac = -0.4 + 0.8 * k / (samples - 1)
                p = centre + axis * sign * (extent / 2 + beyond) + other * frac * other_extent
                if is_inside(obj, (p[0], p[1], z - 0.15)):
                    hits += 1
            best = max(best, hits)
        if best < math.ceil(0.7 * samples):
            return False
    return True


def _narrow_strip(obj, verts, tris, area: float, z: float, max_bridge: float) -> bool:
    """True for a ceiling that is a narrow strip (a groove's roof, say) held up along both sides.

    Its width is taken as 2 x area / outline length, which is exact for a long strip. Each
    triangle must then have solid on both sides of it, in some direction, within that width.
    """
    edges: dict = {}
    for tri in tris:
        keys = [tuple(np.round(verts[i], 3)) for i in tri]
        for a, b in ((0, 1), (1, 2), (2, 0)):
            k = tuple(sorted((keys[a], keys[b])))
            edges[k] = edges.get(k, 0) + 1
    outline = sum(math.dist(a, b) for (a, b), n in edges.items() if n == 1)
    if outline <= 0:
        return False
    width = 2.0 * area / outline
    if width > max_bridge:
        return False
    reach = width * 2.0 / 3.0 + 0.3
    dirs = [(math.cos(math.radians(a)), math.sin(math.radians(a))) for a in (0, 90, 45, 135, 22.5, 67.5, 112.5, 157.5)]
    for tri in tris:
        c = verts[tri].mean(axis=0)
        if not any(
            is_inside(obj, (c[0] + dx * reach, c[1] + dy * reach, z - 0.15))
            and is_inside(obj, (c[0] - dx * reach, c[1] - dy * reach, z - 0.15))
            for dx, dy in dirs
        ):
            return False
    return True


def overhang_faults(obj, max_deg: float, max_bridge: float) -> list:
    """Describe each downward-facing area that would need support.

    A face is a problem when it leans more than `max_deg` from vertical, is not
    resting on the bed, and is not a bridge of `max_bridge` or less held up at
    both ends.
    """
    v, t = _mesh(obj)
    a, b, c = v[t[:, 0]], v[t[:, 1]], v[t[:, 2]]
    cross = np.cross(b - a, c - a)
    area = np.linalg.norm(cross, axis=1) / 2.0
    ok = area > 1e-9
    normals = np.zeros_like(cross)
    normals[ok] = cross[ok] / (2.0 * area[ok])[:, None]
    zmin = v[:, 2].min()
    centroid_z = (a[:, 2] + b[:, 2] + c[:, 2]) / 3.0
    # a face leaning a degrees from vertical has a normal pointing down by sin(a)
    limit = -math.sin(math.radians(max_deg + FACET_TOL_DEG))
    # a chamfer rising from the bed's outline is only the first layers, whatever its slope
    tri_z = np.stack([a[:, 2], b[:, 2], c[:, 2]], axis=1)
    bed_chamfer = (tri_z.min(axis=1) <= zmin + 0.01) & (tri_z.max(axis=1) <= zmin + BED_CHAMFER_MAX)
    flagged = np.where(ok & (normals[:, 2] < limit) & (centroid_z > zmin + 0.05) & ~bed_chamfer)[0]
    if len(flagged) == 0:
        return []
    faults = []
    for group in _groups(t[flagged], v):
        tri_ids = flagged[group]
        g_area = float(area[tri_ids].sum())
        if g_area < 0.05:
            continue
        pts = v[t[tri_ids].reshape(-1)]
        z_low = float(pts[:, 2].min())
        centre, u, w, eu, ew = _min_rect(pts[:, :2])
        bridged = False
        if eu <= max_bridge + 1e-6 and _supported(obj, centre, u, w, eu, ew, z_low):
            bridged = True
        elif ew <= max_bridge + 1e-6 and _supported(obj, centre, w, u, ew, eu, z_low):
            bridged = True
        if not bridged:
            bridged = _narrow_strip(obj, v, t[tri_ids], g_area, z_low, max_bridge)
        if not bridged:
            faults.append(
                f"overhang of {g_area:.1f} mm^2 at z={z_low - zmin:.1f} mm above the bed, "
                f"about {eu:.1f} x {ew:.1f} mm, centred near ({centre[0]:.1f}, {centre[1]:.1f})"
            )
    return faults


# ---- bed chamfer -----------------------------------------------------------------


def _outline(obj, z: float):
    """(filled area, length) of the outer outlines of the cross-section at height z."""
    shape = shape_of(obj)
    bb = shape.BoundingBox()
    size = 4 * max(bb.xlen, bb.ylen, 1.0)
    plane = cq.Face.makePlane(size, size, basePnt=(bb.center.x, bb.center.y, z), dir=(0, 0, 1))
    filled = [cq.Face.makeFromWires(face.outerWire()) for face in shape.intersect(plane).Faces()]
    if not filled:
        return 0.0, 0.0
    # an island inside another outline (an engraving does this) must not count twice
    whole = filled[0].fuse(*filled[1:]).clean() if len(filled) > 1 else filled[0]
    faces = whole.Faces()
    return sum(f.Area() for f in faces), sum(f.outerWire().Length() for f in faces)


def bed_chamfer_ok(obj) -> bool:
    """True when the outline that touches the bed is pulled in, all the way round.

    A first layer that gets squashed wider ("elephant's foot") then stays inside
    the part's true outline instead of spoiling a fit.
    """
    zmin = z_range(obj)[0]
    low_area, low_len = _outline(obj, zmin + 0.05)
    high_area, _ = _outline(obj, zmin + 0.6)
    if low_len <= 0:
        return False
    return (high_area - low_area) >= 0.2 * low_len


# ---- mesh ---------------------------------------------------------------------------


def mesh_faults(obj) -> list:
    """Problems that would stop the part exporting as one clean printable solid."""
    shape = shape_of(obj)
    faults = []
    solids = shape.Solids()
    if len(solids) != 1:
        faults.append(f"expected one solid, found {len(solids)}")
    if not shape.isValid():
        faults.append("shape is not valid")
    v, t = _mesh(shape)
    mesh = trimesh.Trimesh(vertices=v, faces=t, process=True)
    if not mesh.is_watertight:
        faults.append("mesh is not watertight")
    if mesh.volume <= 0:
        faults.append("mesh has no positive volume")
    return faults


# ---- print pose ---------------------------------------------------------------------


def print_pose(obj, rotation) -> cq.Shape:
    """The part turned the way it prints and resting on the bed.

    `rotation` is ((axis x, y, z), degrees), or None for a part that prints as modelled.
    """
    shape = shape_of(obj)
    if rotation is not None:
        axis, degrees = rotation
        shape = shape.rotate(cq.Vector(0, 0, 0), cq.Vector(*axis), degrees)
    return shape.translate(cq.Vector(0, 0, -z_range(shape)[0]))
