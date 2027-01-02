"""Build bv3_gas_cylinders - rack of four 40 l gas cylinders (T-022).

Three blue oxygen cylinders and one rust propane cylinder in a small steel
cradle with chain bar. Local: width X, front +Z, base y=0.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_gas_cylinders"


def build():
    m = C.Model(ASSET_ID, "Oxygen cylinder rack (4 x 40 l)",
                ["mat_paint_blue", "mat_metal_dark"])
    blue = m.part("oxygen", "mat_paint_blue")
    dark = m.part("dark", "mat_metal_dark")

    xs = (-0.42, -0.14, 0.14, 0.42)
    for cx in xs:
        # body cylinder + shoulder cap + valve
        m.cylinder(blue, (cx, 0.12, 0.0), (cx, 1.30, 0.0), 0.105,
                   seg=8, tile=1.0)
        m.cylinder(blue, (cx, 1.30, 0.0), (cx, 1.40, 0.0), 0.065,
                   seg=6, tile=1.0)
        m.cylinder(dark, (cx, 1.40, 0.0), (cx, 1.48, 0.0), 0.030,
                   seg=5, tile=1.0)
        m.box_bounds(dark, cx - 0.04, cx + 0.04, 1.38, 1.52,
                     -0.04, 0.04, tile=1.0)
    # cradle base + two posts + chain rail
    m.box_bounds(dark, -0.58, 0.58, 0.02, 0.10, -0.22, 0.22, tile=1.0)
    for px in (-0.56, 0.56):
        m.box_bounds(dark, px - 0.035, px + 0.035, 0.10, 1.02,
                     -0.20, -0.13, tile=2.0)
        m.box_bounds(dark, px - 0.035, px + 0.035, 0.10, 1.02,
                     0.13, 0.20, tile=2.0)
    m.box_bounds(dark, -0.60, 0.60, 0.98, 1.04, -0.20, 0.20, tile=2.0)
    m.box_bounds(dark, -0.55, 0.55, 0.86, 0.90, 0.15, 0.19, tile=2.0)

    m.collider((0.0, 0.78, 0.0), (0.60, 0.78, 0.24), "gas cylinder cluster")
    m.origin_note = "base y=0; 4 cylinders along X; front +Z"
    m.placement = {"size_m": [1.2, 0.5, 1.55]}
    m.notes = "Oxygen cylinder cluster; one box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
