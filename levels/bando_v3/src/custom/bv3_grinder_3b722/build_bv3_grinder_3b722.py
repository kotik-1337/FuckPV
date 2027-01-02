"""Build bv3_grinder_3b722 - surface grinding machine 3B722 (3.3x2.0x2.29 m, T-022).

Heavy base, reciprocating table, rear column, wheel head with grinding wheel
and guard, hydraulic tank, control panel with handwheels.
Local: +X table travel, +Y up, +Z operator/front.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_grinder_3b722"


def build():
    m = C.Model(ASSET_ID, "Surface grinder 3B722 3.3x2.0x2.29",
                ["mat_paint_green", "mat_metal", "mat_metal_dark",
                 "mat_rust"])
    paint = m.part("paint", "mat_paint_green")
    metal = m.part("metal", "mat_metal")
    dark = m.part("dark", "mat_metal_dark")
    rust = m.part("rust", "mat_rust")

    # base bed + hydraulic recess
    m.box_bounds(dark, -1.60, 1.60, 0.0, 0.22, -0.95, 0.95, tile=2.0)
    m.box_bounds(paint, -1.52, 1.48, 0.22, 0.62, -0.86, 0.86, tile=2.0)
    # long work table on ways with end guards
    m.box_bounds(metal, -1.36, 1.36, 0.62, 0.88, -0.42, 0.38, tile=2.0)
    m.box_bounds(dark, -1.48, -1.36, 0.62, 0.92, -0.46, 0.44, tile=2.0)
    m.box_bounds(dark, 1.36, 1.48, 0.62, 0.92, -0.46, 0.44, tile=2.0)
    m.box_bounds(metal, -1.16, 1.16, 0.88, 0.95, -0.20, 0.36, tile=2.0)
    # column at the rear
    m.box_bounds(paint, -1.10, 0.55, 0.62, 2.24, -0.92, -0.46, tile=2.0)
    m.box_bounds(dark, -1.02, 0.47, 2.24, 2.29, -0.88, -0.50, tile=2.0)
    # wheel head on vertical ways + grinding wheel with guard
    m.box_bounds(paint, 0.58, 1.04, 0.90, 1.54, -0.82, -0.10, tile=2.0)
    m.box_bounds(dark, 0.62, 1.00, 1.54, 1.66, -0.74, -0.18, tile=2.0)
    m.cylinder(metal, (0.80, 1.12, 0.12), (0.80, 1.12, 0.34), 0.28,
               seg=8, tile=2.0)
    m.box_bounds(paint, 0.58, 1.04, 1.34, 1.68, -0.12, 0.28, tile=2.0)
    # hydraulic tank / pump cabinet on the left side
    m.box_bounds(rust, -1.52, -1.02, 0.22, 0.86, 0.38, 0.90, tile=2.0)
    m.cylinder(metal, (-1.28, 0.86, 0.64), (-1.28, 0.98, 0.64), 0.14,
               seg=6, tile=2.0)
    # control panel + handwheels on front
    m.box_bounds(dark, 0.22, 0.62, 1.28, 1.56, 0.82, 0.96, tile=2.0)
    m.box_bounds(metal, 0.27, 0.57, 1.34, 1.48, 0.96, 0.98, tile=2.0)
    m.cylinder(metal, (1.42, 0.78, 0.40), (1.52, 0.78, 0.40), 0.12,
               seg=6, tile=2.0)
    m.cylinder(metal, (-0.20, 0.96, 0.98), (-0.20, 0.96, 1.06), 0.13,
               seg=6, tile=2.0)
    m.cylinder(metal, (0.55, 1.24, -0.02), (0.55, 1.24, 0.08), 0.10,
               seg=6, tile=2.0)

    m.collider((0.0, 0.52, 0.0), (1.58, 0.52, 0.94), "grinder 3B722 bed")
    m.collider((-0.28, 1.58, -0.68), (0.84, 0.68, 0.25),
               "grinder 3B722 column")
    m.origin_note = "base y=0; column at -Z, table along X, operator +Z"
    m.placement = {"size_m": [3.3, 2.0, 2.29]}
    m.notes = "Hero surface grinder; 2 tight box colliders (bed + column)."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
