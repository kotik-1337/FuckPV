"""Build bv3_drill_2n135 - vertical drilling machine 2N135 (1.03x0.84x2.54 m, T-022).

Tall column drill: base plate, column, bracket table, headstock with spindle,
chuck and feed handwheel. Local: +Y up, front +Z.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_drill_2n135"


def build():
    m = C.Model(ASSET_ID, "Vertical drilling machine 2N135 1.03x0.84x2.54",
                ["mat_paint_green", "mat_metal", "mat_metal_dark"])
    paint = m.part("paint", "mat_paint_green")
    metal = m.part("metal", "mat_metal")
    dark = m.part("dark", "mat_metal_dark")

    # base plate with T-slot
    m.box_bounds(dark, -0.50, 0.50, 0.0, 0.10, -0.42, 0.42, tile=2.0)
    m.box_bounds(metal, -0.32, 0.32, 0.10, 0.14, -0.20, 0.26, tile=2.0)
    # column (square with round-look chamfer box)
    m.box_bounds(paint, -0.12, 0.12, 0.10, 2.30, -0.34, -0.10, tile=2.0)
    m.box_bounds(dark, -0.08, 0.08, 0.10, 2.30, -0.10, -0.06, tile=2.0)
    # table + bracket
    m.box_bounds(metal, -0.28, 0.28, 0.92, 1.02, -0.14, 0.34, tile=2.0)
    m.box_bounds(dark, -0.16, 0.16, 0.74, 0.92, -0.12, 0.12, tile=2.0)
    m.cylinder(metal, (0.30, 0.97, 0.10), (0.38, 0.97, 0.10), 0.09,
               seg=6, tile=2.0)
    # headstock
    m.box_bounds(paint, -0.28, 0.28, 1.90, 2.44, -0.36, 0.34, tile=2.0)
    m.box_bounds(dark, -0.22, 0.22, 2.44, 2.54, -0.30, 0.20, tile=2.0)
    # feed handwheels + motor
    m.cylinder(metal, (0.28, 2.10, 0.12), (0.36, 2.10, 0.12), 0.11,
               seg=6, tile=2.0)
    m.cylinder(metal, (0.22, 2.24, 0.12), (0.30, 2.24, 0.12), 0.07,
               seg=6, tile=2.0)
    # spindle + chuck
    m.cylinder(metal, (0.0, 1.90, 0.10), (0.0, 1.62, 0.10), 0.045,
               seg=6, tile=2.0)
    m.cylinder(dark, (0.0, 1.62, 0.10), (0.0, 1.48, 0.10), 0.095,
               seg=6, tile=2.0)
    m.box_bounds(paint, -0.14, 0.14, 1.90, 2.34, -0.52, -0.36, tile=2.0)

    m.collider((0.0, 1.27, 0.0), (0.34, 1.27, 0.36), "drill 2N135 body")
    m.origin_note = "base y=0; column at -Z, operator side +Z"
    m.placement = {"size_m": [1.03, 0.84, 2.54]}
    m.notes = "Tall drill press; one body box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
