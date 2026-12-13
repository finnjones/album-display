import cadquery as cq
import pytest

from enclosure import checks, corner, layout, panel
from enclosure.params import Params

P = Params()
PIECES = ("TL", "TR", "BL", "BR")
R = P.outer_half - P.frame_wall / 2  # middle of the wall
# seam name -> (piece with the tongue, piece with the pocket, outward direction, direction the tongue points)
SEAMS = {
    "left": ("BL", "TL", (-1, 0), (0, 1)),
    "bottom": ("BL", "BR", (0, -1), (1, 0)),
    "right": ("TR", "BR", (1, 0), (0, -1)),
    "top": ("TR", "TL", (0, 1), (-1, 0)),
}


def piece(which):
    return corner.corner_piece(P, which)


def posed(which):
    return checks.print_pose(piece(which), corner.PRINT_ROTATION_CORNER)


def at(seam, out, along, z):
    """A point `out` mm from the centre across a seam's wall and `along` mm past the seam."""
    _, _, o, a = SEAMS[seam]
    return (o[0] * out + a[0] * along, o[1] * out + a[1] * along, z)


@pytest.mark.parametrize("which", PIECES)
def test_single_solid_and_clean_mesh(which):
    assert checks.mesh_faults(piece(which)) == []


@pytest.mark.parametrize("which", PIECES)
def test_z_extent(which):
    verts, _ = checks._mesh(piece(which))  # the mesh, because a bounding box of curved faces is loose
    assert verts[:, 2].min() == pytest.approx(-17.7)
    assert verts[:, 2].max() == pytest.approx(2.4)


@pytest.mark.parametrize("which", PIECES)
def test_footprint_fits_bed(which):
    assert checks.min_circle_diameter(posed(which)) <= P.bed_circle_d


@pytest.mark.parametrize("which", PIECES)
def test_two_panel_screw_holes_at_inserts(which):
    mine = layout.inserts_by_corner(P)[which]
    assert len(mine) == 2
    for x, y in mine:
        assert not checks.is_inside(piece(which), (x, y, 1.2))
        assert checks.is_inside(piece(which), (x - 4.0 * (1 if x > 0 else -1), y, 1.2))
        assert not checks.is_inside(piece(which), (x + P.panel_hole_d / 2 - 0.1, y, 1.2))


@pytest.mark.parametrize("which", PIECES)
def test_no_interference_with_panel_or_keepouts(which):
    others = [panel.panel_body(P)] + panel.header_keepouts(P) + panel.plug_keepouts(P)
    for other in others:
        assert checks.interference(piece(which), other) < 0.01


def test_every_connector_has_an_opening():
    for win in layout.windows(P).values():
        for which in PIECES:
            assert not checks.is_inside(piece(which), (win.cx, win.cy, 0.6))
            assert not checks.is_inside(piece(which), (win.x0 + 0.2, win.y0 + 0.2, 0.6))


@pytest.mark.parametrize("which", PIECES)
def test_no_front_lip(which):
    ih = P.inner_half - 0.05
    opening = cq.Workplane("XY").box(2 * ih, 2 * ih, 3.5, centered=(True, True, False)).translate((0, 0, -18.0))
    assert checks.interference(piece(which), opening) == 0.0


@pytest.mark.parametrize("seam", SEAMS)
def test_neighbours_do_not_interfere(seam):
    tongue, pocket, _, _ = SEAMS[seam]
    assert checks.interference(piece(tongue), piece(pocket)) < 0.01


def test_no_two_pieces_interfere():
    for a, b in (("TL", "BR"), ("TR", "BL")):
        assert checks.interference(piece(a), piece(b)) < 0.01


@pytest.mark.parametrize("seam", SEAMS)
def test_visible_seam_is_closed_and_mid_side(seam):
    tongue, pocket, _, _ = SEAMS[seam]
    for z in (-16.0, -8.0, 1.0):
        assert checks.is_inside(piece(tongue), at(seam, P.outer_half - 0.5, -0.02, z))
        assert checks.is_inside(piece(pocket), at(seam, P.outer_half - 0.5, 0.02, z))


@pytest.mark.parametrize("seam", SEAMS)
def test_seam_has_a_v_groove(seam):
    tongue, pocket, _, _ = SEAMS[seam]
    for which in (tongue, pocket):
        for along in (-0.1, 0.1):
            assert not checks.is_inside(piece(which), at(seam, P.outer_half - 0.05, along, -8.0))
            assert not checks.is_inside(piece(which), at(seam, R, along, P.z_rim + 0.05))


@pytest.mark.parametrize("seam", SEAMS)
def test_lap_overlaps_6mm(seam):
    tongue, pocket, _, _ = SEAMS[seam]
    inner_half_x = P.inner_half + P.lap_half / 2
    for along in (3.0, P.lap_len - 0.1):
        assert checks.is_inside(piece(tongue), at(seam, inner_half_x, along, -5.0))
        assert not checks.is_inside(piece(pocket), at(seam, inner_half_x, along, -5.0))
    for which in (tongue, pocket):  # clearance beyond the tongue's tip
        assert not checks.is_inside(piece(which), at(seam, inner_half_x, P.lap_len + 0.2, -5.0))
    # the outer half of the wall carries on over the tongue
    assert checks.is_inside(piece(pocket), at(seam, P.outer_half - 0.8, 3.0, -5.0))
    # clearance between the tongue and the outer half
    gap = P.inner_half + P.lap_half + P.clearance / 2
    assert not checks.is_inside(piece(tongue), at(seam, gap, 3.0, -5.0))
    assert not checks.is_inside(piece(pocket), at(seam, gap, 3.0, -5.0))


