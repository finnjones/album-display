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


BED_INSET_MIN = 0.2  # the first layer's outline must sit at least this far inside the outline above it
BED_GAP_MAX = 3.0  # a stretch of bed outline with no chamfer may be no longer than this (tiny grooves are fine)


def _filled_section(obj, z: float) -> list:
    """The cross-section at height z as faces with their holes filled in, merged where they overlap."""
    shape = shape_of(obj)
    bb = shape.BoundingBox()
    size = 4 * max(bb.xlen, bb.ylen, 1.0)
    plane = cq.Face.makePlane(size, size, basePnt=(bb.center.x, bb.center.y, z), dir=(0, 0, 1))
    filled = [cq.Face.makeFromWires(face.outerWire()) for face in shape.intersect(plane).Faces()]
    if not filled:
        return []
    # an island inside another outline (an engraving does this) must not count twice
    whole = filled[0].fuse(*filled[1:]).clean() if len(filled) > 1 else filled[0]
    return whole.Faces()


def _outline(obj, z: float):
    """(filled area, length) of the outer outlines of the cross-section at height z."""
    faces = _filled_section(obj, z)
    return sum(f.Area() for f in faces), sum(f.outerWire().Length() for f in faces)


def bed_chamfer_gaps(obj) -> list:
    """Stretches of the bed outline that are not pulled in: (x, y, length in mm) for each.

    Walks the outline just above the chamfer and measures, point by point, how far the
    first layer's outline sits inside it.
    """
    from OCP.BRepExtrema import BRepExtrema_DistShapeShape

    zmin = z_range(obj)[0]
    z_low = zmin + 0.05
    low = _filled_section(obj, z_low)
    if not low:
        return [(0.0, 0.0, float("inf"))]
    first_layer = cq.Compound.makeCompound(low).wrapped
    gaps = []
    for face in _filled_section(obj, zmin + 0.6):
        wire = face.outerWire()
        length = wire.Length()
        n = max(int(math.ceil(length / 0.5)), 8)
        pts, bad = [], []
        for i in range(n):
            q = wire.positionAt(i / n)
            probe = cq.Vertex.makeVertex(q.x, q.y, z_low).wrapped
            pts.append((q.x, q.y))
            bad.append(BRepExtrema_DistShapeShape(probe, first_layer).Value() < BED_INSET_MIN)
        if all(bad):
            gaps.append((pts[0][0], pts[0][1], length))
            continue
        start = bad.index(False)  # begin at a good point, so a bad stretch never wraps round the end
        run = []
        for k in range(1, n + 1):
            i = (start + k) % n
            if bad[i]:
                run.append(i)
                continue
            if len(run) * length / n > BED_GAP_MAX:
                mx, my = pts[run[len(run) // 2]]
                gaps.append((mx, my, len(run) * length / n))
            run = []
    return gaps


def bed_chamfer_ok(obj) -> bool:
    """True when the outline that touches the bed is pulled in, all the way round.

    A first layer that gets squashed wider ("elephant's foot") then stays inside
    the part's true outline instead of spoiling a fit.
    """
    return bed_chamfer_gaps(obj) == []


# ---- wall thickness -------------------------------------------------------------------


def _ray_hits(org, dirs, reach, a, e1, e2, normals, lo, hi):
    """For each ray, (distance, triangle) of the nearest face it leaves the solid through within `reach`.

    Only faces roughly square to the ray count: that is the far side of a wall, not the
    sloping side of a chamfer or a sharp edge.
    """
    best = np.full(len(org), np.inf)
    partner = np.full(len(org), -1)
    order = np.argsort(org[:, 0])
    end = org + dirs * reach
    slo, shi = np.minimum(org, end), np.maximum(org, end)
    for s in range(0, len(order), 256):
        rays = order[s:s + 256]
        near = np.where((hi[:, 0] >= slo[rays, 0].min()) & (lo[:, 0] <= shi[rays, 0].max()))[0]
        if not len(near):
            continue
        cand = np.all(slo[rays, None, :] <= hi[None, near, :], axis=2) & np.all(
            shi[rays, None, :] >= lo[None, near, :], axis=2
        )
        ri, ti = np.nonzero(cand)
        if not len(ri):
            continue
        ray, tri = rays[ri], near[ti]
        o, d = org[ray], dirs[ray]
        pv = np.cross(d, e2[tri])
        det = np.einsum("ij,ij->i", e1[tri], pv)
        good = np.abs(det) > 1e-12
        inv = np.zeros_like(det)
        inv[good] = 1.0 / det[good]
        tv = o - a[tri]
        u = np.einsum("ij,ij->i", tv, pv) * inv
        qv = np.cross(tv, e1[tri])
        w = np.einsum("ij,ij->i", d, qv) * inv
        dist = np.einsum("ij,ij->i", e2[tri], qv) * inv
        square = np.einsum("ij,ij->i", normals[tri], d) > 0.9
        hit = good & square & (u >= -1e-9) & (w >= -1e-9) & (u + w <= 1 + 1e-9) & (dist > 1e-3) & (dist < reach)
        for r, t, dd in zip(ray[hit], tri[hit], dist[hit]):
            if dd < best[r]:
                best[r], partner[r] = dd, t
    return best, partner


def thin_walls(obj, min_wall: float) -> list:
    """Walls thinner than `min_wall`, each as a plain sentence. Empty when there are none.

    From points all over the surface, looks straight into the solid and measures how far it is
    to the other side. Chamfers and sharp edges do not count as walls.
    """
    verts, tris = _mesh(obj)
    a, b, c = verts[tris[:, 0]], verts[tris[:, 1]], verts[tris[:, 2]]
    cross = np.cross(b - a, c - a)
    twice = np.linalg.norm(cross, axis=1)
    ok = twice > 1e-9
    normals = np.zeros_like(cross)
    normals[ok] = cross[ok] / twice[ok][:, None]
    area = twice / 2.0
    lo, hi = np.minimum(np.minimum(a, b), c), np.maximum(np.maximum(a, b), c)
    centre = (a + b + c) / 3.0
    idx = np.where(ok)[0]
    big = idx[area[idx] > 25.0]  # big flat faces get more than one look
    ray_tri = np.concatenate([idx, big, big, big])
    points = np.concatenate([centre[idx]] + [(centre[big] + corner[big]) / 2.0 for corner in (a, b, c)])
    dirs = -normals[ray_tri]
    reach = min_wall - 0.02
    dist, partner = _ray_hits(points + 1e-4 * dirs, dirs, reach, a, b - a, c - a, normals, lo, hi)
    thin = np.isfinite(dist)
    if not thin.any():
        return []
    # one fault per wall: a triangle, the face it looks through to, and flagged neighbours belong together
    thickness: dict = {}
    for t, d in zip(ray_tri[thin], dist[thin]):
        thickness[t] = min(d, thickness.get(t, np.inf))
    pairs = set(zip(ray_tri[thin].tolist(), partner[thin].tolist()))
    members = np.array(sorted({t for pair in pairs for t in pair}))
    where = {t: n for n, t in enumerate(members)}
    group_of = list(range(len(members)))

    def find(n):
        while group_of[n] != n:
            group_of[n] = group_of[group_of[n]]
            n = group_of[n]
        return n

    for g in _groups(tris[members], verts):
        for n in g[1:]:
            group_of[find(n)] = find(g[0])
    for t, q in pairs:
        group_of[find(where[t])] = find(where[q])
    walls: dict = {}
    for n, t in enumerate(members):
        walls.setdefault(find(n), []).append(t)
    out = []
    for group in walls.values():
        flagged = [t for t in group if t in thickness]
        if sum(area[t] for t in flagged) < 1.0:
            continue  # a sliver of mesh, not a wall
        pts = verts[tris[flagged]].reshape(-1, 3)
        size = np.sort(pts.max(axis=0) - pts.min(axis=0))[::-1]
        x, y, z = pts.mean(axis=0)
        out.append(
            f"wall only {min(thickness[t] for t in flagged):.1f} mm thick (the least is {min_wall} mm), "
            f"about {size[0]:.0f} x {size[1]:.0f} mm, near ({x:.1f}, {y:.1f}, {z:.1f})"
        )
    return sorted(out)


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
