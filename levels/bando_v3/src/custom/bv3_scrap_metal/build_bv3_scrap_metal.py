"""Build bv3_scrap_metal - heap of beams, pipes and sheets 6x4x2."""
from __future__ import annotations

import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_scrap_metal"


def build():
    m = C.Model(ASSET_ID, "Scrap metal heap 6x4x2: beams, pipes, sheets",
                ["mat_metal", "mat_metal_dark", "mat_rust",
                 "mat_rust_light", "mat_roof_rust"])
    beams = m.part("beams", "mat_metal")
    dark = m.part("beams_dark", "mat_metal_dark")
    rust = m.part("rust_pipes", "mat_rust")
    rust_l = m.part("rust_light", "mat_rust_light")
    sheets = m.part("sheets", "mat_roof_rust")

    # crossed I-beams
    m.beam(beams, (-2.8, 0.25, -1.2), (2.8, 0.35, 1.0), 0.22, 0.3)
    m.beam(dark, (-2.6, 0.5, 1.4), (2.4, 0.75, -1.0), 0.2, 0.28)
    m.beam(rust, (-1.5, 1.0, -1.6), (2.1, 1.25, 1.3), 0.18, 0.24)
    m.beam(rust_l, (-2.0, 1.35, 0.8), (1.6, 1.6, -0.6), 0.16, 0.2)
    m.beam(beams, (-1.0, 1.75, -1.2), (2.2, 1.85, 0.5), 0.14)
    # pipes cluster
    for i, (pz, rr, yy) in enumerate(((-1.4, 0.16, 0.2), (-1.0, 0.12, 0.44),
                                      (1.3, 0.14, 0.24))):
        m.cylinder(rust, (-2.4, yy, pz), (2.5, yy + 0.1, pz + 0.3), rr,
                   seg=6)
    # bent sheet panels leaning on heap
    ez = C.vnorm((0.0, 0.8, 0.6))
    ey = C.vcross(ez, (1.0, 0.0, 0.0))
    m.box_oriented(sheets, (-1.9, 0.7, 1.4), (1.8, 0.04, 1.4), (1.0, 0.0, 0.0),
                   ey, ez, tile=2.0)
    m.box_oriented(sheets, (1.8, 0.55, -1.4), (1.5, 0.04, 1.2),
                   (1.0, 0.0, 0.0), ey, C.vnorm((0.0, 0.7, -0.7)), tile=2.0)
    m.box_oriented(sheets, (0.2, 0.45, 0.2), (2.0, 0.05, 1.4), (1.0, 0.0, 0.0),
                   C.vnorm((0.0, 0.95, 0.3)), C.vnorm((0.0, -0.3, 0.95)),
                   tile=2.0)
    m.collider((0.0, 0.85, 0.0), (3.0, 0.85, 2.0), "scrap metal heap")
    m.origin_note = "base y=0, centred x/z"
    m.placement = {"size_m": [6.0, 2.0, 4.0]}
    m.notes = "One box collider; beams/pipes/sheets visual."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
