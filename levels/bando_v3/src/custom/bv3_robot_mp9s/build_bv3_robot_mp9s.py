"""Build bv3_robot_mp9s - pneumatic robot manipulator MP-9S (T-022).

Compact Soviet pneumatic pick-and-place robot (~0.55 m reach, 0.62 m tall):
bolted base, pedestal column, shoulder joint, arm + forearm, wrist, two-finger
gripper, pneumatic cylinders and hoses. Local: front +Z, base y=0.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_robot_mp9s"


def build():
    m = C.Model(ASSET_ID, "Pneumatic robot manipulator MP-9S",
                ["mat_paint_blue", "mat_metal", "mat_metal_dark",
                 "mat_rubber", "mat_paint_yellow"])
    paint = m.part("paint", "mat_paint_blue")
    metal = m.part("metal", "mat_metal")
    dark = m.part("dark", "mat_metal_dark")
    rubber = m.part("rubber", "mat_rubber")
    yellow = m.part("yellow", "mat_paint_yellow")

    # bolted base plate + pedestal
    m.box_bounds(dark, -0.24, 0.24, 0.0, 0.06, -0.24, 0.24, tile=1.0)
    m.box_bounds(paint, -0.16, 0.16, 0.06, 0.34, -0.16, 0.16, tile=1.0)
    m.cylinder(metal, (0.0, 0.34, 0.0), (0.0, 0.44, 0.0), 0.11,
               seg=8, tile=1.0)
    # upper arm (rises forward/up), forearm (reaches forward/down)
    m.beam(paint, (0.0, 0.42, 0.0), (0.0, 0.56, 0.26), 0.10, 0.10)
    m.beam(paint, (0.0, 0.56, 0.26), (0.0, 0.46, 0.54), 0.075, 0.075)
    m.cylinder(metal, (-0.065, 0.56, 0.26), (0.065, 0.56, 0.26), 0.065,
               seg=6, tile=1.0)
    # wrist + gripper fingers
    m.box_bounds(dark, -0.055, 0.055, 0.40, 0.47, 0.51, 0.60, tile=1.0)
    m.box_bounds(metal, -0.085, -0.050, 0.28, 0.42, 0.55, 0.60, tile=1.0)
    m.box_bounds(metal, 0.050, 0.085, 0.28, 0.42, 0.55, 0.60, tile=1.0)
    # pneumatic cylinders on the arm + junction box on pedestal
    m.cylinder(metal, (0.085, 0.44, 0.06), (0.085, 0.55, 0.22), 0.035,
               seg=6, tile=1.0)
    m.cylinder(metal, (-0.085, 0.50, 0.26), (-0.085, 0.42, 0.45), 0.03,
               seg=6, tile=1.0)
    m.box_bounds(yellow, -0.20, -0.13, 0.12, 0.30, -0.10, 0.08, tile=1.0)
    m.box_bounds(dark, 0.13, 0.20, 0.14, 0.28, -0.08, 0.08, tile=1.0)
    # hoses (two short flexible tubes)
    m.tube(rubber, [(-0.17, 0.32, 0.02), (-0.12, 0.42, 0.12),
                    (0.0, 0.50, 0.20)], 0.016, seg=3)
    m.tube(rubber, [(0.16, 0.30, 0.0), (0.12, 0.44, 0.14),
                    (0.04, 0.55, 0.25)], 0.016, seg=3)

    m.collider((0.0, 0.20, 0.0), (0.24, 0.20, 0.24), "robot MP-9S base")
    m.origin_note = "base y=0; arm reaches +Z; operator side -X/+X"
    m.placement = {"size_m": [0.42, 0.42, 0.62], "reach_m": 0.6}
    m.notes = "Compact pneumatic manipulator next to press KD2120; base only collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
