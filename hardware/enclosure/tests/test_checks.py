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
