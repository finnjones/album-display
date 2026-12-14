"""A true-size paper template of the panel's back, to check the measurements without printing plastic.

    .venv/Scripts/python.exe paper_template.py

Writes paper/panel-back-template.pdf (one A4 page). Print it at actual size (100 %), cut it
out and lay it on the back of the panel. It is drawn from enclosure/params.py, so it shows
exactly where the printed parts expect the screw inserts and connectors to be.
"""

from __future__ import annotations

import sys
from pathlib import Path

from enclosure import layout
from enclosure.params import Params

HERE = Path(__file__).resolve().parent
PAGE = (210.0, 297.0)  # A4, mm
CENTRE = (105.0, 187.0)  # where the panel's centre goes on the page
SCALE_BAR = (55.0, 155.0, 76.0)  # x0, x1, y of a bar exactly 100 mm long
MM = 72.0 / 25.4  # points per millimetre

NAMES = {"input": "A", "output": "B", "power": "PWR"}
NOTES = {
    "input": "A: jumper wires plug in here (assumed)",
    "output": "B: the unused wide connector (assumed)",
    "power": "PWR: power connector",
}


def marks(p: Params) -> dict:
    """Everything the template shows, in page millimetres (origin bottom left, y up)."""
    cx, cy = CENTRE

    def rect(r):
        return (cx + r.x0, cy + r.y0, r.w, r.h)

    return {
        "inserts": [(n + 1, cx + x, cy + y) for n, (x, y) in enumerate(layout.inserts(p))],
        "cutouts": {name: rect(w) for name, w in layout.windows(p).items()},
        "connectors": {
            "input": rect(layout.input_header(p)),
            "output": rect(layout.output_header(p)),
            "power": rect(layout.power_header(p)),
        },
        "open": [rect(r) for r in layout.open_areas(p)],
        "posts": [(cx + x, cy + y) for x, y in layout.boss_points(p)],
        "down": "bottom of the sheet",  # the model is always drawn the way the unit stands
    }


class _Page:
    """Just enough PDF drawing for lines, circles and plain text, all in millimetres."""

    def __init__(self):
        self.ops = ["%.6f 0 0 %.6f 0 0 cm" % (MM, MM), "0 G 0 g"]

    def style(self, width=0.2, grey=0.0, dash=None):
        self.ops.append("%.3f w %.2f G %s d" % (width, grey, "[%s] 0" % " ".join("%.2f" % d for d in dash) if dash else "[] 0"))

    def line(self, x0, y0, x1, y1):
        self.ops.append("%.3f %.3f m %.3f %.3f l S" % (x0, y0, x1, y1))

    def rect(self, x, y, w, h):
        self.ops.append("%.3f %.3f %.3f %.3f re S" % (x, y, w, h))

    def circle(self, x, y, r):
        k = 0.5522848 * r
        self.ops.append(
            "%.3f %.3f m %.3f %.3f %.3f %.3f %.3f %.3f c %.3f %.3f %.3f %.3f %.3f %.3f c "
            "%.3f %.3f %.3f %.3f %.3f %.3f c %.3f %.3f %.3f %.3f %.3f %.3f c S"
            % (
                x + r, y,
                x + r, y + k, x + k, y + r, x, y + r,
                x - k, y + r, x - r, y + k, x - r, y,
                x - r, y - k, x - k, y - r, x, y - r,
                x + k, y - r, x + r, y - k, x + r, y,
            )
        )

    def text(self, x, y, s, size=3.0, grey=0.0, bold=False, centred=False):
        s.encode("ascii")  # plain text only
        if centred:
            x -= 0.25 * size * len(s) * (1.08 if bold else 1.0)  # near enough for a label
        safe = s.replace("\\", "\\\\").replace("(", "\\(").replace(")", "\\)")
        self.ops.append("BT %.2f g /F%d %.2f Tf %.3f %.3f Td (%s) Tj ET" % (grey, 2 if bold else 1, size, x, y, safe))

    def stream(self) -> bytes:
        return "\n".join(self.ops).encode("ascii")


