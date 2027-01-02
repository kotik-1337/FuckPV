"""Build bv3_telfer - electric hoist / telfer with hook block (T-022).

Hangs from a monorail beam: truck frame (origin y=0 at rail underside), hoist
body, motor, chain and hook block. Local: beam axis X, hanging down -Y.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_telfer"


def build():
    m = C.Model(ASSET_ID, "Electric telfer hoist with hook",
                ["mat_paint_yellow", "mat_metal_dark", "mat_metal",
                 "mat_paint_green"])
    paint = m.part("paint", "mat_paint_yellow")
    dark = m.part("dark", "mat_metal_dark")
    metal = m.part("metal", "mat_metal")
    green = m.part("green", "mat_paint_green")

    # trolley frame gripping the beam flange (origin at beam underside y=0)
    m.box_bounds(dark, -0.17, 0.17, -0.10, 0.16, -0.26, 0.26, tile=1.0)
    for wx in (-0.12, 0.12):
        m.cylinder(metal, (wx, 0.20, -0.20), (wx, 0.20, -0.12), 0.075,
                   seg=6, tile=1.0)
        m.cylinder(metal, (wx, 0.20, 0.12), (wx, 0.20, 0.20), 0.075,
                   seg=6, tile=1.0)
    # hoist body under the trolley
    m.box_bounds(paint, -0.17, 0.17, -0.48, -0.10, -0.22, 0.22, tile=1.0)
    m.cylinder(dark, (-0.12, -0.30, 0.0), (0.12, -0.30, 0.0), 0.15,
               seg=8, tile=1.0)
    m.box_bounds(green, 0.14, 0.24, -0.42, -0.16, -0.12, 0.12, tile=1.0)
    # chain + hook block
    m.cylinder(dark, (0.0, -0.48, 0.0), (0.0, -0.92, 0.0), 0.028,
               seg=4, tile=1.0)
    m.box_bounds(metal, -0.10, 0.10, -1.08, -0.90, -0.075, 0.075, tile=1.0)
    m.cylinder(metal, (0.0, -1.08, 0.0), (0.0, -1.16, 0.0), 0.045,
               seg=5, tile=1.0)
    # hook (bent: shank + curved boxes)
    m.box_bounds(metal, -0.03, 0.03, -1.32, -1.16, -0.03, 0.03, tile=1.0)
    m.box_bounds(metal, -0.03, 0.16, -1.36, -1.30, -0.035, 0.035, tile=1.0)
    m.box_bounds(metal, 0.10, 0.16, -1.44, -1.36, -0.035, 0.035, tile=1.0)
    m.box_bounds(metal, -0.02, 0.16, -1.50, -1.44, -0.035, 0.035, tile=1.0)

    m.collider((0.0, -0.32, 0.0), (0.22, 0.34, 0.27), "telfer body")
    m.collider((0.0, -1.20, 0.0), (0.12, 0.18, 0.10), "telfer hook block")
    m.origin_note = "origin at beam underside y=0; hoist hangs down -Y; beam X"
    m.placement = {"size_m": [0.44, 0.54, 1.50]}
    m.notes = "Monorail telfer: 2 small box colliders (body + hook block)."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
