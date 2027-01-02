"""Build bv3_press_kd2120 - crank mechanical press KD2120 (0.97x1.05x1.79 m, T-022).

C-frame press: base, two uprights, crown with flywheel and motor, bolster
table and sliding ram. Local: front +Z, base y=0.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_press_kd2120"


def build():
    m = C.Model(ASSET_ID, "Crank press KD2120 0.97x1.05x1.79",
                ["mat_paint_yellow", "mat_metal", "mat_metal_dark",
                 "mat_paint_green"])
    paint = m.part("paint", "mat_paint_yellow")
    metal = m.part("metal", "mat_metal")
    dark = m.part("dark", "mat_metal_dark")
    green = m.part("green", "mat_paint_green")

    # base + lower bed
    m.box_bounds(dark, -0.48, 0.48, 0.0, 0.14, -0.50, 0.50, tile=2.0)
    m.box_bounds(paint, -0.46, 0.46, 0.14, 0.52, -0.48, 0.48, tile=2.0)
    # uprights and crown (C-frame opening faces the operator +Z)
    m.box_bounds(paint, -0.46, -0.26, 0.52, 1.58, -0.46, 0.34, tile=2.0)
    m.box_bounds(paint, 0.26, 0.46, 0.52, 1.58, -0.46, 0.34, tile=2.0)
    m.box_bounds(paint, -0.50, 0.50, 1.58, 1.80, -0.48, 0.38, tile=2.0)
    m.box_bounds(green, -0.44, 0.44, 0.52, 0.90, -0.44, -0.28, tile=2.0)
    # bolster table
    m.box_bounds(metal, -0.38, 0.38, 0.90, 1.04, -0.26, 0.36, tile=2.0)
    m.box_bounds(dark, -0.24, 0.24, 1.04, 1.10, 0.0, 0.26, tile=2.0)
    # ram + connecting rod
    m.box_bounds(metal, -0.19, 0.19, 1.28, 1.48, -0.10, 0.22, tile=2.0)
    m.box_bounds(dark, -0.07, 0.07, 1.48, 1.60, 0.02, 0.14, tile=2.0)
    # flywheel (left side) + motor + guard
    m.cylinder(paint, (-0.58, 1.46, -0.18), (-0.46, 1.46, -0.18), 0.33,
               seg=8, tile=2.0)
    m.cylinder(metal, (-0.62, 1.46, -0.18), (-0.58, 1.46, -0.18), 0.12,
               seg=6, tile=2.0)
    m.box_bounds(dark, 0.46, 0.62, 1.30, 1.66, -0.44, 0.02, tile=2.0)
    # pedal / control box at front base
    m.box_bounds(dark, -0.20, 0.20, 0.14, 0.30, 0.42, 0.58, tile=2.0)

    m.collider((0.0, 0.90, 0.0), (0.50, 0.90, 0.46), "press KD2120 body")
    m.origin_note = "base y=0; C-frame opening faces +Z operator side"
    m.placement = {"size_m": [0.97, 1.05, 1.79]}
    m.notes = "Press in the robot cell; one body box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
