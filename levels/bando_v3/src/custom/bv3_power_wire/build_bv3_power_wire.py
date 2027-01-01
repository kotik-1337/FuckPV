"""Build bv3_power_wire - sagging 110 kV wire span 60 m (decor, no collider).

3 phase wires (z -2.8, 0, +2.8, end y=14.1, sag 1.8 m) + 1 ground wire
(z=0, end y=19.1, sag 1.2 m), spanning x -30..30 to match bv3_power_pole.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_power_wire"


def catenary_points(x0, x1, y_end, sag, z, n=8):
    pts = []
    for i in range(n + 1):
        t = i / n
        x = x0 + (x1 - x0) * t
        # parabola sag
        y = y_end - sag * 4.0 * t * (1.0 - t)
        pts.append((x, y, z))
    return pts


def build():
    m = C.Model(ASSET_ID, "Sagging 110 kV wire span 60 m (3 phases + ground wire)",
                ["mat_plain_dark", "mat_metal_dark"])
    wires = m.part("wires", "mat_plain_dark")
    ground = m.part("ground_wire", "mat_metal_dark")

    for zz in (-2.8, 0.0, 2.8):
        m.tube(wires, catenary_points(-30.0, 30.0, 14.1, 1.8, zz), 0.035,
               seg=4)
    m.tube(ground, catenary_points(-30.0, 30.0, 19.1, 1.2, 0.0), 0.03,
           seg=4)
    m.origin_note = "x -30..30 along X, end attachments at x=+-30"
    m.placement = {"span_m": 60.0, "phase_z": [-2.8, 0.0, 2.8],
                   "end_y": 14.1, "sag_m": 1.8, "ground_y": 19.1,
                   "colliders": 0}
    m.notes = "Pure decor; no colliders. Place between poles spaced 60 m along X."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
