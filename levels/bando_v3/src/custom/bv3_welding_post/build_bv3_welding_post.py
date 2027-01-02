"""Build bv3_welding_post - arc welding post with screen and transformer (T-022).

Cart-mounted welding transformer, steel welding table, protective screen
sheet, electrode holder and cables. Local: width X, front +Z, base y=0.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_welding_post"


def build():
    m = C.Model(ASSET_ID, "Arc welding post with screen and transformer",
                ["mat_metal", "mat_metal_dark", "mat_paint_green",
                 "mat_rust", "mat_rubber", "mat_paint_yellow"])
    metal = m.part("metal", "mat_metal")
    dark = m.part("dark", "mat_metal_dark")
    green = m.part("green", "mat_paint_green")
    rust = m.part("rust", "mat_rust")
    rubber = m.part("rubber", "mat_rubber")
    yellow = m.part("yellow", "mat_paint_yellow")

    # welding table (left, centre x=-0.55)
    m.box_bounds(metal, -1.10, 0.00, 0.80, 0.90, -0.40, 0.40, tile=2.0)
    for lx in (-1.06, -0.04):
        for lz in (-0.36, 0.36):
            m.box_bounds(dark, lx - 0.035, lx + 0.035, 0.0, 0.80,
                         lz - 0.035, lz + 0.035, tile=2.0)
    m.box_bounds(dark, -1.06, -0.04, 0.20, 0.26, -0.36, 0.36, tile=2.0)
    # protective screen sheet at the table back (faded rust)
    m.box_bounds(rust, -1.10, 0.08, 0.95, 1.86, -0.46, -0.42, tile=2.0)
    for sx in (-1.08, 0.06):
        m.box_bounds(dark, sx - 0.035, sx + 0.035, 0.0, 1.90,
                     -0.47, -0.40, tile=2.0)
    # welding transformer cart (right, centre x=0.62)
    m.box_bounds(green, 0.34, 0.98, 0.18, 0.80, -0.36, 0.30, tile=2.0)
    m.box_bounds(dark, 0.30, 1.02, 0.14, 0.20, -0.40, 0.34, tile=2.0)
    m.box_bounds(dark, 0.98, 1.03, 0.55, 0.62, -0.30, 0.30, tile=2.0)
    for wx in (0.42, 0.90):
        for wz in (-0.30, 0.24):
            m.cylinder(rubber, (wx, 0.08, wz - 0.04),
                       (wx, 0.08, wz + 0.04), 0.085, seg=6, tile=1.0)
    # handle, current dial and terminals
    m.beam(dark, (0.40, 0.80, -0.32), (0.92, 0.80, -0.32), 0.05)
    m.cylinder(metal, (0.62, 0.62, 0.30), (0.62, 0.62, 0.36), 0.10,
               seg=6, tile=1.0)
    m.box_bounds(metal, 0.40, 0.50, 0.72, 0.80, 0.30, 0.36, tile=1.0)
    m.box_bounds(metal, 0.82, 0.92, 0.72, 0.80, 0.30, 0.36, tile=1.0)
    # cables: transformer -> table edge, and transformer -> ground clamp
    m.tube(rubber, [(0.40, 0.78, 0.32), (0.20, 0.55, 0.50),
                    (0.02, 0.82, 0.42)], 0.028, seg=3)
    m.tube(rubber, [(0.86, 0.70, 0.32), (0.95, 0.30, 0.50),
                    (0.80, 0.06, 0.52)], 0.024, seg=3)
    # electrode holder on the table
    m.box_bounds(yellow, -0.72, -0.48, 0.90, 0.96, 0.02, 0.10, tile=1.0)

    m.collider((-0.50, 0.55, 0.0), (0.62, 0.55, 0.42),
               "welding table")
    m.collider((0.66, 0.45, 0.0), (0.36, 0.45, 0.36),
               "welding transformer cart")
    m.origin_note = "base y=0; table at -X, transformer cart at +X, screen -Z"
    m.placement = {"size_m": [2.1, 1.86, 0.9]}
    m.notes = "Welding station; 2 box colliders (table + transformer)."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
