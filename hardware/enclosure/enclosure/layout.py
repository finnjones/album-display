"""Where everything goes.

Turns the owner's measurements (taken on the panel's back, in "photo"
coordinates) into the unit frame, then decides where the rear cover, the
electronics tray, the screws, the keyholes and the foot go.

Unit frame: the finished unit seen from the back. Origin at the panel's
centre, x to the right, y up, z towards the viewer.
"""

from __future__ import annotations

import math
from dataclasses import dataclass
from functools import lru_cache

from .params import Params

QUADRANTS = ("TL", "TR", "BL", "BR")
SEARCH_LIMIT = 200  # arrangements tried in full before giving up
LAYOUT_PARAMS = (
    "esp32_size, power_board_size, toe_zone, header_a_photo, header_b_photo, "
    "power_header_photo, down_edge, input_header"
)
# what to look at when one detail of the cover is what stops an arrangement fitting
BLOCKERS = {
    "bed": ("the cover itself", "bed_circle_d, cover_wall, cover_radius"),
    "lugs": ("the tray's screw lugs", "lug_w, boss_d"),
    "keyholes": ("the wall-hanging keyholes", "keyhole_spacing, keyhole_patch, keyhole_clear, cover_h"),
    "wells": ("the cover's screw wells", "well_d, cover_radius, cover_wall"),
    "inserts": ("the panel's own screws under the cover", "inserts_photo, screw_head_d"),
}


@dataclass(frozen=True)
class Rect:
    x0: float
    y0: float
    x1: float
    y1: float

    @property
    def cx(self) -> float:
        return (self.x0 + self.x1) / 2.0

    @property
    def cy(self) -> float:
        return (self.y0 + self.y1) / 2.0

    @property
    def w(self) -> float:
        return self.x1 - self.x0

    @property
    def h(self) -> float:
        return self.y1 - self.y0

    def grown(self, d: float) -> "Rect":
        return Rect(self.x0 - d, self.y0 - d, self.x1 + d, self.y1 + d)

    def contains(self, o: "Rect", eps: float = 1e-6) -> bool:
        return o.x0 >= self.x0 - eps and o.y0 >= self.y0 - eps and o.x1 <= self.x1 + eps and o.y1 <= self.y1 + eps

    def contains_point(self, x: float, y: float, eps: float = 1e-6) -> bool:
        return self.x0 - eps <= x <= self.x1 + eps and self.y0 - eps <= y <= self.y1 + eps

    def overlaps(self, o: "Rect", eps: float = 1e-6) -> bool:
        """True when the two share area (touching edges do not count)."""
        return self.x0 < o.x1 - eps and o.x0 < self.x1 - eps and self.y0 < o.y1 - eps and o.y0 < self.y1 - eps

    @staticmethod
    def bbox(rects) -> "Rect":
        rects = list(rects)
        return Rect(
            min(r.x0 for r in rects), min(r.y0 for r in rects), max(r.x1 for r in rects), max(r.y1 for r in rects)
        )

    @staticmethod
    def around(x: float, y: float, half: float) -> "Rect":
        return Rect(x - half, y - half, x + half, y + half)


@dataclass(frozen=True)
class BoardSpot:
    """One circuit board's place on the tray."""

    board: Rect  # the board itself
    pocket: Rect  # the board plus clearance
    part: Rect  # the tray under it: pocket, ribs and toe strip
    toe: Rect  # strip beyond one end of the board, where its clamp screws down
    axis: str  # "x" or "y": the direction the board's length runs
    end_rib: bool  # a rib closes the end opposite the toe


@dataclass(frozen=True)
class Layout:
    cover: Rect
    power: BoardSpot
    esp32: BoardSpot
    lugs: tuple  # tray screw positions
    wells: dict  # cover screw positions by corner piece
    keyholes: tuple
    encloses_output: bool


# ---- coordinates -------------------------------------------------------------