def _draw(p: Params) -> _Page:
    m = marks(p)
    cx, cy = CENTRE
    half = p.panel_size / 2.0
    pg = _Page()

    pg.text(cx, cy + half + 8.0, "Album display: back of the panel, true size", 4.0, bold=True, centred=True)
    pg.text(cx, cy + half + 3.0, "Print at ACTUAL SIZE (100%). Do not use 'fit to page'.", 3.2, centred=True)

    # where the back is open to the circuit board, and where screw posts reach into it
    pg.style(0.15, 0.6, (1.5, 1.5))
    for x, y, w, h in m["open"]:
        pg.rect(x, y, w, h)
        pg.text(cx + 3.0, y + h - 4.0, "open to the circuit board (assumed)", 2.4, 0.5)  # clear of the labels
    pg.style(0.15, 0.6)
    for x, y in m["posts"]:
        pg.circle(x, y, p.boss_d / 2.0)
        pg.line(x - 1.2, y, x + 1.2, y)
        pg.line(x, y - 1.2, x, y + 1.2)

    # the joins between the four corner pieces
    pg.style(0.15, 0.75, (4.0, 2.0))
    pg.line(cx - half, cy, cx + half, cy)
    pg.line(cx, cy - half, cx, cy + half)
    for sx, sy, name in ((-1, 1, "top left"), (1, 1, "top right"), (-1, -1, "bottom left"), (1, -1, "bottom right")):
        pg.text(cx + sx * 40.0, cy + sy * 8.0 - 1.0, name + " piece", 2.6, 0.55, centred=True)

    # connectors: the opening in the back plate (cut this out) and the connector expected inside it
    for name, (x, y, w, h) in m["cutouts"].items():
        pg.style(0.3, 0.0)
        pg.rect(x, y, w, h)
        kx, ky, kw, kh = m["connectors"][name]
        pg.style(0.15, 0.45, (1.0, 1.0))
        pg.rect(kx, ky, kw, kh)
        pg.text(x + w / 2.0, y + h + 1.5, NAMES[name], 3.4, bold=True, centred=True)

    # the eight screw inserts: a cross and rings 1 mm apart
    for n, x, y in m["inserts"]:
        pg.style(0.12, 0.0)
        for r in (1.0, 2.0, 3.0):
            pg.circle(x, y, r)
        pg.line(x - 5.0, y, x + 5.0, y)
        pg.line(x, y - 5.0, x, y + 5.0)
        tx = x + (7.0 if x < cx else -9.0)
        pg.text(tx, y + 3.5, str(n), 4.0, bold=True)

    # the panel's edge
    pg.style(0.3, 0.0)
    pg.rect(cx - half, cy - half, 2 * half, 2 * half)
    pg.text(cx - 45.0, cy + half - 6.0, "TOP", 3.2, 0.3, bold=True, centred=True)
    pg.text(cx, cy - half - 4.5, "THIS EDGE DOWN: it sits on the shelf when the display is in use (assumed)", 3.0, bold=True, centred=True)

    # scale bar
    x0, x1, y = SCALE_BAR
    pg.style(0.3, 0.0)
    pg.line(x0, y, x1, y)
    for k in range(11):
        pg.line(x0 + 10.0 * k, y, x0 + 10.0 * k, y + (3.0 if k % 5 == 0 else 1.8))
    pg.text(x1 + 3.0, y - 1.0, "100 mm", 3.2, bold=True)

    lines = [
        ("1.", "Measure the bar above: it must be exactly 100 mm. The square must be 192 x 192 mm. If not, print again at 100%."),
        ("2.", "Cut out the square along its solid line. Cut out the three connector rectangles (solid lines) too."),
        ("3.", "Lay it on the BACK of the panel, printed side up, edges flush all round. The connectors show which way"),
        ("", "round it goes: A and B are the two wide ones, PWR the small one."),
        ("4.", "At each numbered target, press a pencil point into the screw insert underneath (or rub over it with the"),
        ("", "side of a pencil) so the insert's real centre shows on the paper. The rings are 1 mm apart."),
        ("5.", "Check each connector sits inside its cut-out with a gap all round, and that nothing holds the paper up."),
        ("6.", "Photograph the marked sheet lying on the panel. Also note: is the marked edge really the bottom in use,"),
        ("", "and is A the connector your jumper wires plug into?"),
        ("", "Grey circles: a screw post reaches 4 mm into the panel's back there. Nothing tall should be under them."),
    ]
    ty = y - 9.0
    for num, s in lines:
        if num:
            pg.text(12.0, ty, num, 3.0, bold=True)
        pg.text(18.0, ty, s, 3.0, 0.45 if s.startswith("Grey") else 0.0)
        ty -= 4.6
    ty -= 1.0
    for name in ("input", "output", "power"):
        pg.text(18.0, ty, NOTES[name], 2.8, 0.3)
        ty -= 4.0
    return pg


def write_pdf(p: Params, path) -> None:
    """Write the template as a one-page PDF."""
    p.validate()
    stream = _draw(p).stream()
    objects = [
        b"<< /Type /Catalog /Pages 2 0 R >>",
        b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.3f %.3f] /Contents 4 0 R "
        b"/Resources << /Font << /F1 5 0 R /F2 6 0 R >> >> >>" % (PAGE[0] * MM, PAGE[1] * MM),
        b"<< /Length %d >>\nstream\n" % len(stream) + stream + b"\nendstream",
        b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
        b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold >>",
    ]
    out = bytearray(b"%PDF-1.4\n")
    offsets = []
    for n, body in enumerate(objects, start=1):
        offsets.append(len(out))
        out += b"%d 0 obj\n" % n + body + b"\nendobj\n"
    start = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objects) + 1)
    for off in offsets:
        out += b"%010d 00000 n \n" % off
    out += b"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % (len(objects) + 1, start)
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(bytes(out))


def main(argv=None) -> int:
    target = Path(argv[0]) if argv else HERE / "paper" / "panel-back-template.pdf"
    write_pdf(Params(), target)
    print(f"wrote {target}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
