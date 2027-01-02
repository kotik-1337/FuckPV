"""Build bv3_heat_pipe - 30 m heat main module (2 insulated pipes D0.5, h 1.2).

Repeat 4x = 120 m.  Pipes along X at z=+-0.55, centre y=1.2, r=0.25, support
posts + concrete footings every 3 m, insulation bands, one guard sign
"ОСТОРОЖНО" (optional).  Local: x -15..15.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_heat_pipe"
LEN = 30.0
HALF = LEN * 0.5


def build():
    m = C.Model(ASSET_ID, "Heat main module 30 m: 2 insulated pipes D0.5 on supports h=1.2",
                ["mat_metal_light", "mat_roof_rust", "mat_metal",
                 "mat_concrete", "mat_rust"])
    pipes = m.part("pipes_insulated", "mat_metal_light")
    bands = m.part("insulation_bands", "mat_roof_rust")
    supports = m.part("supports", "mat_metal")
    foot = m.part("footings", "mat_concrete")
    valves = m.part("valves", "mat_rust")

    for zz in (-0.55, 0.55):
        m.cylinder(pipes, (-HALF, 1.2, zz), (HALF, 1.2, zz), 0.25, seg=8,
                   caps=True, tile=2.0)
        for bx in range(-12, 13, 3):
            m.cylinder(bands, (bx - 0.08, 1.2, zz), (bx + 0.08, 1.2, zz),
                       0.27, seg=8, caps=True, tile=2.0)
    # supports every 3 m
    for px in range(-15, 16, 3):
        m.box_bounds(foot, px - 0.25, px + 0.25, 0.0, 0.25, -0.95, 0.95,
                     tile=2.0)
        for zz in (-0.55, 0.55):
            m.box_bounds(supports, px - 0.08, px + 0.08, 0.25, 1.0,
                         zz - 0.08, zz + 0.08)
        m.box_bounds(supports, px - 0.09, px + 0.09, 0.92, 1.04,
                     -0.85, 0.85)
        m.box_bounds(supports, px - 0.06, px + 0.43, 0.98, 1.34,
                     -0.75, 0.75)
    # expansion valve box at x=0
    m.box_bounds(valves, -0.5, 0.5, 0.9, 2.2, -0.95, 0.95)
    m.cylinder(valves, (0.0, 1.7, 0.0), (0.0, 2.1, 0.0), 0.16, seg=8)
    m.collider((0.0, 0.75, 0.0), (HALF, 0.75, 0.85), "heat main (approx)")
    m.origin_note = "x -15..15 along X, z -0.95..0.95; repeat every 30 m"
    m.placement = {"module_length_m": LEN, "repeat_for_120m": 4,
                   "height_m": 1.45, "pipe_d_m": 0.5}
    m.notes = "One long box collider; repeat 4x to get 120 m."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
