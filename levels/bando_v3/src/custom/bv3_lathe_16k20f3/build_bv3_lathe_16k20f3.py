"""Build bv3_lathe_16k20f3 - CNC lathe 16K20F3 with "Elektronika NTs-31" stand (T-022).

Larger guarded CNC turning centre (3.7x2.26x1.65 m) with sliding guard
window, visible chuck/tailstock through the opening, cable conduit and a
separate operator console with dark screen and keypad.
Local: +X machine length (headstock -X), +Y up, +Z operator/front.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_lathe_16k20f3"


def build():
    m = C.Model(ASSET_ID, "CNC lathe 16K20F3 with NTs-31 control stand",
                ["mat_paint_green", "mat_metal", "mat_metal_dark",
                 "mat_glass_dark", "mat_rust", "mat_paint_yellow"])
    paint = m.part("paint", "mat_paint_green")
    metal = m.part("metal", "mat_metal")
    dark = m.part("dark", "mat_metal_dark")
    glass = m.part("glass", "mat_glass_dark")
    rust = m.part("rust", "mat_rust")
    yellow = m.part("yellow", "mat_paint_yellow")

    # heavy base + chip conveyor lip
    m.box_bounds(dark, -1.85, 1.85, 0.0, 0.18, -1.12, 1.12, tile=2.0)
    m.box_bounds(dark, -1.60, 1.55, 0.18, 0.34, -1.02, 1.02, tile=2.0)
    # main enclosure body (paint) with window opening left for headstock/chuck
    m.box_bounds(paint, -1.82, 1.82, 0.34, 1.66, -1.10, -0.55, tile=2.0)
    m.box_bounds(paint, -1.82, -0.95, 0.34, 1.66, -0.55, 1.02, tile=2.0)
    m.box_bounds(paint, 0.95, 1.82, 0.34, 1.66, -0.55, 1.02, tile=2.0)
    m.box_bounds(paint, -0.95, 0.95, 1.38, 1.66, -0.55, 1.02, tile=2.0)
    m.box_bounds(paint, -0.95, 0.95, 0.34, 0.85, -0.55, 1.02, tile=2.0)
    # sliding guard doors with dark window panes
    m.box_bounds(dark, -0.92, 0.02, 0.87, 1.36, 0.96, 1.04, tile=2.0)
    m.box_bounds(dark, 0.04, 0.92, 0.87, 1.36, 0.94, 1.02, tile=2.0)
    m.box_bounds(glass, -0.84, -0.10, 0.98, 1.26, 1.04, 1.06, tile=2.0)
    m.box_bounds(glass, 0.12, 0.84, 0.98, 1.26, 1.02, 1.04, tile=2.0)
    # handles on doors
    m.box_bounds(yellow, -0.16, -0.10, 0.95, 1.18, 1.07, 1.10, tile=2.0)
    m.box_bounds(yellow, 0.10, 0.16, 0.95, 1.18, 1.05, 1.08, tile=2.0)
    # spindle nose + chuck visible in left opening
    m.cylinder(metal, (-0.95, 1.10, 0.10), (-0.72, 1.10, 0.10), 0.21,
               seg=8, tile=2.0)
    m.cylinder(dark, (-0.72, 1.10, 0.10), (-0.64, 1.10, 0.10), 0.08,
               seg=6, tile=2.0)
    # tailstock inside enclosure (seen through right window)
    m.box_bounds(metal, 0.20, 0.68, 0.88, 1.20, -0.10, 0.30, tile=2.0)
    m.cylinder(metal, (0.68, 1.05, 0.10), (0.86, 1.05, 0.10), 0.04,
               seg=4, tile=2.0)
    # warning stripe + coolant tank + rear cabinet
    m.box_bounds(yellow, -1.80, 1.80, 0.34, 0.42, -1.14, -1.10, tile=2.0)
    m.box_bounds(rust, -1.55, -0.90, 0.12, 0.34, 0.98, 1.12, tile=2.0)
    # control stand (separate operator console in front-right)
    m.box_bounds(dark, 1.15, 1.75, 0.0, 0.10, 1.08, 1.62, tile=2.0)
    m.box_bounds(paint, 1.28, 1.62, 0.10, 0.95, 1.20, 1.52, tile=2.0)
    m.box_bounds(dark, 1.24, 1.66, 0.95, 1.55, 1.12, 1.58, tile=2.0)
    m.box_bounds(glass, 1.24, 1.66, 1.12, 1.46, 1.58, 1.60, tile=2.0)
    m.box_bounds(metal, 1.30, 1.60, 0.99, 1.10, 1.58, 1.62, tile=2.0)
    for k in range(4):
        m.box_bounds(yellow, 1.30 + k * 0.075, 1.35 + k * 0.075,
                     0.80, 0.90, 1.52, 1.56, tile=2.0)
    # cable conduit from stand to machine base
    m.beam(dark, (1.42, 1.00, 1.24), (1.30, 0.42, 0.90), 0.09)

    m.collider((0.0, 0.83, 0.0), (1.86, 0.83, 1.14), "CNC lathe 16K20F3 body")
    m.collider((1.45, 0.78, 1.36), (0.31, 0.78, 0.28),
               "CNC control stand")
    m.origin_note = "base y=0; +X bed axis, headstock -X, control stand front-right"
    m.placement = {"size_m": [3.7, 2.26, 1.65]}
    m.notes = "Hero CNC lathe; 2 tight box colliders (body + operator stand)."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
