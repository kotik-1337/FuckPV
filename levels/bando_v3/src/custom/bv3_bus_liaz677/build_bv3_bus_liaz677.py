"""Build bv3_bus_liaz677 - LiAZ-677 city bus 10.57x2.5x3.03 (T-023).

Boxy Soviet bus: faded ivory body, dark glazing band, windscreen + rear
window, bumpers, skirt, 4 wheels. Front +Z; origin base y=0.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_bus_liaz677"


def _wheel(m, part, x0, x1, z, r):
    m.cylinder(part, (x0, r, z), (x1, r, z), r, seg=8, caps=True, tile=1.5)


def build():
    m = C.Model(ASSET_ID, "LiAZ-677 city bus 10.57x2.5x3.03",
                ["mat_paint_white", "mat_metal_dark", "mat_glass_dark",
                 "mat_rubber"])
    body = m.part("body", "mat_paint_white")
    dark = m.part("dark", "mat_metal_dark")
    glass = m.part("glass", "mat_glass_dark")
    rubber = m.part("rubber", "mat_rubber")

    m.box_bounds(body, -1.22, 1.22, 0.62, 2.95, -5.10, 5.10, tile=2.5)
    m.box_bounds(body, -1.10, 1.10, 2.95, 3.06, -4.95, 4.95, tile=2.5)
    m.box_bounds(dark, -1.05, 1.05, 0.38, 0.64, -4.90, 4.90, tile=2.0)
    m.box_bounds(dark, -1.24, 1.24, 0.52, 0.82, 5.08, 5.28, tile=2.0)
    m.box_bounds(dark, -1.22, 1.22, 0.55, 0.85, -5.28, -5.08, tile=2.0)
    # glazing band on both sides (protrudes 4 cm), windscreen, rear window
    for x0, x1 in ((-1.26, -1.22), (1.22, 1.26)):
        m.box_bounds(glass, x0, x1, 1.62, 2.55, -4.70, 4.70, tile=2.0)
    m.box_bounds(glass, -1.05, 1.05, 1.55, 2.65, 5.10, 5.17, tile=1.5)
    m.box_bounds(glass, -0.95, 0.95, 1.75, 2.55, -5.17, -5.10, tile=1.5)
    # door pillar hints (front and middle doors on the right side +X)
    m.box_bounds(body, 1.24, 1.28, 0.65, 2.95, 2.20, 2.36, tile=1.5)
    m.box_bounds(body, 1.24, 1.28, 0.65, 2.95, -0.85, -0.69, tile=1.5)
    _wheel(m, rubber, -1.14, -0.80, 3.25, 0.50)
    _wheel(m, rubber, 0.80, 1.14, 3.25, 0.50)
    _wheel(m, rubber, -1.14, -0.80, -2.75, 0.50)
    _wheel(m, rubber, 0.80, 1.14, -2.75, 0.50)

    m.collider((0.0, 1.68, 0.0), (1.26, 1.35, 5.25), "liaz body")
    m.origin_note = "base y=0, front +Z, x -1.26..1.26, z -5.28..5.28"
    m.placement = {"size_m": [2.52, 3.06, 10.56], "front": "+Z",
                   "wheel_radius_m": 0.50}
    m.notes = "LiAZ-677 abandoned bus; one box collider hugging the body box."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
