import re

import pytest

import paper_template as paper
from enclosure import layout
from enclosure.params import Params

P = Params()


def test_page_is_a4_and_the_panel_fits_with_a_margin():
    assert paper.PAGE == (210.0, 297.0)
    cx, cy = paper.CENTRE
    half = P.panel_size / 2
    assert cx - half >= 8.0 and cx + half <= 210.0 - 8.0
    assert cy + half <= 297.0 - 8.0


def test_marks_follow_the_model():
    m = paper.marks(P)
    cx, cy = paper.CENTRE
    assert [(n, round(x - cx, 3), round(y - cy, 3)) for n, x, y in m["inserts"]] == [
        (n + 1, round(x, 3), round(y, 3)) for n, (x, y) in enumerate(layout.inserts(P))
    ]
    assert set(m["cutouts"]) == {"input", "output", "power"}
    w = layout.windows(P)["power"]
    assert m["cutouts"]["power"] == pytest.approx((cx + w.x0, cy + w.y0, w.w, w.h))
    assert len(m["posts"]) == len(layout.boss_points(P))
    assert m["down"] == "bottom of the sheet"


def test_marks_move_when_a_measurement_changes():
    import dataclasses

    moved = dataclasses.replace(P, power_header_photo=(124.0, 123.0))
    assert paper.marks(moved)["cutouts"]["power"] != paper.marks(P)["cutouts"]["power"]


def test_pdf_is_true_size_and_well_formed(tmp_path):
    path = tmp_path / "t.pdf"
    paper.write_pdf(P, path)
    data = path.read_bytes()
    assert data.startswith(b"%PDF-1.4")
    assert b"/MediaBox [0 0 595.276 841.890]" in data
    # everything is drawn in millimetres: one unit is 72 / 25.4 points
    assert b"2.834646 0 0 2.834646 0 0 cm" in data
    # the cross-reference table points at every object
    start = int(re.search(rb"startxref\s+(\d+)", data).group(1))
    assert data[start:start + 4] == b"xref"
    offsets = [int(o) for o in re.findall(rb"(\d{10}) 00000 n", data)]
    assert len(offsets) >= 5
    for n, off in enumerate(offsets, start=1):
        assert data[off:off + len(b"%d 0 obj" % n)] == b"%d 0 obj" % n
    length = int(re.search(rb"/Length (\d+)", data).group(1))
    stream = data.split(b"stream\n", 1)[1].split(b"\nendstream", 1)[0]
    assert len(stream) == length
    stream.decode("ascii")  # plain text only, so every printer's built-in font can draw it


def test_pdf_has_a_100_mm_bar_to_check_the_print_scale(tmp_path):
    x0, x1, y = paper.SCALE_BAR
    assert x1 - x0 == 100.0
    path = tmp_path / "t.pdf"
    paper.write_pdf(P, path)
    data = path.read_bytes()
    assert b"%.3f %.3f m %.3f %.3f l S" % (x0, y, x1, y) in data
    assert b"100 mm" in data
