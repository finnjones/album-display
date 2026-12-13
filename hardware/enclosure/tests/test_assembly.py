import dataclasses

import pytest
import trimesh

import build
from enclosure import assembly, checks
from enclosure.params import Params

P = Params()
NAMES = [
    "corner_tl", "corner_tr", "corner_bl", "corner_br", "tray", "clamp_bar_esp32", "clamp_bar_power",
    "rear_cover", "foot",
]
TEST_NAMES = ["template_tl", "template_tr", "template_bl", "template_br", "coupon_a", "coupon_b"]


def test_part_list():
    printed = [q for q in assembly.parts(P) if q.export]
    assert [q.name for q in printed] == NAMES
    assert {q.name: q.copies for q in printed if q.copies != 1} == {"foot": 2}
    assert [q.name for q in assembly.test_parts(P)] == TEST_NAMES


def test_assembly_order():
    step = {q.name: q.step for q in assembly.parts(P)}
    assert step["corner_tl"] < step["tray"] < step["clamp_bar_esp32"] < step["rear_cover"] < step["foot"]


def test_screw_list():
    counts = {}
    for s in assembly.screws(P):
        counts[s.use] = counts.get(s.use, 0) + 1
    assert counts == {"panel": 8, "tray": len(assembly.layout.tray_screws(P)), "clamp": 4, "cover": 4, "foot": 4}
    assert all(s.head == "countersunk" for s in assembly.screws(P) if s.use == "cover")


def test_check_all_empty_for_defaults():
    assert assembly.check_all(P) == []


def test_total_depth_without_feet():
    assert assembly.depth(P) == pytest.approx(17.7 + 2.4 + 28.0, abs=0.5)


def test_check_all_reports_a_part_too_big_for_the_bed():
    problems = assembly.print_problems(dataclasses.replace(P, bed_circle_d=120.0), assembly.parts(P))
    assert any("corner_tl" in q and "bed" in q for q in problems)


def test_check_all_reports_a_collision():
    # a taller ESP32 than the cover has room for
    problems = assembly.check_all(dataclasses.replace(P, esp32_size=(54.0, 28.0, 30.0)), prints=False)
    assert any("rear_cover" in q and "ESP32" in q for q in problems)


def test_check_all_reports_a_blocked_screw():
    # a cover so shallow that the clamp plate's screws could not... simpler: a fake obstruction
    blocker = assembly.Part("blocker", checks.shape_of(build.cq.Workplane("XY").box(300, 300, 2).translate((0, 0, 20))), None, 1)
    problems = assembly.screw_problems(P, assembly.parts(P) + [blocker])
    assert any("panel" in q and "blocker" in q for q in problems)


def test_export_gives_a_clean_stl_in_print_pose(tmp_path):
    part = next(q for q in assembly.parts(P) if q.name == "corner_tl")
    info = build.export(part, P, tmp_path)
    mesh = trimesh.load(tmp_path / "corner_tl.stl")
    assert mesh.is_watertight
    assert mesh.bounds[0][2] == pytest.approx(0.0, abs=1e-3)
    assert mesh.bounds[1][2] == pytest.approx(20.1, abs=0.01)
    assert mesh.volume == pytest.approx(part.solid.Volume(), rel=2e-3)
    # centred on the bed
    r = (mesh.vertices[:, 0] ** 2 + mesh.vertices[:, 1] ** 2).max() ** 0.5
    assert 2 * r == pytest.approx(info["circle"], abs=0.3) and info["circle"] <= P.bed_circle_d


def test_build_writes_every_part_and_a_report(tmp_path):
    code = build.main(["--stl", str(tmp_path / "stl"), "--out", str(tmp_path / "out")])
    assert code == 0
    files = sorted(f.name for f in (tmp_path / "stl").iterdir())
    assert files == sorted(n + ".stl" for n in NAMES + TEST_NAMES)
    report = (tmp_path / "out" / "report.txt").read_text(encoding="utf-8")
    assert "All checks passed" in report
    for n in NAMES + TEST_NAMES:
        assert n in report
        mesh = trimesh.load(tmp_path / "stl" / f"{n}.stl")
        assert mesh.is_watertight, n
        assert mesh.bounds[0][2] == pytest.approx(0.0, abs=1e-3), n  # resting on the bed
    assert "foot" in report and "x2" in report


def test_assembled_export_for_previews(tmp_path):
    code = build.main(["--assembled", str(tmp_path)])
    assert code == 0
    files = sorted(f.name for f in tmp_path.iterdir())
    assert files == sorted(n + ".stl" for n in NAMES + ["foot_right", "panel"])
    # parts stay where they sit on the unit: the cover's back is 30.4 mm behind the panel's back
    cover = trimesh.load(tmp_path / "rear_cover.stl")
    assert cover.bounds[1][2] == pytest.approx(P.back_plate + P.cover_h, abs=0.01)
    panel = trimesh.load(tmp_path / "panel.stl")
    assert panel.bounds[0][2] == pytest.approx(P.z_face, abs=0.01)


def test_a_failing_build_writes_no_print_files(tmp_path, monkeypatch):
    monkeypatch.setattr(assembly, "check_all", lambda p: ["corner_tl: made-up problem"])
    code = build.main(["--stl", str(tmp_path / "stl"), "--out", str(tmp_path / "out")])
    assert code == 1
    assert not (tmp_path / "stl").exists() or list((tmp_path / "stl").iterdir()) == []
    report = (tmp_path / "out" / "report.txt").read_text(encoding="utf-8")
    assert "made-up problem" in report
    assert "No print files were written" in report


def test_check_all_reports_a_wall_thinner_than_the_printer_can_make():
    # the cover's walls are 2 mm (1.6 under its engraved label outline); ask for 2.2 and it must be reported
    problems = assembly.print_problems(dataclasses.replace(P, min_wall=2.2), assembly.parts(P))
    assert any("rear_cover" in q and "wall only 1.6 mm" in q for q in problems)
    assert not any("wall only" in q for q in assembly.print_problems(P, assembly.parts(P)))


def test_templates_are_allowed_to_be_thin():
    thin = {q.name: q.min_wall for q in assembly.test_parts(P)}
    assert thin["template_tl"] == P.template_t and thin["coupon_a"] is None
