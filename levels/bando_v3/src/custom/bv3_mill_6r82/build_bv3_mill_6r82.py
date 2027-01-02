"""Build bv3_mill_6r82 - horizontal console milling machine 6R82 (2.5x2.0x1.95 m, T-022).

Base plinth, column, knee, table with T-slots suggestion, overarm with arbor
support and arbor, motor, handwheels. Local: +X table travel, +Y up, +Z front.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_mill_6r82"


def build():
    m = C.Model(ASSET_ID, "Console milling machine 6R82 2.5x2.0x1.95",
                ["mat_paint_green", "mat_metal", "mat_metal_dark"])
    paint = m.part("paint", "mat_paint_green")
    metal = m.part("metal", "mat_metal")
    dark = m.part("dark", "mat_metal_dark")

    # base plinth
    m.box_bounds(dark, -1.10, 1.10, 0.0, 0.16, -0.95, 0.95, tile=2.0)
    # column at rear
    m.box_bounds(paint, -0.92, 0.92, 0.16, 1.94, -0.92, -0.34, tile=2.0)
    m.box_bounds(paint, -0.76, 0.76, 1.94, 2.02, -0.84, -0.42, tile=2.0)
    # overarm + arbor support
    m.box_bounds(metal, -0.16, 0.16, 1.68, 1.88, -0.92, 0.62, tile=2.0)
    m.box_bounds(dark, -0.14, 0.14, 0.92, 1.78, 0.50, 0.72, tile=2.0)
    # arbor + cutter head
    m.cylinder(metal, (-0.62, 1.28, 0.38), (0.62, 1.28, 0.38), 0.055,
               seg=6, tile=2.0)
    m.cylinder(metal, (-0.20, 1.28, 0.38), (0.20, 1.28, 0.38), 0.13,
               seg=8, tile=2.0)
    # knee on vertical ways
    m.box_bounds(paint, -0.42, 0.42, 0.32, 1.02, -0.48, 0.34, tile=2.0)
    m.box_bounds(metal, -0.50, 0.50, 0.42, 0.52, 0.02, 0.42, tile=2.0)
    # table
    m.box_bounds(metal, -0.70, 0.70, 1.00, 1.30, -0.14, 0.44, tile=2.0)
    m.box_bounds(dark, -0.62, 0.62, 1.30, 1.33, 0.02, 0.28, tile=2.0)
    # handwheels: table longitudinal (front), knee vertical (side), table cross
    m.cylinder(metal, (-0.86, 1.15, 0.30), (-0.94, 1.15, 0.30), 0.12,
               seg=6, tile=2.0)
    m.cylinder(metal, (0.42, 0.70, 0.10), (0.54, 0.70, 0.10), 0.13,
               seg=6, tile=2.0)
    m.cylinder(metal, (0.10, 1.16, 0.44), (0.10, 1.16, 0.52), 0.10,
               seg=6, tile=2.0)
    # motor housing + control box on column rear/side
    m.box_bounds(dark, -0.52, 0.52, 0.62, 1.34, -1.02, -0.92, tile=2.0)
    m.box_bounds(paint, 0.64, 0.98, 1.28, 1.66, -0.92, -0.60, tile=2.0)

    m.collider((0.0, 0.86, 0.0), (1.12, 0.86, 0.99), "mill 6R82 body")
    m.origin_note = "base y=0; column at -Z, table centred; operator side +Z"
    m.placement = {"size_m": [2.5, 2.0, 1.95]}
    m.notes = "Hero milling machine; one body box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
