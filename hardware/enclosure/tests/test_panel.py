import itertools

import pytest

from enclosure import checks, layout, panel
from enclosure.params import Params

P = Params()


def bbox(obj):
    return checks.shape_of(obj).BoundingBox()


def test_panel_body_dimensions():
    bb = bbox(panel.panel_body(P))
    assert (bb.xlen, bb.ylen) == pytest.approx((192.0, 192.0))
    assert (bb.zmin, bb.zmax) == pytest.approx((-14.7, 0.0))


def test_header_keepouts_stand_proud():
    solids = panel.header_keepouts(P)
    assert len(solids) == 3
    for s in solids:
        assert bbox(s).zmax == pytest.approx(P.back_proud)


def test_plug_keepouts_heights():
    jumper, power = panel.plug_keepouts(P)
    assert bbox(jumper).zmax == pytest.approx(P.jumper_plug_h)
    assert bbox(power).zmax == pytest.approx(P.power_plug_h)
    r = layout.input_header(P)
    assert bbox(jumper).xmin <= r.x0 and bbox(jumper).xmax >= r.x1


def test_board_keepouts_sit_on_tray():
    for s in (panel.esp32_keepout(P), panel.power_board_keepout(P)):
        assert bbox(s).zmin == pytest.approx(P.back_plate + P.tray_t)
    assert bbox(panel.esp32_keepout(P)).zlen == pytest.approx(P.esp32_size[2])


def test_boards_fit_under_cover():
    top = P.back_plate + P.cover_h - P.cover_wall
    assert bbox(panel.esp32_keepout(P)).zmax <= top
    assert bbox(panel.power_board_keepout(P)).zmax <= top


def test_usb_plug_points_down_from_port():
    x, y, z = layout.usb_port(P)
    bb = bbox(panel.usb_plug_keepout(P))
    assert bb.ymax >= y - 0.01
    assert bb.ymin <= y - P.usb_plug_len
    assert bb.xmin < x < bb.xmax


def test_panel_screw_keepouts_one_per_insert():
    assert len(panel.panel_screw_keepouts(P)) == 8


def test_shelf_touches_rear_bottom_edge_only():
    shelf = panel.shelf_plane(P)
    # just above the frame's rear-bottom edge is free, just below is shelf
    assert not checks.is_inside(shelf, (0, -P.outer_half + 0.2, P.back_plate))
    assert checks.is_inside(shelf, (0, -P.outer_half - 0.2, P.back_plate))
    # the front edge of the frame's underside is lifted clear by the lean
    assert not checks.is_inside(shelf, (0, -P.outer_half - 0.2, P.z_rim + 15))
    # 40 mm behind the frame the shelf has risen about 40 * tan(8 deg) = 5.6 mm
    assert checks.is_inside(shelf, (0, -P.outer_half + 5.0, P.back_plate + 40))
    assert not checks.is_inside(shelf, (0, -P.outer_half + 6.2, P.back_plate + 40))


def test_keepouts_do_not_overlap_each_other():
    solids = (
        panel.plug_keepouts(P)
        + [panel.esp32_keepout(P), panel.power_board_keepout(P)]
        + panel.panel_screw_keepouts(P)
    )
    for a, b in itertools.combinations(solids, 2):
        assert checks.interference(a, b) < 0.01


def test_panel_back_is_hollow_over_open_areas():
    body = panel.panel_body(P)
    free = P.cavity_depth - P.component_allowance
    for area in layout.open_areas(P):
        assert not checks.is_inside(body, (area.cx, area.cy, -free + 0.5))
        assert checks.is_inside(body, (area.cx, area.cy, -free - 0.5))
    assert checks.is_inside(body, (0, 0, -1.0))  # the rib between the open areas is solid