@pytest.mark.parametrize("seam", SEAMS)
def test_front_of_wall_is_a_plain_butt_joint(seam):
    tongue, pocket, _, _ = SEAMS[seam]
    z = P.z_rim + P.lap_front_solid / 2
    assert checks.is_inside(piece(pocket), at(seam, P.inner_half + 0.8, 3.0, z))
    assert not checks.is_inside(piece(tongue), at(seam, P.inner_half + 0.8, 3.0, z))


def test_tongue_pieces_drop_in_from_behind():
    # each seam's pocket is open at the back, and no piece has both a tongue and a pocket,
    # so the two pocket pieces go on first and the two tongue pieces drop in after
    assert {t for t, _, _, _ in SEAMS.values()} == {"BL", "TR"}
    for seam, (tongue, pocket, _, _) in SEAMS.items():
        assert not checks.is_inside(piece(pocket), at(seam, P.inner_half + 0.8, 3.0, P.back_plate - 0.2))


def test_tab_carries_the_insert_beside_a_seam():
    for tab in layout.tabs(P):
        probe = (tab.rect.cx + 5.0, tab.rect.cy, 1.2)
        assert checks.is_inside(piece(tab.owner), probe)
        assert not checks.is_inside(piece(tab.neighbour), probe)
        edge = (tab.rect.x0 - P.clearance / 2, tab.rect.cy, 1.2)
        assert not checks.is_inside(piece(tab.owner), edge) and not checks.is_inside(piece(tab.neighbour), edge)


@pytest.mark.parametrize("which", PIECES)
def test_print_pose_has_no_overhang_faults(which):
    assert checks.overhang_faults(posed(which), P.max_overhang_deg, P.max_bridge) == []


@pytest.mark.parametrize("which", PIECES)
def test_bed_chamfer_ok(which):
    assert checks.bed_chamfer_ok(posed(which))


def test_every_screw_has_a_boss_in_its_own_piece():
    spots = list(layout.cover_screws(P).values()) + layout.foot_screws(P) + layout.tray_screws(P)
    assert len(spots) >= 8
    for x, y in spots:
        which = layout.quadrant_of(x, y)
        z = -P.inside_boss_h / 2
        assert checks.is_inside(piece(which), (x + 2.5, y, z))
        assert checks.is_inside(piece(which), (x, y + 2.5, z))
        for zz in (z, P.back_plate / 2):
            assert not checks.is_inside(piece(which), (x, y, zz))  # the pilot hole
        assert not checks.is_inside(piece(which), (x + P.boss_d / 2 + 0.3, y, z))


def test_cover_screws_tie_all_four_pieces():
    assert {layout.quadrant_of(x, y) for x, y in layout.cover_screws(P).values()} == set(PIECES)


def test_vents_are_cut_through():
    slots = layout.vents(P)
    for s in slots[:: max(len(slots) // 8, 1)]:
        which = layout.quadrant_of(s.cx, s.cy)
        assert not checks.is_inside(piece(which), (s.cx, s.cy, 1.2))


def test_screw_holes_on_the_bed_face_are_flared():
    from conftest import hole_is_flared_at_bed

    for which in corner.PIECES:
        piece = corner.corner_piece(P, which)
        for x, y in layout.inserts_by_corner(P)[which]:
            assert hole_is_flared_at_bed(piece, x, y, P.panel_hole_d / 2, P.back_plate, -1)
        mine = [q for q in layout.boss_points(P) if layout.quadrant_of(*q) == which]
        assert mine
        for x, y in mine:
            assert hole_is_flared_at_bed(piece, x, y, P.pilot_d / 2, P.back_plate, -1)


def _flared_beside(x, y, dx, dy):
    piece = corner.corner_piece(P, layout.quadrant_of(x + dx, y + dy))
    z = P.back_plate
    return checks.is_inside(piece, (x + dx, y + dy, z - 0.6)) and not checks.is_inside(piece, (x + dx, y + dy, z - 0.1))


def test_connector_openings_and_vents_are_flared_on_the_bed_face():
    # so wherever one of them meets the edge of a piece, that edge is chamfered like the rest
    for w in layout.windows(P).values():
        sides = [(w.x1 + 0.2, w.cy), (w.x0 - 0.2, w.cy), (w.cx, w.y1 + 0.2), (w.cx, w.y0 - 0.2)]
        assert sum(_flared_beside(x, y, 0, 0) for x, y in sides) >= 2
    slots = layout.vents(P)
    assert slots
    for s in slots:
        assert _flared_beside(s.cx, s.cy, P.vent_w / 2 + 0.2, 0) and _flared_beside(s.cx, s.cy, -P.vent_w / 2 - 0.2, 0)