def to_unit(p: Params, L: float, T: float) -> tuple:
    h = p.half
    if p.down_edge == "bottom":
        return (L - h, h - T)
    if p.down_edge == "left":
        return (T - h, L - h)
    if p.down_edge == "top":
        return (h - L, T - h)
    if p.down_edge == "right":
        return (h - T, h - L)
    raise ValueError(f"down_edge must be bottom, left, top or right, got {p.down_edge!r}")


def _rect_photo(p: Params, L0: float, T0: float, L1: float, T1: float) -> Rect:
    ax, ay = to_unit(p, L0, T0)
    bx, by = to_unit(p, L1, T1)
    return Rect(min(ax, bx), min(ay, by), max(ax, bx), max(ay, by))


def _rect_photo_centred(p: Params, centre, size) -> Rect:
    (L, T), (sl, st) = centre, size
    return _rect_photo(p, L - sl / 2, T - st / 2, L + sl / 2, T + st / 2)


def inserts(p: Params) -> list:
    return [to_unit(p, L, T) for L, T in p.inserts_photo]


def quadrant_of(x: float, y: float) -> str:
    """Which corner piece a point belongs to.

    A point exactly on a join goes to the piece on one fixed side of it, chosen so that the
    choice is the same after a half turn: the panel's screw pattern has that symmetry, and
    this keeps two screws in every piece when a screw sits on a join.
    """
    eps = 1e-6
    if abs(y) <= eps and abs(x) > eps:
        return ("T" if x < 0 else "B") + ("L" if x < 0 else "R")
    if abs(x) <= eps and abs(y) > eps:
        return ("T" if y > 0 else "B") + ("R" if y > 0 else "L")
    return ("T" if y > 0 else "B") + ("L" if x < 0 else "R")


def inserts_by_corner(p: Params) -> dict:
    out = {q: [] for q in QUADRANTS}
    for x, y in inserts(p):
        out[quadrant_of(x, y)].append((x, y))
    return out


def _header(p: Params, name: str) -> Rect:
    centre = p.header_a_photo if name == "A" else p.header_b_photo
    return _rect_photo_centred(p, centre, p.header_size)


def input_header(p: Params) -> Rect:
    return _header(p, p.input_header)


def output_header(p: Params) -> Rect:
    return _header(p, "B" if p.input_header == "A" else "A")


def power_header(p: Params) -> Rect:
    return _rect_photo_centred(p, p.power_header_photo, p.power_header_size)


def open_areas(p: Params) -> list:
    return [_rect_photo(p, *a) for a in p.open_areas_photo]


def windows(p: Params) -> dict:
    """Openings in the back plate, one round each connector."""
    m = p.header_margin
    return {
        "input": input_header(p).grown(m),
        "output": output_header(p).grown(m),
        "power": power_header(p).grown(m),
    }


def rounded_rect_circle(r: Rect, radius: float) -> float:
    """Diameter of the smallest circle round a rectangle with rounded corners."""
    radius = min(radius, r.w / 2, r.h / 2)
    return 2.0 * (math.hypot(r.w / 2 - radius, r.h / 2 - radius) + radius)


def _edge_distance(r: Rect, radius: float, x: float, y: float) -> float:
    """How far a point inside a rounded rectangle is from its outline."""
    dx = min(x - r.x0, r.x1 - x)
    dy = min(y - r.y0, r.y1 - y)
    if dx >= radius or dy >= radius:
        return min(dx, dy)
    return radius - math.hypot(radius - dx, radius - dy)


# ---- screws into the back plate -------------------------------------------------


def boss_ok(p: Params, x: float, y: float) -> bool:
    """Can a screw boss hang from the inside of the back plate here?

    It has to drop into one of the panel's open areas, miss the connectors and
    the panel's own screws, and stay off the joins between corner pieces.
    """
    r = p.boss_d / 2.0
    areas, wins, ins = _facts(p)
    if min(abs(x), abs(y)) < r + 1.0:
        return False
    if not any(a.contains_point(x, y) for a in areas):
        return False
    if any(w.contains_point(x, y) for w in wins):
        return False
    keep = p.screw_head_d / 2.0 + r + 2.0
    return all(math.hypot(x - ix, y - iy) >= keep for ix, iy in ins)


