import cadquery as cq
import pytest

from enclosure import checks, corner, cover, layout, panel
from enclosure.params import Params

P = Params()
C = layout.cover_rect(P)
Z0 = P.back_plate
Z1 = P.back_plate + P.cover_h
COVER = cover.rear_cover(P) if hasattr(cover, "rear_cover") else None


def posed():
    return checks.print_pose(COVER, cover.PRINT_ROTATION_COVER)


def inward(x, y, d):
    """A point d mm from (x, y) towards the middle of the cover."""
    dx, dy = C.cx - x, C.cy - y
    n = (dx * dx + dy * dy) ** 0.5
    return (x + d * dx / n, y + d * dy / n)


def box_at(r, z0, z1):
    return cq.Workplane("XY").box(r.w, r.h, z1 - z0, centered=(False, False, False)).translate((r.x0, r.y0, z0))


def test_cover_clean_mesh_and_fits_bed():
    assert checks.mesh_faults(COVER) == []
    assert checks.min_circle_diameter(posed()) <= P.bed_circle_d


def test_cover_height_28():
    verts, _ = checks._mesh(COVER)
    assert verts[:, 2].min() == pytest.approx(Z0)
    assert verts[:, 2].max() == pytest.approx(Z0 + 28.0)


def test_cover_sits_on_cover_rect_with_2mm_walls():
    assert checks.is_inside(COVER, (C.x0 + 1.0, C.cy, Z0 + 0.5))
    assert not checks.is_inside(COVER, (C.x0 + P.cover_wall + 0.3, C.cy, Z0 + 3.0))
    assert checks.is_inside(COVER, (C.cx + 40.0, C.cy - 30.0, Z1 - 1.0))
    assert not checks.is_inside(COVER, (C.cx + 40.0, C.cy - 30.0, Z1 - P.cover_wall - 0.3))


def test_cover_clears_all_keepouts():
    others = panel.plug_keepouts(P) + panel.header_keepouts(P) + panel.panel_screw_keepouts(P)
    others += [panel.esp32_keepout(P), panel.power_board_keepout(P), panel.usb_plug_keepout(P)]
    for other in others:
        assert checks.interference(COVER, other) < 0.01


@pytest.mark.parametrize("which", corner.PIECES)
def test_cover_does_not_bite_corner_pieces(which):
    assert checks.interference(COVER, corner.corner_piece(P, which)) < 0.01


def test_four_wells_over_four_bosses():
    screws = layout.cover_screws(P)
    assert len(screws) == 4
    for x, y in screws.values():
        assert not checks.is_inside(COVER, (x, y, Z0 + 20.0))  # the well
        assert not checks.is_inside(COVER, (x, y, Z0 + 0.6))  # the screw hole in its floor
        px, py = inward(x, y, 2.5)
        assert checks.is_inside(COVER, (px, py, Z0 + 0.6))  # the floor
        assert not checks.is_inside(COVER, (px, py, Z0 + 10.0))
        px, py = inward(x, y, 4.5)
        assert checks.is_inside(COVER, (px, py, Z0 + 10.0))  # the column round the well


def test_usb_opening_is_a_notch_up_from_the_rim():
    x, y, z = layout.usb_port(P)
    w, h = P.usb_opening
    mid = y + P.cover_wall / 2
    for zz in (z, Z0 + 0.2, z + h / 2 - 0.2):
        assert not checks.is_inside(COVER, (x, mid, zz))
    assert not checks.is_inside(COVER, (x + w / 2 - 0.2, mid, z))
    assert checks.is_inside(COVER, (x + w / 2 + 2.0, y + P.cover_wall - 0.3, z))
    assert checks.is_inside(COVER, (x, mid, z + h / 2 + 2.0))


def test_keyholes_cut_through_a_4mm_wall():
    for x, y in layout.keyholes(P):
        assert not checks.is_inside(COVER, (x, y - P.keyhole_slot_len, Z1 - 1.0))  # entry
        assert not checks.is_inside(COVER, (x + P.keyhole_head_d / 2 - 0.3, y - P.keyhole_slot_len, Z1 - 1.0))
        assert not checks.is_inside(COVER, (x, y, Z1 - 1.0))  # top of the slot
        assert checks.is_inside(COVER, (x + P.keyhole_slot_w / 2 + 0.5, y, Z1 - 1.0))
        assert checks.is_inside(COVER, (x + 6.0, y, Z1 - P.keyhole_wall + 0.3))
        assert not checks.is_inside(COVER, (x + 6.0, y, Z1 - P.keyhole_wall - 0.3))


