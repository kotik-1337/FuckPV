"""Build bv3_bench - wooden park bench 1.5x0.5x0.8 (T-011)."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_bench"


def build():
    m = C.Model(ASSET_ID, "Wooden bench 1.5x0.5x0.8 with concrete legs",
                ["mat_wood_grey", "mat_wood_dark", "mat_concrete",
                 "mat_metal"])
    seat = m.part("seat", "mat_wood_grey")
    back = m.part("backrest", "mat_wood_dark")
    legs = m.part("legs", "mat_concrete")
    metal = m.part("metal", "mat_metal")

    # seat slats 1.5 x 0.45 at y 0.42..0.47
    for i in range(3):
        z0 = -0.22 + i * 0.15
        m.box_bounds(seat, -0.75, 0.75, 0.42, 0.47, z0, z0 + 0.12, tile=1.0)
    # backrest slats tilted slightly backward (toward -Z)
    for i in range(2):
        y0 = 0.58 + i * 0.16
        ez = C.vnorm((0.0, 0.34, -0.08))
        ey = C.vcross(ez, (1.0, 0.0, 0.0))
        m.box_oriented(back, (0.0, y0 + 0.06, -0.23 - i * 0.03),
                       (1.5, 0.035, 0.12), (1.0, 0.0, 0.0), ey, ez, tile=1.0)
    # two concrete legs blocks at x=+-0.6
    for lx in (-0.6, 0.6):
        m.box_bounds(legs, lx - 0.08, lx + 0.08, 0.0, 0.42, -0.22, 0.22)
        m.box_bounds(legs, lx - 0.06, lx + 0.06, 0.42, 0.8, -0.28, -0.22)
    m.collider((0.0, 0.42, 0.0), (0.75, 0.42, 0.26), "bench")
    m.origin_note = "base y=0, centred x=z=0; backrest on -Z side, seat faces +Z"
    m.placement = {"size_m": [1.5, 0.8, 0.5]}
    m.notes = "Simple low-poly bench; one box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