@lru_cache(maxsize=64)
def _facts(p: Params) -> tuple:
    """Where bosses may go (shrunk open areas), where they may not (grown windows), and the inserts."""
    r = p.boss_d / 2.0
    return (
        tuple(a.grown(-r) for a in open_areas(p)),
        tuple(w.grown(r + 0.5) for w in windows(p).values()),
        tuple(inserts(p)),
    )


# ---- the tray ---------------------------------------------------------------------


def _spot(p: Params, size, x0: float, y0: float, axis: str, end_rib: bool) -> BoardSpot:
    """A board's tray part with its lower-left corner at (x0, y0); the toe strip is at the far end."""
    c, r, t = p.board_clear, p.rib, p.toe_zone
    pl, pw = size[0] + 2 * c, size[1] + 2 * c
    lead = r if end_rib else 0.0
    if axis == "y":
        pocket = Rect(x0 + r, y0 + lead, x0 + r + pw, y0 + lead + pl)
        toe = Rect(x0, pocket.y1, x0 + pw + 2 * r, pocket.y1 + t)
    else:
        pocket = Rect(x0 + lead, y0 + r, x0 + lead + pl, y0 + r + pw)
        toe = Rect(pocket.x1, y0, pocket.x1 + t, y0 + pw + 2 * r)
    part = Rect(x0, y0, toe.x1, toe.y1)
    return BoardSpot(pocket.grown(-c), pocket, part, toe, axis, end_rib)


def _spot_size(p: Params, size, axis: str, end_rib: bool) -> tuple:
    s = _spot(p, size, 0.0, 0.0, axis, end_rib).part
    return s.w, s.h


def _by_abs(values) -> list:
    return sorted(values, key=lambda v: (abs(v), v))


def _esp32_candidates(p: Params, power: BoardSpot, y_floor: float):
    """Places for the ESP32's part of the tray, touching the power board's part. Best first."""
    pp = power.part
    share = 10.0
    for axis in ("x", "y"):
        w, _ = _spot_size(p, p.esp32_size, axis, True)
        reach = int(w / 2 + pp.w / 2 - share)
        for off in _by_abs(range(-reach, reach + 1)):
            yield _spot(p, p.esp32_size, pp.cx - w / 2 + off, pp.y1, axis, True)
    for axis in ("y", "x"):
        w, _ = _spot_size(p, p.esp32_size, axis, True)
        for x0 in (pp.x1, pp.x0 - w):
            for up in range(0, max(int(pp.h - share), 0) + 1):
                yield _spot(p, p.esp32_size, x0, y_floor + up, axis, True)


def _lugs(p: Params, power: BoardSpot, esp32: BoardSpot, allowed: Rect):
    """Two or three places for the screws that hold the tray down, well spread."""
    half = p.lug_w / 2.0
    parts = (power.part, esp32.part)
    wins = list(windows(p).values())
    room = allowed.grown(-p.clearance)
    found = []
    for part in parts:
        xs = [part.x0 + half + k for k in range(int(max(part.w - p.lug_w, 0)) + 1)]
        ys = [part.y0 + half + k for k in range(int(max(part.h - p.lug_w, 0)) + 1)]
        spots = [(x, part.y0 - half) for x in xs] + [(x, part.y1 + half) for x in xs]
        spots += [(part.x0 - half, y) for y in ys] + [(part.x1 + half, y) for y in ys]
        for x, y in spots:
            sq = Rect.around(x, y, half)
            if not room.contains(sq) or not boss_ok(p, x, y):
                continue
            if any(sq.overlaps(o) for o in parts) or any(sq.overlaps(w) for w in wins):
                continue
            found.append((x, y))
    if len(found) < 2:
        return None

    def dist(a, b):
        return math.hypot(a[0] - b[0], a[1] - b[1])

    mx = sum(q[0] for q in found) / len(found)
    my = sum(q[1] for q in found) / len(found)
    a = max(found, key=lambda q: dist(q, (mx, my)))
    b = max(found, key=lambda q: dist(q, a))
    a = max(found, key=lambda q: dist(q, b))
    if dist(a, b) < 30.0:
        return None
    chosen = [a, b]
    c = max(found, key=lambda q: min(dist(q, a), dist(q, b)))
    if min(dist(c, a), dist(c, b)) >= 30.0:
        chosen.append(c)
    return tuple(sorted(chosen))


