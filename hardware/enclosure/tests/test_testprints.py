import math

import pytest

from enclosure import checks, corner, layout, panel, testprints
from enclosure.params import Params

P = Params()


def posed(solid):
    return checks.print_pose(solid, testprints.PRINT_ROTATION_TESTPRINT)


@pytest.mark.parametrize("which", testprints.TEMPLATES)
def test_template_holes_match_inserts(which):
    t = testprints.corner_template(P, which)
    z = P.template_t / 2
    for x, y in layout.inserts_by_corner(P)[which]:
        assert not checks.is_inside(t, (x, y, z))
        assert checks.is_inside(t, (x + P.clear_hole_d / 2 + 1.0, y, z))


def test_templates_also_fit_the_opposite_corners():
    # the insert pattern repeats when the panel is turned half a turn, so two templates cover four corners
    for which, opposite in (("TL", "BR"), ("TR", "BL")):
        mine = layout.inserts_by_corner(P)[which]
        for x, y in layout.inserts_by_corner(P)[opposite]:
            assert min(math.hypot(-x - mx, -y - my) for mx, my in mine) <= 2.5


@pytest.mark.parametrize("which", testprints.TEMPLATES)
def test_template_hooks_over_the_panel_corner(which):
    t = testprints.corner_template(P, which)
    sx = -1 if which[1] == "L" else 1
    assert checks.is_inside(t, (sx * (P.inner_half + P.template_lip / 2), 50.0, -2.0))
    assert checks.is_inside(t, (sx * 50.0, P.inner_half + P.template_lip / 2, -2.0))
    for other in [panel.panel_body(P)] + panel.header_keepouts(P):
        assert checks.interference(t, other) < 0.01


@pytest.mark.parametrize("which", testprints.TEMPLATES)
def test_template_fits_bed_and_prints_flat(which):
    t = testprints.corner_template(P, which)
    assert checks.mesh_faults(t) == []
    assert checks.min_circle_diameter(posed(t)) <= P.bed_circle_d
    assert checks.overhang_faults(posed(t), P.max_overhang_deg, P.max_bridge) == []
    assert checks.bed_chamfer_ok(posed(t))


def test_templates_are_marked_differently():
    a, b = (testprints.corner_template(P, w) for w in testprints.TEMPLATES)
    marks = [len(testprints.template_marks(P, w)) for w in testprints.TEMPLATES]
    assert marks == [1, 2]
    for which, t in zip(testprints.TEMPLATES, (a, b)):
        for x, y in testprints.template_marks(P, which):
            assert not checks.is_inside(t, (x, y, P.template_t / 2))


def test_coupon_halves_join_like_real_seam():
    a, b = testprints.fit_coupon(P)
    assert checks.interference(a, b) < 0.01
    x = -(P.outer_half - 0.5)
    assert checks.is_inside(a, (x, 0.02, -8.0)) and checks.is_inside(b, (x, -0.02, -8.0))
    # the real half-lap: the tongue of one inside the other
    lap_x = -(P.inner_half + P.lap_half / 2)
    assert checks.is_inside(b, (lap_x, 3.0, -5.0)) and not checks.is_inside(a, (lap_x, 3.0, -5.0))


def test_coupon_matches_the_real_pieces_at_the_join():
    a, b = testprints.fit_coupon(P)
    near = checks.shape_of(corner.corner_piece(P, "TL")).intersect(
        checks.shape_of(panel._box(layout.Rect(-101.0, 0.5, -90.0, 20.0), -30.0, 10.0))
    )
    mine = checks.shape_of(a).intersect(checks.shape_of(panel._box(layout.Rect(-101.0, 0.5, -90.0, 20.0), -30.0, 10.0)))
    assert mine.Volume() == pytest.approx(near.Volume(), rel=1e-4)


def test_coupon_has_boss_hole_and_usb_opening():
    a, b = testprints.fit_coupon(P)
    bx, by = testprints.coupon_boss(P)
    z = -P.inside_boss_h / 2
    assert checks.is_inside(a, (bx + 2.5, by, z)) and not checks.is_inside(a, (bx, by, z))
    hx, hy = [q for q in layout.inserts_by_corner(P)["TL"] if abs(q[1]) < P.tab_trigger][0]
    assert not checks.is_inside(a, (hx, hy, 1.2)) and checks.is_inside(a, (hx + 4.0, hy, 1.2))
    stub = testprints.coupon_usb_stub(P)  # a Rect on the plate's inside face
    w = P.usb_opening[0]
    top = -testprints.coupon_stub_height(P)
    assert checks.is_inside(b, (stub.cx, stub.y0 + 1.0, top + 1.0))  # a post beside the opening
    assert not checks.is_inside(b, (stub.cx, stub.cy, top + 1.0))  # the opening
    assert not checks.is_inside(b, (stub.cx, stub.cy + w / 2 - 0.2, top + 1.0))
    assert checks.is_inside(b, (stub.cx, stub.cy, -1.0))  # closed at the bottom of the opening


def test_coupon_fits_bed_no_overhang():
    for part in testprints.fit_coupon(P):
        assert checks.mesh_faults(part) == []
        assert checks.min_circle_diameter(posed(part)) <= P.bed_circle_d
        assert checks.overhang_faults(posed(part), P.max_overhang_deg, P.max_bridge) == []
        assert checks.bed_chamfer_ok(posed(part))
