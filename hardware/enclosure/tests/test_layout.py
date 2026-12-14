import dataclasses
import math

import pytest

from enclosure import layout
from enclosure.params import DOWN_EDGES, Params

P = Params()


def test_to_unit_all_four_edges():
    corner = (0.0, 0.0)  # top-left of the photo
    expect = {"bottom": (-96, 96), "left": (-96, -96), "top": (96, -96), "right": (96, 96)}
    for edge, xy in expect.items():
        p = dataclasses.replace(P, down_edge=edge)
        assert layout.to_unit(p, *corner) == pytest.approx(xy)


def test_to_unit_keeps_handedness():
    # going right then down in the photo must stay a clockwise turn seen from the back
    for edge in DOWN_EDGES:
        p = dataclasses.replace(P, down_edge=edge)
        o = layout.to_unit(p, 96, 96)
        a = layout.to_unit(p, 106, 96)
        b = layout.to_unit(p, 96, 106)
        cross = (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
        assert cross == pytest.approx(-100.0)


def test_insert_pattern_is_180_symmetric():
    pts = layout.inserts(P)
    for x, y in pts:
        assert any(math.hypot(x + ox, y + oy) < 2.5 for ox, oy in pts)


@pytest.mark.parametrize("edge", DOWN_EDGES)
def test_two_inserts_per_corner(edge):
    by_corner = layout.inserts_by_corner(dataclasses.replace(P, down_edge=edge))
    assert {k: len(v) for k, v in by_corner.items()} == {"TL": 2, "TR": 2, "BL": 2, "BR": 2}


def test_default_corner_assignment():
    by_corner = layout.inserts_by_corner(P)
    bl = sorted(by_corner["BL"])
    assert bl[0] == pytest.approx((-85.0, -73.0))
    assert bl[1] == pytest.approx((-12.0, -85.0))
    on_seam = [(x, y) for x, y in layout.inserts(P) if min(abs(x), abs(y)) < 3.0]
    assert sorted(on_seam) == [pytest.approx((-85.0, 0.0)), pytest.approx((85.0, 0.0))]


def test_inserts_follow_the_makers_drawing():
    # rows of three 85 mm from the centre line and 73 mm apart; one on each other side, 12 mm off centre
    assert sorted(layout.inserts(P)) == [
        pytest.approx(q)
        for q in [(-85, -73), (-85, 0), (-85, 73), (-12, -85), (12, 85), (85, -73), (85, 0), (85, 73)]
    ]


def test_an_insert_exactly_on_a_join_goes_to_one_piece_so_each_piece_has_two():
    assert layout.quadrant_of(-85.0, 0.0) == "TL" and layout.quadrant_of(85.0, 0.0) == "BR"
    assert layout.quadrant_of(0.0, -85.0) == "BL" and layout.quadrant_of(0.0, 85.0) == "TR"


def test_a_tab_reaches_past_its_screw_far_enough_to_seat_the_washer():
    tabs = layout.tabs(P)
    assert tabs
    for t in tabs:
        x, y = [q for q in layout.inserts_by_corner(P)[t.owner] if abs(q[1]) < P.tab_trigger][0]
        far_end = t.rect.y0 if t.owner[0] == "T" else t.rect.y1
        assert t.rect.x0 < x < t.rect.x1
        assert abs(far_end - y) >= P.screw_head_d / 2.0 + 1.0


def test_headers_default():
    assert layout.input_header(P).contains_point(-52, -36)
    assert layout.output_header(P).contains_point(57, -36)
    assert layout.power_header(P).contains_point(27, 26)


def test_input_header_b_swaps():
    p = dataclasses.replace(P, input_header="B")
    assert layout.input_header(p).contains_point(57, -36)
    assert layout.output_header(p).contains_point(-52, -36)


def test_cover_encloses_input_and_power_headers():
    inner = layout.cover_rect(P).grown(-P.cover_wall)
    assert inner.contains(layout.input_header(P).grown(P.header_margin))
    assert inner.contains(layout.power_header(P).grown(P.header_margin))


def test_cover_holds_tray_and_boards():
    inner = layout.cover_rect(P).grown(-P.cover_wall)
    tray = layout.tray_rect(P)
    assert inner.contains(tray)
    assert tray.contains(layout.esp32_rect(P))
    assert tray.contains(layout.power_board_rect(P))
    assert not layout.esp32_rect(P).overlaps(layout.power_board_rect(P))


def test_tray_does_not_cover_header_openings():
    for part in layout.tray_rects(P):
        assert not part.overlaps(layout.input_header(P).grown(P.header_margin))
        assert not part.overlaps(layout.power_header(P).grown(P.header_margin))


def test_tray_is_one_connected_piece():
    a, b = layout.tray_rects(P)
    shared_x = min(a.x1, b.x1) - max(a.x0, b.x0)
    shared_y = min(a.y1, b.y1) - max(a.y0, b.y0)
    assert max(shared_x, shared_y) >= 10.0 and min(shared_x, shared_y) >= -1e-6


def test_cover_fits_bed():
    assert layout.rounded_rect_circle(layout.cover_rect(P), P.cover_radius) <= P.bed_circle_d


def test_cover_centre_is_left_right_centred_within_8mm():
    assert abs(layout.cover_rect(P).cx) <= 8.0


def test_cover_screws_one_per_corner():
    screws = layout.cover_screws(P)
    assert set(screws) == {"TL", "TR", "BL", "BR"}
    for name, (x, y) in screws.items():
        assert layout.quadrant_of(x, y) == name


def test_inside_boss_positions_are_over_open_areas_and_clear():
    spots = list(layout.cover_screws(P).values()) + layout.foot_screws(P) + layout.tray_screws(P)
    keep = [layout.input_header(P), layout.output_header(P), layout.power_header(P)]
    for x, y in spots:
        assert any(a.grown(-P.boss_d / 2).contains_point(x, y) for a in layout.open_areas(P)), (x, y)
        assert not any(k.grown(P.boss_d / 2).contains_point(x, y) for k in keep), (x, y)
        assert min(abs(x), abs(y)) >= P.boss_d / 2 + 1.0, (x, y)  # not on a seam
        for ix, iy in layout.inserts(P):
            assert math.hypot(x - ix, y - iy) >= 8.0


def test_usb_port_at_least_45_above_shelf():
    x, y, z = layout.usb_port(P)
    assert y - (-P.outer_half) >= P.usb_min_height
    assert y == pytest.approx(layout.cover_rect(P).y0)
    assert layout.power_board_rect(P).x0 < x < layout.power_board_rect(P).x1


def test_keyholes_clear_of_esp32_and_wells():
    holes = layout.keyholes(P)
    assert len(holes) == 2
    assert holes[1][0] - holes[0][0] == pytest.approx(P.keyhole_spacing)
    inner = layout.cover_rect(P).grown(-P.cover_wall)
    for x, y in holes:
        patch = layout.Rect(x - P.keyhole_patch / 2, y - P.keyhole_slot_len - P.keyhole_patch / 2,
                            x + P.keyhole_patch / 2, y + P.keyhole_patch / 2)
        assert inner.contains(patch)
        assert not patch.overlaps(layout.esp32_rect(P))
        assert y > layout.cover_rect(P).cy  # upper half, so the unit hangs upright


def test_input_header_b_still_enclosed():
    p = dataclasses.replace(P, input_header="B")
    inner = layout.cover_rect(p).grown(-p.cover_wall)
    assert inner.contains(layout.input_header(p).grown(p.header_margin))
    assert inner.contains(layout.power_header(p).grown(p.header_margin))


def test_two_feet_two_screws_each_in_the_bottom_corners():
    pts = layout.foot_screws(P)
    assert [layout.quadrant_of(*q) for q in pts] == ["BL", "BL", "BR", "BR"]
    flanges = layout.foot_flanges(P)
    assert len(flanges) == 2
    for q in pts:
        assert any(f.grown(-5.0).contains_point(*q) for f in flanges)
    # the cable drops between the feet
    usb_x = layout.usb_port(P)[0]
    assert flanges[0].x1 + 3.0 <= usb_x - P.usb_opening[0] / 2
    assert flanges[1].x0 - 3.0 >= usb_x + P.usb_opening[0] / 2


def test_feet_too_close_for_the_cable_names_the_parameter():
    with pytest.raises(ValueError, match="foot_spacing"):
        layout.foot_screws(dataclasses.replace(P, foot_spacing=50.0))


def test_oversized_board_names_parameter():
    p = dataclasses.replace(P, esp32_size=(150.0, 120.0, 23.0))
    with pytest.raises(ValueError, match="esp32_size"):
        layout.cover_rect(p)


def test_cover_wall_never_lands_on_a_header():
    for name in ("A", "B"):
        p = dataclasses.replace(P, input_header=name)
        cover = layout.cover_rect(p)
        inner = cover.grown(-p.cover_wall)
        for win in layout.windows(p).values():
            assert inner.contains(win) or not cover.overlaps(win)


def test_wells_clear_of_tray_and_plugs():
    solid = layout.tray_rects(P) + layout.tray_lugs(P)
    for x, y in layout.cover_screws(P).values():
        assert not any(r.grown(P.well_wall_r).contains_point(x, y) for r in solid)
        assert not any(w.grown(P.well_wall_r).contains_point(x, y) for w in layout.windows(P).values())


def test_tray_screws_spread():
    pts = layout.tray_screws(P)
    assert len(pts) >= 2
    assert max(math.hypot(a[0] - b[0], a[1] - b[1]) for a in pts for b in pts) >= 40.0


def test_cover_screws_mirror_left_to_right():
    # the wells show on the back, so they should look deliberate
    s, cx = layout.cover_screws(P), layout.cover_rect(P).cx
    for a, b in (("TL", "TR"), ("BL", "BR")):
        assert s[a][0] - cx == pytest.approx(-(s[b][0] - cx), abs=0.01)
        assert s[a][1] == pytest.approx(s[b][1], abs=0.01)


def test_vents_are_clear_of_everything_and_mirrored():
    slots = layout.vents(P)
    assert len(slots) >= 20
    cover = layout.cover_rect(P)
    keys = {(round(s.cx, 2), round(s.cy, 2)) for s in slots}
    for s in slots:
        assert (s.w, s.h) == pytest.approx((P.vent_w, P.vent_len))
        assert any(a.contains(s) for a in layout.open_areas(P))
        assert not s.grown(2.0).overlaps(cover)
        assert min(abs(s.x0), abs(s.x1)) >= P.vent_keep - 1e-6 and min(abs(s.y0), abs(s.y1)) >= P.vent_keep - 1e-6
        for ix, iy in layout.inserts(P):
            assert not s.grown(P.vent_keep).contains_point(ix, iy)
        assert (round(-s.cx, 2), round(s.cy, 2)) in keys


def test_tabs_for_inserts_beside_a_seam():
    tabs = layout.tabs(P)
    assert {(t.owner, t.neighbour) for t in tabs} == {("TL", "BL"), ("BR", "TR")}
    for t in tabs:
        assert t.rect.h == pytest.approx(P.tab_reach) and t.rect.w <= P.tab_width + 1e-6
        assert t.notch.contains(t.rect)


def test_foot_over_a_panel_screw_names_the_parameter():
    # with this edge down, one of the panel's inserts sits where a foot would screw on
    with pytest.raises(ValueError, match="foot_spacing"):
        layout.foot_screws(dataclasses.replace(P, down_edge="bottom", input_header="A"))


def test_feet_clear_the_panel_screw_heads_by_default():
    for f in layout.foot_flanges(P):
        for x, y in layout.inserts(P):
            assert not f.grown(P.screw_head_d / 2).contains_point(x, y)


def vent_runs(p):
    rows = {}
    for s in layout.vents(p):
        rows.setdefault(round(s.cy, 3), []).append(s.cx)
    runs = []
    for y, xs in rows.items():
        xs.sort()
        run = [xs[0]]
        for x in xs[1:]:
            if x - run[-1] > p.vent_pitch + 1e-6:
                runs.append((y, run))
                run = []
            run.append(x)
        runs.append((y, run))
    return runs


def test_vents_come_in_rows_not_lone_slots():
    # a slot or two on its own looks like a mistake on the back of a product
    runs = vent_runs(P)
    assert runs
    assert min(len(run) for _, run in runs) >= 3


def test_vents_still_mirror_left_to_right():
    slots = {(round(s.cx, 3), round(s.cy, 3)) for s in layout.vents(P)}
    assert all((-x, y) in slots for x, y in slots)
    assert len(slots) >= 30


@pytest.mark.parametrize(
    "change, name",
    [
        ({"well_d": 30.0}, "well_d"),
        ({"keyhole_spacing": 150.0}, "keyhole_spacing"),
        ({"keyhole_patch": 70.0}, "keyhole_patch"),
    ],
)
def test_cover_details_that_cannot_fit_name_their_own_parameter(change, name):
    with pytest.raises(ValueError, match=name):
        layout.cover_rect(dataclasses.replace(P, **change))