def _lug_rects(p: Params, lugs) -> list:
    return [Rect.around(x, y, p.lug_w / 2.0) for x, y in lugs]


# ---- the cover ----------------------------------------------------------------------


def _wells(p: Params, cover: Rect, solid: list):
    """One cover screw in each corner piece, as near that corner of the cover as it can go."""
    inset = p.well_inset
    ring = Rect(cover.x0 + inset, cover.y0 + inset, cover.x1 - inset, cover.y1 - inset)
    if ring.w <= 0 or ring.h <= 0:
        return None
    # sampled from both ends of each side, so left and right get mirror-image choices
    pts = []
    for k in range(int(ring.w / 2) + 1):
        for x in (ring.x0 + k, ring.x1 - k):
            pts += [(x, ring.y0, 1), (x, ring.y1, 1)]
    for k in range(int(ring.h / 2) + 1):
        for y in (ring.y0 + k, ring.y1 - k):
            pts += [(ring.x0, y, 0), (ring.x1, y, 0)]
    wins = list(windows(p).values())
    keep = p.well_wall_r + p.clearance
    corners = {
        "TL": (cover.x0, cover.y1),
        "TR": (cover.x1, cover.y1),
        "BL": (cover.x0, cover.y0),
        "BR": (cover.x1, cover.y0),
    }
    best: dict = {}
    for x, y, on_end_wall in pts:
        if _edge_distance(cover, p.cover_radius, x, y) < inset - 1e-6 or not boss_ok(p, x, y):
            continue
        if any(r.grown(keep).contains_point(x, y) for r in solid):
            continue
        if any(w.grown(keep).contains_point(x, y) for w in wins):
            continue
        q = quadrant_of(x, y)
        d = math.hypot(x - corners[q][0], y - corners[q][1]) + 0.01 * on_end_wall  # side walls win a tie
        if q not in best or d < best[q][0] - 1e-9:
            best[q] = (d, (x, y))
    if set(best) != set(QUADRANTS):
        return None
    return {q: best[q][1] for q in QUADRANTS}


def keyhole_patch(p: Params, x: float, y: float) -> Rect:
    """The thickened area round a keyhole whose hanging point is (x, y)."""
    half = p.keyhole_patch / 2.0
    return Rect(x - half, y - p.keyhole_slot_len - half, x + half, y + half)


def _tall_rects(p: Params, power: BoardSpot, esp32: BoardSpot) -> list:
    """Areas where something stands too tall for a wall screw's head to sit above it."""
    room = p.cover_h - p.cover_wall - p.keyhole_clear
    wins = windows(p)
    tall = []
    if p.tray_t + p.esp32_size[2] > room:
        tall.append(esp32.pocket)
    if p.tray_t + p.power_board_size[2] > room:
        tall.append(power.pocket)
    if p.jumper_plug_h - p.back_plate > room:
        tall.append(wins["input"])
    if p.power_plug_h - p.back_plate > room:
        tall.append(wins["power"])
    return tall


def _keyholes(p: Params, cover: Rect, tall: list, wells: dict):
    """Two keyholes side by side, as high in the cover as they fit. `wells` may be empty."""
    inner = cover.grown(-p.cover_wall)
    xs = (cover.cx - p.keyhole_spacing / 2.0, cover.cx + p.keyhole_spacing / 2.0)
    well_rects = [Rect.around(x, y, p.well_wall_r) for x, y in wells.values()]
    y = inner.y1 - p.keyhole_patch / 2.0
    while y > cover.cy:
        patches = [keyhole_patch(p, x, y) for x in xs]
        if all(inner.contains(k) for k in patches) and not any(
            k.overlaps(o) for k in patches for o in tall + well_rects
        ):
            return tuple((x, y) for x in xs)
        y -= 0.5
    return None