def test_keyholes_have_room_behind_them():
    things = [cover.tray(P)] + cover.clamp_bars(P) + panel.plug_keepouts(P)
    things += [panel.esp32_keepout(P), panel.power_board_keepout(P)]
    for x, y in layout.keyholes(P):
        room = box_at(layout.keyhole_patch(P, x, y), Z1 - P.keyhole_clear, Z1 - P.keyhole_wall)
        for thing in things:
            assert checks.interference(room, thing) == 0.0


def test_label_outline_is_engraved_below_the_keyholes():
    r = cover.label_rect(P)
    assert (r.w, r.h) == pytest.approx(P.label_size)
    assert r.y1 < min(y for _, y in layout.keyholes(P)) - P.keyhole_slot_len
    assert C.grown(-P.cover_wall).contains(r)
    assert not checks.is_inside(COVER, (r.x0, r.cy, Z1 - P.label_groove_d / 2))
    assert checks.is_inside(COVER, (r.x0, r.cy, Z1 - P.label_groove_d - 0.2))
    assert checks.is_inside(COVER, (r.cx, r.cy, Z1 - 0.1))


def test_cover_has_vent_slits_top_and_bottom():
    slits = cover.cover_slits(P)
    assert sum(1 for s in slits if s[1] == "top") >= 6
    assert sum(1 for s in slits if s[1] == "bottom") >= 4
    usb_x = layout.usb_port(P)[0]
    for x, wall in slits:
        y = (C.y1 if wall == "top" else C.y0) + (-1.0 if wall == "top" else 1.0)
        assert not checks.is_inside(COVER, (x, y, Z0 + P.cover_h / 2))
        if wall == "bottom":
            assert abs(x - usb_x) > P.usb_opening[0] / 2 + 3.0


def test_cover_print_pose_no_overhang_faults():
    assert checks.overhang_faults(posed(), P.max_overhang_deg, P.max_bridge) == []


def test_cover_bed_chamfer_ok():
    assert checks.bed_chamfer_ok(posed())


# ---- tray and clamp plates -----------------------------------------------------------


def test_tray_clean_fits_bed_and_prints():
    tray = cover.tray(P)
    pose = checks.print_pose(tray, cover.PRINT_ROTATION_TRAY)
    assert checks.mesh_faults(tray) == []
    assert checks.min_circle_diameter(pose) <= P.bed_circle_d
    assert checks.overhang_faults(pose, P.max_overhang_deg, P.max_bridge) == []
    assert checks.bed_chamfer_ok(pose)


def test_tray_lies_on_the_back_plate():
    verts, _ = checks._mesh(cover.tray(P))
    assert verts[:, 2].min() == pytest.approx(Z0)
    for which in corner.PIECES:
        assert checks.interference(cover.tray(P), corner.corner_piece(P, which)) < 0.01


def test_tray_holds_boards():
    tray = cover.tray(P)
    for spot, keepout in ((layout.esp32_spot(P), panel.esp32_keepout(P)), (layout.power_spot(P), panel.power_board_keepout(P))):
        assert checks.interference(tray, keepout) < 0.01
        assert checks.is_inside(tray, (spot.pocket.cx, spot.pocket.cy, Z0 + P.tray_t / 2))
        assert not checks.is_inside(tray, (spot.pocket.cx, spot.pocket.cy, Z0 + P.tray_t + 0.5))
        # a rib along each long side
        if spot.axis == "x":
            sides = [(spot.pocket.x0 + 8.0, spot.pocket.y0 - P.rib / 2), (spot.pocket.x0 + 8.0, spot.pocket.y1 + P.rib / 2)]
        else:
            sides = [(spot.pocket.x0 - P.rib / 2, spot.pocket.y0 + 8.0), (spot.pocket.x1 + P.rib / 2, spot.pocket.y0 + 8.0)]
        for x, y in sides:
            assert checks.is_inside(tray, (x, y, Z0 + P.tray_t + 1.0))


