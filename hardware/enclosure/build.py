"""Generate every printed part of the enclosure.

    .venv/Scripts/python.exe build.py

Runs every check, writes out/report.txt and, only if every check passed, one STL
per part into stl/ (each turned the way it prints and centred on the bed). Change a number in
enclosure/params.py, run this again, and every part follows.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import cadquery as cq  # noqa: F401  (kept importable for tests)

from enclosure import assembly, checks, foot
from enclosure.params import Params

HERE = Path(__file__).resolve().parent


def export(part, p: Params, folder) -> dict:
    """Write one part as an STL in its print pose, centred on the bed. Returns its numbers."""
    pose = checks.print_pose(part.solid, part.rotation)
    cx, cy, d = checks.min_circle(pose)
    pose = pose.translate(cq.Vector(-cx, -cy, 0))
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    pose.exportStl(str(folder / f"{part.name}.stl"), 0.01, 0.1)
    volume = part.solid.Volume() / 1000.0
    return {
        "name": part.name,
        "copies": part.copies,
        "circle": d,
        "height": checks.z_range(pose)[1],
        "volume": volume,
        "grams": volume * p.pla_density,
    }


def report(p: Params, rows: list, problems: list) -> str:
    lines = ["Album display enclosure: print files", ""]
    lines.append(f"{'part':<18}{'copies':>7}{'bed circle mm':>15}{'height mm':>11}{'volume cm3':>12}{'PLA g (solid)':>15}")
    for r in rows:
        copies = f"x{r['copies']}"
        lines.append(f"{r['name']:<18}{copies:>7}{r['circle']:>15.1f}{r['height']:>11.1f}{r['volume']:>12.1f}{r['grams']:>15.0f}")
    total = sum(r["grams"] * r["copies"] for r in rows)
    lines += ["", f"All parts, solid: about {total:.0f} g of PLA. Real prints use less (infill).", ""]
    lines.append(f"Bed limit: every part fits a {p.bed_circle_d:.0f} mm circle.")
    lines.append(f"Depth on a wall: {assembly.depth(p):.1f} mm. Lean on its feet: {foot.lean_angle(p):.1f} degrees.")
    front, rear = foot.balance(p)
    lines.append(f"Balance on its feet: centre of mass {front:.0f} mm behind their front edge, {rear:.0f} mm ahead of their back edge.")
    lines += ["", "Screws (all M3):"]
    tally: dict = {}
    for s in assembly.screws(p):
        key = (s.use, s.length, s.head, s.washer)
        tally[key] = tally.get(key, 0) + 1
    for (use, length, head, washer), n in tally.items():
        lines.append(f"  {n} x M3 x {length:.0f} {head} head{' + washer' if washer else ''}  ({use})")
    lines.append("")
    if problems:
        lines.append(f"{len(problems)} PROBLEMS:")
        lines += [f"  - {q}" for q in problems]
        lines += ["", "No print files were written. The files in stl/ are from the last build that passed."]
    else:
        lines.append("All checks passed: every part fits the bed, prints without supports, has a chamfered")
        lines.append("first layer, no wall under the printer's limit and a clean mesh; no two parts overlap;")
        lines.append("every screw can be reached.")
    return "\n".join(lines) + "\n"


def export_assembled(p: Params, folder) -> None:
    """Every part where it sits on the finished unit, plus a stand-in for the panel. For preview pictures."""
    from enclosure import panel

    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    for part in assembly.parts(p):
        part.solid.exportStl(str(folder / f"{part.name}.stl"), 0.01, 0.1)
    checks.shape_of(panel.panel_body(p)).exportStl(str(folder / "panel.stl"), 0.01, 0.1)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--stl", default=str(HERE / "stl"), help="folder for the STL files")
    ap.add_argument("--out", default=str(HERE / "out"), help="folder for report.txt")
    ap.add_argument("--assembled", metavar="FOLDER", help="instead, write the parts in their assembled positions (for preview pictures; no checks)")
    args = ap.parse_args(argv)
    p = Params()
    p.validate()
    if args.assembled:
        export_assembled(p, args.assembled)
        return 0
    problems = assembly.check_all(p)
    # parts that failed a check must never reach the printer
    rows = [] if problems else [export(q, p, args.stl) for q in assembly.parts(p) + assembly.test_parts(p) if q.export]
    text = report(p, rows, problems)
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    (out / "report.txt").write_text(text, encoding="utf-8")
    print(text)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