def _inserts_clear(p: Params, cover: Rect, solid: list, wells: dict) -> bool:
    """The panel's own screws are either well outside the cover or in free space inside it."""
    r = p.screw_head_d / 2.0 + p.clearance
    for ix, iy in inserts(p):
        if not cover.grown(r).contains_point(ix, iy):
            continue
        if not cover.grown(-p.cover_wall - r).contains_point(ix, iy):
            return False
        if any(s.grown(r).contains_point(ix, iy) for s in solid):
            return False
        if any(math.hypot(ix - wx, iy - wy) < r + p.well_wall_r for wx, wy in wells.values()):
            return False
    return True


def _finish(p: Params, need: list, power: BoardSpot, esp32: BoardSpot, enclose: bool, why: dict):
    """A full layout for these board positions, or None. `why` counts what got in the way."""

    def blocked(what):
        why[what] = why.get(what, 0) + 1

    parts = [power.part, esp32.part]
    allowed = Rect.bbox(need + [Rect.bbox(parts).grown(p.clearance)])
    base = allowed.grown(p.cover_wall)
    if rounded_rect_circle(base, p.cover_radius) > p.bed_circle_d:
        blocked("bed")
        return None
    lugs = _lugs(p, power, esp32, allowed)
    if lugs is None:
        blocked("lugs")
        return None
    solid = parts + _lug_rects(p, lugs)
    tall = _tall_rects(p, power, esp32)
    out = windows(p)["output"]
    half = max(abs(base.x0), abs(base.x1))
    shapes = [Rect(-half, base.y0, half, base.y1)]
    if shapes[0] != base:
        shapes.append(base)
    for shape in shapes:
        for grow in range(0, 26):
            cover = Rect(shape.x0, shape.y0, shape.x1, shape.y1 + grow)
            if rounded_rect_circle(cover, p.cover_radius) > p.bed_circle_d:
                break
            inside = cover.grown(-p.cover_wall).contains(out)
            if not inside and cover.grown(p.clearance).overlaps(out):
                continue
            if _keyholes(p, cover, tall, {}) is None:
                blocked("keyholes")
                continue
            wells = _wells(p, cover, solid)
            if wells is None:
                blocked("wells")
                continue
            if not _inserts_clear(p, cover, solid, wells):
                blocked("inserts")
                continue
            keys = _keyholes(p, cover, tall, wells)
            if keys is None:
                blocked("keyholes")
                continue
            return Layout(cover, power, esp32, lugs, wells, keys, inside)
    return None


def _plan(p: Params, enclose: bool) -> Layout:
    wins = windows(p)
    need = [wins["input"], wins["power"]] + ([wins["output"]] if enclose else [])
    inner_y0 = min(r.y0 for r in need)
    usb_height = inner_y0 - p.cover_wall + p.outer_half + p.foot_lift
    if usb_height < p.usb_min_height - 1e-9:
        raise ValueError(
            f"the USB-C opening would be {usb_height:.1f} mm above the shelf, under usb_min_height "
            f"{p.usb_min_height} mm: the connectors (header_a_photo, header_b_photo, power_header_photo, "
            f"down_edge, input_header) put the rear cover too low"
        )
    y_floor = inner_y0 + p.clearance
    avoid = list(wins.values())
    pw, _ = _spot_size(p, p.power_board_size, "y", False)
    tries = 0
    why: dict = {}
    for xc in _by_abs(range(-60, 61)):
        power = _spot(p, p.power_board_size, xc - pw / 2, y_floor, "y", False)
        if any(power.part.overlaps(w) for w in avoid):
            continue
        for esp32 in _esp32_candidates(p, power, y_floor):
            if any(esp32.part.overlaps(w) for w in avoid):
                continue
            box = Rect.bbox(need + [power.part, esp32.part]).grown(p.cover_wall)
            if rounded_rect_circle(box, p.cover_radius) > p.bed_circle_d:
                continue
            tries += 1
            if tries > SEARCH_LIMIT:
                break
            done = _finish(p, need, power, esp32, enclose, why)
            if done is not None:
                return done
        if tries > SEARCH_LIMIT:
            break
    hint = ""
    if why:
        what, names = BLOCKERS[max(why, key=why.get)]
        hint = f"; what most often would not fit was {what} ({names})"
    raise ValueError(
        f"no arrangement of the boards under the rear cover fits the {p.bed_circle_d} mm bed circle "
        f"with room for its screws and keyholes; check {LAYOUT_PARAMS}{hint}"
    )


