"""Build bv3_rubble_heap - collapsed concrete/slate/brick rubble heap (T-022).

Irregular pile ~4.8 x 3.0 x 1.8 m built from rotated concrete blocks, slabs,
slate sheets, bricks and bent rebar, so it never reads as a clean cone.
Local: base y=0, centred x=z=0.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_rubble_heap"


def _axes(deg):
    a = math.radians(float(deg))
    c, s = math.cos(a), math.sin(a)
    # level yaw convention: ex=(c,0,s), ey=(0,1,0), ez=(-s,0,c)
    return (c, 0.0, s), (0.0, 1.0, 0.0), (-s, 0.0, c)


def build():
    m = C.Model(ASSET_ID, "Rubble heap 4.8x3.0x1.8",
                ["mat_concrete", "mat_concrete_dark", "mat_brick_soot",
                 "mat_roof_rust"])
    concrete = m.part("concrete", "mat_concrete")
    dark = m.part("dark", "mat_concrete_dark")
    brick = m.part("brick", "mat_brick_soot")
    slate = m.part("slate", "mat_roof_rust")

    # main mound: three overlapping tilted blocks
    ex, ey, ez = _axes(12.0)
    m.box_oriented(concrete, (0.0, 0.42, 0.0), (3.4, 0.62, 2.3), ex, ey, ez,
                   tile=2.0)
    ex, ey, ez = _axes(-24.0)
    m.box_oriented(dark, (-0.35, 0.86, 0.25), (2.3, 0.55, 1.7), ex, ey, ez,
                   tile=2.0)
    ex, ey, ez = _axes(38.0)
    m.box_oriented(concrete, (0.55, 1.16, -0.20), (1.5, 0.50, 1.15), ex, ey,
                   ez, tile=2.0)
    # leaning concrete slabs at the edges
    ex, ey, ez = _axes(68.0)
    m.box_oriented(dark, (1.55, 0.55, 0.55), (2.1, 0.14, 1.15), ex, ey, ez,
                   tile=2.0)
    ex, ey, ez = _axes(-58.0)
    m.box_oriented(dark, (-1.50, 0.42, -0.35), (1.8, 0.14, 1.0), ex, ey, ez,
                   tile=2.0)
    # slate sheets sticking out of the pile
    ex, ey, ez = _axes(25.0)
    m.box_oriented(slate, (0.9, 1.30, 0.55), (1.7, 0.05, 1.05), ex, ey, ez,
                   tile=2.0)
    ex, ey, ez = _axes(-35.0)
    m.box_oriented(slate, (-0.95, 0.80, 1.20), (1.35, 0.05, 0.95), ex, ey,
                   ez, tile=2.0)
    # brick chunks around the foot
    for (bx, by, bz, yaw) in ((-1.85, 0.10, 0.85, 20.0),
                              (-1.65, 0.10, 1.15, -15.0),
                              (1.80, 0.10, -0.90, 35.0),
                              (0.20, 0.10, 1.42, 5.0),
                              (-0.55, 0.18, 1.38, -25.0),
                              (1.25, 0.16, 1.28, 48.0)):
        ex, ey, ez = _axes(yaw)
        m.box_oriented(brick, (bx, by + 0.07, bz), (0.28, 0.13, 0.15),
                       ex, ey, ez, tile=1.0)
    # bent rebar rods
    m.beam(dark, (-1.4, 0.35, 1.0), (-0.2, 1.55, 0.35), 0.035)
    m.beam(dark, (0.4, 0.95, -0.5), (1.7, 1.55, -0.15), 0.03)
    m.beam(dark, (-0.7, 1.30, 0.10), (-1.5, 1.60, 0.85), 0.028)

    m.collider((0.0, 0.68, 0.0), (2.15, 0.68, 1.32), "rubble pile")
    m.origin_note = "base y=0, irregular heap over x -2.3..2.3, z -1.5..1.5"
    m.placement = {"size_m": [4.8, 3.0, 1.8]}
    m.notes = "Reusable rubble heap; main collider matches the mound footprint."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
