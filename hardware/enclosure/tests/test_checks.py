import cadquery as cq
import pytest

from enclosure import checks


def box(x, y, z):
    return cq.Workplane("XY").box(x, y, z, centered=(True, True, False))


def t_shape(arm):
    """A 10 x 10 x 20 post with a 3 mm thick arm sticking out sideways at the top."""
    post = box(10, 10, 20)
    arm_ = cq.Workplane("XY").box(arm, 10, 3, centered=(False, True, False)).translate((5, 0, 17))
    return post.union(arm_)


def lintel(gap):
    """Two posts `gap` apart with a 3 mm beam across their tops."""
    a = box(10, 10, 20).translate((-(gap / 2 + 5), 0, 0))
    b = box(10, 10, 20).translate((gap / 2 + 5, 0, 0))
    beam = cq.Workplane("XY").box(gap + 20, 10, 3, centered=(True, True, False)).translate((0, 0, 17))
    return a.union(b).union(beam)


def test_circle_of_100_square():
    assert checks.min_circle_diameter(box(100, 100, 5)) == pytest.approx(141.42, abs=0.1)


def test_circle_of_disc():
    disc = cq.Workplane("XY").circle(40).extrude(3)
    assert checks.min_circle_diameter(disc) == pytest.approx(80.0, abs=0.1)


def test_interference_overlap():
    a = box(10, 10, 10)
    b = box(10, 10, 10).translate((5, 0, 0))
    assert checks.interference(a, b) == pytest.approx(500, abs=1)


def test_interference_touching_is_zero():
    a = box(10, 10, 10)
    b = box(10, 10, 10).translate((10, 0, 0))
    assert checks.interference(a, b) < 0.01


def test_interference_apart_is_zero():
    assert checks.interference(box(10, 10, 10), box(10, 10, 10).translate((50, 0, 0))) == 0.0


def test_overhang_flags_t_shape():
    assert len(checks.overhang_faults(t_shape(30), 45, 10)) == 1


def test_overhang_allows_8mm_bridge():
    assert checks.overhang_faults(lintel(8), 45, 10) == []


def test_overhang_flags_20mm_bridge():
    assert len(checks.overhang_faults(lintel(20), 45, 10)) == 1


def test_overhang_allows_45_chamfer():
    widening = box(20, 20, 10).faces("<Z").chamfer(4)
    assert checks.overhang_faults(widening, 45, 10) == []


def test_overhang_flags_30_degree_slope():
    # a wedge whose underside is only 30 degrees above horizontal
    wedge = (
        cq.Workplane("XZ")
        .polyline([(0, 0), (5, 0), (25, 11.55), (25, 14), (0, 14)])
        .close()
        .extrude(10)
    )
    assert len(checks.overhang_faults(wedge, 45, 10)) == 1


def test_overhang_plain_box_clean():
    assert checks.overhang_faults(box(20, 20, 10), 45, 10) == []


def test_bed_chamfer_detects_square_edge():
    assert checks.bed_chamfer_ok(box(20, 20, 5)) is False
    assert checks.bed_chamfer_ok(box(20, 20, 5).faces("<Z").chamfer(0.4)) is True


def test_mesh_faults_clean_box():
    assert checks.mesh_faults(box(10, 10, 10)) == []


def test_mesh_faults_two_bodies():
    two = box(10, 10, 10).val().fuse(box(10, 10, 10).translate((30, 0, 0)).val())
    assert any("solid" in f for f in checks.mesh_faults(two))


def test_print_pose_flips_and_rests_on_bed():
    # a post with a wide cap at the top, modelled upside down from how it prints
    part = box(20, 20, 3).translate((5, 5, 10)).union(box(6, 6, 10).translate((5, 5, 0)))
    posed = checks.print_pose(part, ((1, 0, 0), 180))
    bb = posed.BoundingBox()
    assert bb.zmin == pytest.approx(0.0, abs=1e-6)
    assert bb.zlen == pytest.approx(13.0)
    assert checks.is_inside(posed, (5, -5, 1.5))  # the cap is now on the bed
    assert checks.overhang_faults(posed, 45, 10) == []


def ring_groove(width):
    """A plate with a groove ring cut into its underside, like an engraved outline on the bed face."""
    plate = box(60, 40, 3)
    outer = cq.Workplane("XY").rect(40 + width, 20 + width).extrude(0.4)
    inner = cq.Workplane("XY").rect(40 - width, 20 - width).extrude(0.4)
    return plate.cut(outer.cut(inner))


def test_overhang_allows_narrow_groove_ring():
    assert checks.overhang_faults(ring_groove(0.8), 45, 10) == []


def test_overhang_flags_wide_groove_ring():
    assert len(checks.overhang_faults(ring_groove(14.0), 45, 10)) == 1


def test_overhang_flags_round_ceiling():
    # an 18 mm round pocket in the underside: no straight bridge spans it
    part = box(40, 40, 5).cut(cq.Workplane("XY").circle(9).extrude(2))
    assert len(checks.overhang_faults(part, 45, 10)) == 1


def test_bed_chamfer_ok_with_an_engraved_outline_on_the_bed_face():
    # the engraving splits the first layer into an outer part and an island; only the outer outline counts
    plate = box(60, 40, 3).faces("<Z").chamfer(0.4)
    outer = cq.Workplane("XY").rect(40.8, 20.8).extrude(0.4)
    inner = cq.Workplane("XY").rect(39.2, 19.2).extrude(0.4)
    assert checks.bed_chamfer_ok(plate.cut(outer.cut(inner))) is True