@lru_cache(maxsize=64)
def plan(p: Params) -> Layout:
    errors = []
    for enclose in (True, False):
        try:
            return _plan(p, enclose)
        except ValueError as e:
            if str(e) not in errors:
                errors.append(str(e))
    raise ValueError("; ".join(errors))


# ---- what the part modules ask for ---------------------------------------------------


def cover_rect(p: Params) -> Rect:
    return plan(p).cover


def cover_encloses_output(p: Params) -> bool:
    return plan(p).encloses_output


def cover_screws(p: Params) -> dict:
    return dict(plan(p).wells)


def keyholes(p: Params) -> list:
    return list(plan(p).keyholes)


def esp32_spot(p: Params) -> BoardSpot:
    return plan(p).esp32


def power_spot(p: Params) -> BoardSpot:
    return plan(p).power


def esp32_rect(p: Params) -> Rect:
    return plan(p).esp32.pocket


def power_board_rect(p: Params) -> Rect:
    return plan(p).power.pocket


def tray_rects(p: Params) -> list:
    """The tray's two main rectangles: under the power board and under the ESP32."""
    return [plan(p).power.part, plan(p).esp32.part]


def tray_screws(p: Params) -> list:
    return list(plan(p).lugs)


def tray_lugs(p: Params) -> list:
    """Square ears on the tray, one under each tray screw."""
    return _lug_rects(p, plan(p).lugs)


def tray_rect(p: Params) -> Rect:
    return Rect.bbox(tray_rects(p) + tray_lugs(p))


def usb_port(p: Params) -> tuple:
    """Centre of the USB-C opening in the cover's bottom wall."""
    lay = plan(p)
    return (lay.power.pocket.cx, lay.cover.y0, p.back_plate + p.tray_t + p.usb_port_z)


def foot_centres(p: Params) -> list:
    return [-p.foot_spacing / 2.0, p.foot_spacing / 2.0]


def foot_flanges(p: Params) -> list:
    """Where each foot lies against the back plates."""
    hw = p.foot_flange_w / 2.0
    return [Rect(x - hw, -p.outer_half, x + hw, -p.outer_half + p.foot_flange_h) for x in foot_centres(p)]


def foot_screws(p: Params) -> list:
    """Two screws for each foot, either side of its fin."""
    y = -p.outer_half + p.foot_flange_h - p.foot_screw_edge
    pts = [(x + s * p.foot_screw_offset, y) for x in foot_centres(p) for s in (-1, 1)]
    if p.foot_flange_h > cover_rect(p).y0 + p.outer_half - 1.0:
        raise ValueError(f"foot_flange_h {p.foot_flange_h} mm reaches the rear cover")
    usb_x, half = usb_port(p)[0], p.usb_opening[0] / 2.0 + 3.0
    left, right = foot_flanges(p)
    if left.x1 > usb_x - half or right.x0 < usb_x + half:
        raise ValueError(
            f"the feet leave no gap for the USB-C cable at x = {usb_x:.1f}; check foot_spacing {p.foot_spacing} "
            f"and foot_flange_w {p.foot_flange_w}"
        )
    for f in (left, right):
        for ix, iy in inserts(p):
            if f.grown(p.screw_head_d / 2.0 + p.clearance).contains_point(ix, iy):
                raise ValueError(
                    f"a foot would cover the panel screw at ({ix:.1f}, {iy:.1f}); check foot_spacing {p.foot_spacing}, "
                    f"foot_flange_w {p.foot_flange_w}, foot_flange_h {p.foot_flange_h}, inserts_photo, down_edge"
                )
    for px, py in pts:
        if not boss_ok(p, px, py):
            raise ValueError(
                f"a foot screw at ({px:.1f}, {py:.1f}) has nowhere to go; check foot_spacing, foot_flange_h, "
                f"foot_screw_offset, open_areas_photo, inserts_photo"
            )
    return pts


