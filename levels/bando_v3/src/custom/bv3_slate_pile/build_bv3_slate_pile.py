"""Build bv3_slate_pile - heap of broken asbestos-cement slate sheets 4x3x1.1."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_slate_pile"


def build():
    m = C.Model(ASSET_ID, "Heap of broken slate (asbestos-cement sheets) 4x3x1.1",
                ["mat_slate", "mat_roof_rust", "mat_metal"])
    slate = m.part("slate_sheets", "mat_slate")
    rust = m.part("sheet_edges", "mat_roof_rust")
    wire = m.part("wire", "mat_metal")

    # base sheets lying flat-ish
    pieces = (
        (0.0, 0.06, 0.0, 2.4, 0.04, 1.35, 12.0, "slate"),
        (-0.8, 0.14, 0.4, 1.8, 0.04, 1.1, -20.0, "rust"),
        (0.7, 0.22, -0.3, 2.0, 0.04, 1.1, 35.0, "slate"),
        (0.1, 0.34, 0.1, 1.7, 0.04, 1.0, -8.0, "slate"),
        (-0.5, 0.48, -0.1, 1.5, 0.04, 0.9, 48.0, "rust"),
        (0.3, 0.62, 0.2, 1.3, 0.04, 0.85, -32.0, "slate"),
        (-0.1, 0.78, 0.0, 1.1, 0.04, 0.75, 18.0, "slate"),
    )
    for (cx, cy, cz, w, th, d, yaw, kind) in pieces:
        part = slate if kind == "slate" else rust
        m.box(part, (cx, cy, cz), (w, th, d), yaw=yaw, tile=2.0)
    # leaning whole sheet
    ez = C.vnorm((0.0, 0.75, 0.65))
    ey = C.vcross(ez, (1.0, 0.0, 0.0))
    m.box_oriented(rust, (1.3, 0.55, 0.6), (1.5, 0.04, 1.35), (1.0, 0.0, 0.0),
                   ey, ez, tile=2.0)
    # scattered shards
    shards = ((-1.6, 0.04, -1.0, 0.5, 0.04, 0.35, 25.0),
              (1.5, 0.04, -0.8, 0.45, 0.04, 0.3, -40.0),
              (-1.2, 0.04, 1.1, 0.35, 0.04, 0.28, 10.0),
              (0.9, 0.04, 1.2, 0.55, 0.04, 0.32, 65.0))
    for (cx, cy, cz, w, th, d, yaw) in shards:
        m.box(slate, (cx, cy, cz), (w, th, d), yaw=yaw, tile=1.0)
    m.collider((0.0, 0.5, 0.0), (2.0, 0.5, 1.5), "slate pile")
    m.origin_note = "base y=0, centred x/z"
    m.placement = {"size_m": [4.0, 1.1, 3.0], "slab_m": [1.75, 1.1, 0.02]}
    m.notes = "Low-poly broken sheets; one box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