def test_tray_clears_cover_plugs_and_connectors():
    tray = cover.tray(P)
    others = [COVER] + panel.plug_keepouts(P) + panel.header_keepouts(P) + panel.panel_screw_keepouts(P)
    for other in others:
        assert checks.interference(tray, other) < 0.01


def test_tray_screw_holes():
    tray = cover.tray(P)
    for x, y in layout.tray_screws(P):
        assert not checks.is_inside(tray, (x, y, Z0 + P.tray_t / 2))
        assert checks.is_inside(tray, (x + P.clear_hole_d / 2 + 1.0, y, Z0 + P.tray_t / 2))


def test_clamp_plates():
    bars = cover.clamp_bars(P)
    tray = cover.tray(P)
    assert len(bars) == 2
    spots = (layout.esp32_spot(P), layout.power_spot(P))
    heights = (P.esp32_clamp_h, P.power_clamp_h)
    for bar, spot, h in zip(bars, spots, heights):
        pose = checks.print_pose(bar, cover.PRINT_ROTATION_CLAMP)
        assert checks.mesh_faults(bar) == []
        assert checks.overhang_faults(pose, P.max_overhang_deg, P.max_bridge) == []
        assert checks.bed_chamfer_ok(pose)
        assert checks.interference(bar, tray) < 0.01
        assert checks.interference(bar, COVER) < 0.01
        verts, _ = checks._mesh(bar)
        assert verts[:, 2].min() == pytest.approx(Z0 + P.tray_t + h)  # rests level with the board's top
        # reaches over the end of its board
        if spot.axis == "x":
            over = (spot.pocket.x1 - P.clamp_overlap / 2, spot.pocket.cy)
        else:
            over = (spot.pocket.cx, spot.pocket.y1 - P.clamp_overlap / 2)
        if spot is layout.power_spot(P):  # this one presses on the two corners only, leaving the wires free
            assert not checks.is_inside(bar, (*over, Z0 + P.tray_t + h + 1.0))
            over = (spot.pocket.x0 + P.clamp_finger / 2, over[1])
        assert checks.is_inside(bar, (*over, Z0 + P.tray_t + h + 1.0))
        pts = layout.clamp_points(P, spot)
        assert len(pts) == 2
        for x, y in pts:
            assert spot.toe.grown(-P.boss_d / 2 + 0.01).contains_point(x, y)
            assert not checks.is_inside(bar, (x, y, Z0 + P.tray_t + h + 1.0))  # screw hole
            assert not checks.is_inside(tray, (x, y, Z0 + P.tray_t + h / 2))  # pilot hole
            assert checks.is_inside(tray, (x + P.pilot_d / 2 + 1.0, y, Z0 + P.tray_t + h / 2))


def test_holes_on_the_covers_bed_face_are_flared():
    from conftest import hole_is_flared_at_bed

    c = cover.rear_cover(P)
    z = P.back_plate + P.cover_h
    for x, y in layout.cover_screws(P).values():
        assert hole_is_flared_at_bed(c, x, y, P.well_d / 2, z, -1)
    for x, y in layout.keyholes(P):
        assert hole_is_flared_at_bed(c, x, y - P.keyhole_slot_len, P.keyhole_head_d / 2, z, -1)
        # the slot's straight sides too
        side = x + P.keyhole_slot_w / 2 + 0.2
        mid = y - P.keyhole_slot_len / 2 + 1.0
        assert checks.is_inside(c, (side, mid, z - 0.6)) and not checks.is_inside(c, (side, mid, z - 0.1))


def test_screw_holes_on_the_tray_and_clamp_bed_faces_are_flared():
    from conftest import hole_is_flared_at_bed

    t = cover.tray(P)
    for x, y in layout.tray_screws(P):
        assert hole_is_flared_at_bed(t, x, y, P.clear_hole_d / 2, P.back_plate, +1)
    zt = P.back_plate + P.tray_t
    for bar, (spot, h) in zip(cover.clamp_bars(P), cover._boards(P)):
        for x, y in layout.clamp_points(P, spot):
            assert hole_is_flared_at_bed(bar, x, y, P.clear_hole_d / 2, zt + h, +1)