# ---- back plate details ------------------------------------------------------------------


@dataclass(frozen=True)
class Tab:
    """A tongue of one corner piece's back plate that reaches over a join to carry a panel screw."""

    owner: str
    neighbour: str
    rect: Rect
    notch: Rect  # what the neighbour gives up: the tab plus clearance


def tabs(p: Params) -> list:
    out = []
    lim = p.inner_half - 2.0
    c, half = p.clearance, p.tab_width / 2.0
    for x, y in inserts(p):
        owner = quadrant_of(x, y)
        if abs(y) < p.tab_trigger:
            a = max(x - half, -lim if x < 0 else 0.0)
            b = min(x + half, 0.0 if x < 0 else lim)
            if owner[0] == "T":
                rect, notch = Rect(a, -p.tab_reach, b, 0.0), Rect(a - c, -p.tab_reach - c, b + c, 0.0)
            else:
                rect, notch = Rect(a, 0.0, b, p.tab_reach), Rect(a - c, 0.0, b + c, p.tab_reach + c)
            out.append(Tab(owner, ("B" if owner[0] == "T" else "T") + owner[1], rect, notch))
        elif abs(x) < p.tab_trigger:
            a = max(y - half, -lim if y < 0 else 0.0)
            b = min(y + half, 0.0 if y < 0 else lim)
            if owner[1] == "R":
                rect, notch = Rect(-p.tab_reach, a, 0.0, b), Rect(-p.tab_reach - c, a - c, 0.0, b + c)
            else:
                rect, notch = Rect(0.0, a, p.tab_reach, b), Rect(0.0, a - c, p.tab_reach + c, b + c)
            out.append(Tab(owner, owner[0] + ("L" if owner[1] == "R" else "R"), rect, notch))
    return out


def boss_points(p: Params) -> list:
    """Every screw that goes into a boss on the inside of the back plates."""
    return list(cover_screws(p).values()) + foot_screws(p) + tray_screws(p)


def _point_rect_distance(r: Rect, x: float, y: float) -> float:
    return math.hypot(max(r.x0 - x, 0.0, x - r.x1), max(r.y0 - y, 0.0, y - r.y1))