def test_overhang_allows_45_degree_cone():
    # a countersink seen from below: curved, so its facets wobble a little either side of 45 degrees
    part = box(20, 20, 6).cut(cq.Workplane("XY").add(cq.Solid.makeCone(5.0, 1.0, 4.0)))
    assert checks.overhang_faults(part, 45, 10) == []


def test_overhang_limit_is_measured_from_vertical():
    wedge = (
        cq.Workplane("XZ")
        .polyline([(0, 0), (5, 0), (25, 11.55), (25, 14), (0, 14)])
        .close()
        .extrude(10)
    )  # underside leans 60 degrees from vertical
    assert len(checks.overhang_faults(wedge, 55, 10)) == 1
    assert checks.overhang_faults(wedge, 65, 10) == []


def test_overhang_ignores_bed_chamfer_under_a_leaning_wall():
    # walls leaning out 8 degrees: the little chamfer where they meet the bed is steeper than 45,
    # but it is only the first two layers
    part = (
        cq.Workplane("XZ").polyline([(0, 0), (20, 0), (22.8, 20), (-2.8, 20)]).close().extrude(15)
        .faces("<Z").chamfer(0.4)
    )
    assert checks.overhang_faults(part, 45, 10) == []


def test_overhang_allows_small_hole_through_a_leaning_wall():
    # a screw hole printed on its side, through a plate that leans 8 degrees: its roof is a 3.4 mm bridge
    plate = box(30, 3, 30).cut(cq.Workplane("XZ").center(0, 15).circle(1.7).extrude(-10, both=True))
    leaning = plate.rotate((0, 0, 0), (1, 0, 0), 8)
    assert checks.overhang_faults(checks.print_pose(leaning, None), 45, 10) == []


def curved_and_chamfered():
    # curved walls make the kernel's bounding box loose once the part has been meshed
    return cq.Workplane("XY").circle(70).extrude(10).faces("<Z").chamfer(0.4)


def test_bed_chamfer_result_does_not_change_once_the_part_is_meshed():
    part = checks.print_pose(curved_and_chamfered(), None)
    assert checks.bed_chamfer_ok(part)
    checks.min_circle_diameter(part)  # meshes it
    assert part.BoundingBox().zmin < -0.05  # the kernel's own box is now this far out
    assert checks.bed_chamfer_ok(part)


def test_print_pose_rests_exactly_on_the_bed_even_after_meshing():
    part = curved_and_chamfered().translate((0, 0, 7.0))
    checks.min_circle_diameter(part)  # meshes it
    pose = checks.print_pose(part, ((1, 0, 0), 180))
    low, high = checks.z_range(pose)
    assert low == pytest.approx(0.0, abs=1e-6)
    assert high == pytest.approx(10.0, abs=1e-6)


def test_bed_chamfer_must_go_all_the_way_round():
    # two of the four bed edges chamfered generously: the average looks fine, two edges have none
    part = box(50, 50, 10).faces("<Z").edges("|X").chamfer(0.8)
    assert not checks.bed_chamfer_ok(part)


def test_bed_chamfer_tolerates_a_tiny_notch_in_the_outline():
    # a 0.6 mm V groove down one side (like the ones at the frame's joins) is not a missing chamfer
    part = box(50, 50, 10).faces("<Z").chamfer(0.4)
    groove = cq.Workplane("XY").polyline([(24.4, -0.6), (25.5, -0.6), (25.5, 0.6)]).close().extrude(12).translate((0, 0, -1))
    assert checks.bed_chamfer_ok(part.cut(groove))


def test_bed_chamfer_ok_under_a_wall_that_leans_inward():
    part = (
        cq.Workplane("XZ").polyline([(-2.8, 0), (22.8, 0), (20, 20), (0, 20)]).close().extrude(15)
        .faces("<Z").chamfer(0.4)
    )
    assert checks.bed_chamfer_ok(part)


def test_thin_walls_finds_a_thin_plate():
    faults = checks.thin_walls(box(20, 20, 0.8), 1.2)
    assert len(faults) == 1 and "0.8 mm" in faults[0]


def test_thin_walls_passes_a_plate_at_the_limit_and_a_chamfered_block():
    assert checks.thin_walls(box(20, 20, 1.2), 1.2) == []
    # the thin wedge of material behind a chamfer or a sharp edge is not a wall
    assert checks.thin_walls(box(20, 20, 10).edges().chamfer(1.0), 1.2) == []
    wedge = cq.Workplane("XZ").polyline([(0, 0), (20, 0), (0, 10)]).close().extrude(10)
    assert checks.thin_walls(wedge, 1.2) == []


def test_thin_walls_finds_a_thin_rib_on_a_thick_base():
    part = box(30, 30, 3).union(box(1.0, 20, 8).translate((0, 0, 3)))
    faults = checks.thin_walls(part, 1.2)
    assert len(faults) == 1 and "1.0 mm" in faults[0]


def test_thin_walls_on_a_curved_wall():
    def tube(wall):
        return cq.Workplane("XY").circle(10).circle(10 - wall).extrude(10)

    assert checks.thin_walls(tube(1.0), 1.2) != []
    assert checks.thin_walls(tube(1.5), 1.2) == []


def test_thin_walls_finds_thin_skin_left_by_a_blind_pocket():
    part = box(30, 30, 3).cut(box(10, 10, 5).translate((0, 0, 0.6)))
    faults = checks.thin_walls(part, 1.2)
    assert len(faults) == 1 and "0.6 mm" in faults[0]
