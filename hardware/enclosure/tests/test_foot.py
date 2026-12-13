import cadquery as cq
import pytest

from enclosure import checks, corner, cover, foot, layout, panel
from enclosure.params import Params

P = Params()
SIDES = ("L", "R")


def piece(side):
    return foot.foot(P, side)


def posed(side="L"):
    return checks.print_pose(piece(side), foot.foot_print_rotation(P))


def test_lean_is_8_degrees():
    assert foot.lean_angle(P) == pytest.approx(8.0, abs=0.2)


def test_both_feet_are_the_same_print():
    a, b = (checks.shape_of(piece(s)) for s in SIDES)
    assert a.Volume() == pytest.approx(b.Volume(), rel=1e-6)
    assert b.Center().x - a.Center().x == pytest.approx(P.foot_spacing, abs=1e-3)


def test_foot_fits_bed_and_clean_mesh():
    assert checks.mesh_faults(piece("L")) == []
    assert checks.min_circle_diameter(posed()) <= P.bed_circle_d


def test_foot_print_pose_no_overhang_faults():
    assert checks.overhang_faults(posed(), P.max_overhang_deg, P.max_bridge) == []


def test_foot_bed_chamfer_ok():
    assert checks.bed_chamfer_ok(posed())


@pytest.mark.parametrize("side", SIDES)
def test_foot_clear_of_everything_printed(side):
    others = [corner.corner_piece(P, w) for w in corner.PIECES] + [cover.rear_cover(P)]
    for other in others:
        assert checks.interference(piece(side), other) < 0.01


@pytest.mark.parametrize("side", SIDES)
def test_cable_and_panel_screws_clear(side):
    for other in [panel.usb_plug_keepout(P)] + panel.panel_screw_keepouts(P):
        assert checks.interference(piece(side), other) < 0.01


@pytest.mark.parametrize("side", SIDES)
def test_foot_rests_on_the_shelf_without_sinking_in(side):
    assert checks.interference(piece(side), panel.shelf_plane(P)) < 0.01
    x = layout.foot_centres(P)[SIDES.index(side)]
    for z in (P.z_rim + P.foot_setback + 1.0, P.back_plate + P.foot_depth - 2.0):
        assert checks.is_inside(piece(side), (x, panel.shelf_y(P, z) + 0.3, z))


def test_frame_is_lifted_clear_of_the_shelf_and_sits_on_the_feet():
    shelf = panel.shelf_plane(P)
    for which in ("BL", "BR"):
        assert checks.interference(corner.corner_piece(P, which), shelf) < 0.01
    for side, x in zip(SIDES, layout.foot_centres(P)):
        assert checks.is_inside(piece(side), (x, -P.outer_half - 0.3, -5.0))  # under the frame
        assert checks.is_inside(piece(side), (x + 15.0, -P.outer_half + 10.0, P.back_plate + 1.0))  # up the back


def test_screw_holes_and_room_for_a_screwdriver():
    pts = layout.foot_screws(P)
    for (x, y), side in zip(pts, ("L", "L", "R", "R")):
        z = P.back_plate + P.foot_flange_t / 2
        assert not checks.is_inside(piece(side), (x, y, z))
        assert checks.is_inside(piece(side), (x, y + P.clear_hole_d / 2 + 1.0, z))
        driver = cq.Workplane("XY").circle(3.5).extrude(60.0).translate((x, y, P.back_plate + P.foot_flange_t))
        assert checks.interference(piece(side), driver) == 0.0


def test_centre_of_mass_sits_well_inside_the_feet():
    front, rear = foot.balance(P)
    assert front >= 10.0
    assert rear >= 10.0