def vents(p: Params) -> list:
    """Upright slots through the back plates, over the panel's open areas, wherever the back is bare."""
    keep = p.vent_keep
    cover = cover_rect(p)
    reach = max(abs(cover.x0), abs(cover.x1))
    blocked = [Rect(-reach, cover.y0, reach, cover.y1).grown(3.0)] + [f.grown(2.0) for f in foot_flanges(p)]
    blocked += [w.grown(3.0) for w in windows(p).values()]
    posts = [(x, y, keep + p.panel_hole_d / 2.0) for x, y in inserts(p)]
    posts += [(x, y, keep) for x, y in boss_points(p)]
    hw, hl = p.vent_w / 2.0, p.vent_len / 2.0
    ok = {}
    for area in open_areas(p):
        room = area.grown(-1.0)
        step = p.vent_len + p.vent_gap
        rows = int((room.h - p.vent_len) // step) + 1 if room.h >= p.vent_len else 0
        ys = [(room.y1 - hl - j * step) if area.cy >= 0 else (room.y0 + hl + j * step) for j in range(rows)]
        cols = int(max(abs(room.x0), abs(room.x1)) // p.vent_pitch) + 1
        xs = [s * (p.vent_pitch / 2.0 + k * p.vent_pitch) for k in range(cols) for s in (-1, 1)]
        for y in ys:
            for x in xs:
                slot = Rect(x - hw, y - hl, x + hw, y + hl)
                if not room.contains(slot):
                    continue
                if min(abs(slot.x0), abs(slot.x1)) < keep - 1e-6 or slot.x0 * slot.x1 < 0:
                    continue
                if min(abs(slot.y0), abs(slot.y1)) < keep - 1e-6 or slot.y0 * slot.y1 < 0:
                    continue
                if any(slot.overlaps(b) for b in blocked):
                    continue
                if any(_point_rect_distance(slot, px, py) < d for px, py, d in posts):
                    continue
                ok[(round(x, 3), round(y, 3))] = slot
    # keep only slots whose mirror image also survived, and only rows of three or more side by side,
    # so the pattern looks deliberate
    mirrored = {k: s for k, s in ok.items() if (round(-k[0], 3), k[1]) in ok}
    rows: dict = {}
    for x, y in sorted(mirrored):
        rows.setdefault(y, []).append(x)
    keep_keys = []
    for y, xs in rows.items():
        run = [xs[0]]
        for x in xs[1:] + [None]:
            if x is not None and x - run[-1] <= p.vent_pitch + 1e-6:
                run.append(x)
                continue
            if len(run) >= 3:
                keep_keys += [(rx, y) for rx in run]
            run = [x]
    return [mirrored[k] for k in sorted(keep_keys)]


# ---- tray details ---------------------------------------------------------------------------


def rib_rects(p: Params, spot: BoardSpot) -> list:
    """Low walls that locate a board: along both long sides, and stubs across its closed end."""
    part, pocket = spot.part, spot.pocket
    gap = p.usb_opening[0]  # left open in the end wall, so a cable can reach a socket on that end
    out = []
    if spot.axis == "x":
        stop = pocket.x1 - p.clamp_overlap - p.board_clear
        out += [Rect(part.x0, part.y0, stop, pocket.y0), Rect(part.x0, pocket.y1, stop, part.y1)]
        if spot.end_rib:
            if part.h - gap >= 6.0:
                out += [Rect(part.x0, part.y0, pocket.x0, part.cy - gap / 2), Rect(part.x0, part.cy + gap / 2, pocket.x0, part.y1)]
            else:
                out.append(Rect(part.x0, part.y0, pocket.x0, part.y1))
    else:
        stop = pocket.y1 - p.clamp_overlap - p.board_clear
        out += [Rect(part.x0, part.y0, pocket.x0, stop), Rect(pocket.x1, part.y0, part.x1, stop)]
        if spot.end_rib:
            if part.w - gap >= 6.0:
                out += [Rect(part.x0, part.y0, part.cx - gap / 2, pocket.y0), Rect(part.cx + gap / 2, part.y0, part.x1, pocket.y0)]
            else:
                out.append(Rect(part.x0, part.y0, part.x1, pocket.y0))
    return out


def clamp_rect(p: Params, spot: BoardSpot) -> Rect:
    """Footprint of the plate that screws to the toe strip and reaches over the end of the board."""
    if spot.axis == "x":
        return Rect(spot.pocket.x1 - p.clamp_overlap, spot.part.y0, spot.toe.x1, spot.part.y1)
    return Rect(spot.part.x0, spot.pocket.y1 - p.clamp_overlap, spot.part.x1, spot.toe.y1)


def clamp_points(p: Params, spot: BoardSpot) -> list:
    """The clamp plate's two screws."""
    if spot.axis == "x":
        d = spot.part.h / 2.0 - 5.0
        return [(spot.toe.cx, spot.part.cy - d), (spot.toe.cx, spot.part.cy + d)]
    d = spot.part.w / 2.0 - 5.0
    return [(spot.part.cx - d, spot.toe.cy), (spot.part.cx + d, spot.toe.cy)]
