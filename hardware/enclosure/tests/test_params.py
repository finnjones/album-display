import dataclasses

import pytest

from enclosure.params import Params


def test_defaults_validate():
    Params().validate()


def test_eight_inserts():
    assert len(Params().inserts_photo) == 8


def test_thin_wall_rejected():
    with pytest.raises(ValueError, match="frame_wall"):
        dataclasses.replace(Params(), frame_wall=1.0).validate()


def test_thin_lap_rejected():
    # 2.6 mm wall leaves (2.6 - 0.4) / 2 = 1.1 mm per half of the half-lap
    with pytest.raises(ValueError, match="frame_wall"):
        dataclasses.replace(Params(), frame_wall=2.6).validate()


def test_bad_down_edge_rejected():
    with pytest.raises(ValueError, match="down_edge"):
        dataclasses.replace(Params(), down_edge="up").validate()


def test_bad_input_header_rejected():
    with pytest.raises(ValueError, match="input_header"):
        dataclasses.replace(Params(), input_header="C").validate()


def test_outer_size_is_200():
    assert Params().outer_size == pytest.approx(200.0)


def test_spec_values():
    p = Params()
    assert (p.panel_size, p.panel_thickness) == (192.0, 14.7)
    assert (p.frame_wall, p.clearance, p.recess, p.back_plate) == (3.6, 0.4, 3.0, 2.4)
    assert (p.corner_radius, p.lap_len, p.seam_chamfer) == (5.0, 6.0, 0.3)
    assert (p.panel_hole_d, p.pilot_d, p.boss_d) == (4.4, 2.7, 7.0)
    assert (p.cover_h, p.lean_deg, p.keyhole_wall) == (28.0, 8.0, 4.0)
    assert (p.usb_plug_len, p.usb_min_height) == (35.0, 45.0)
    assert (p.bed_circle_d, p.max_bridge, p.max_overhang_deg, p.min_wall) == (160.0, 10.0, 45.0, 1.2)


def test_z_levels():
    p = Params()
    assert p.z_face == pytest.approx(-14.7)
    assert p.z_rim == pytest.approx(-17.7)
