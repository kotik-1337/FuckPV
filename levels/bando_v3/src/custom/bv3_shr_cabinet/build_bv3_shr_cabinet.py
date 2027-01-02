"""Build bv3_shr_cabinet - street distribution cabinet ShR11 0.8x0.4x1.6 (T-023).

Steel cabinet on a concrete pedestal with two doors, rain canopy and a high
vent grille; front +Z. Sign plate is added as an atlas decal in the zone.
Local: width X -0.48..0.48, depth Z -0.28..0.30, origin base y=0.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_shr_cabinet"


def build():
    m = C.Model(ASSET_ID, "Street distribution cabinet ShR11 0.8x0.4x1.6",
                ["mat_concrete", "mat_metal", "mat_metal_dark"])
    base = m.part("base", "mat_concrete")
    body = m.part("body", "mat_metal")
    dark = m.part("doors", "mat_metal_dark")

    m.box_bounds(base, -0.48, 0.48, 0.0, 0.34, -0.28, 0.28, tile=1.5)
    m.box_bounds(body, -0.40, 0.40, 0.34, 1.94, -0.20, 0.20, tile=2.0)
    # two door leaves on the front face
    for x0, x1 in ((-0.37, -0.02), (0.02, 0.37)):
        m.box_bounds(dark, x0, x1, 0.42, 1.88, 0.20, 0.235, tile=1.5)
    # rain canopy + vent grille + hinges
    m.box_bounds(dark, -0.47, 0.47, 1.94, 2.01, -0.26, 0.32, tile=1.5)
    m.box_bounds(dark, -0.30, 0.30, 1.80, 1.90, 0.235, 0.255, tile=1.0)
    for hx in (-0.42, 0.42):
        for hy in (0.62, 1.75):
            m.box_bounds(dark, hx - 0.03, hx + 0.03, hy - 0.06, hy + 0.06,
                         0.19, 0.24, tile=0.5)

    m.collider((0.0, 1.0, 0.0), (0.48, 1.0, 0.30), "shr cabinet")
    m.origin_note = "base y=0, front +Z (doors), x -0.48..0.48"
    m.placement = {"size_m": [0.96, 2.01, 0.60], "door_face": "+Z",
                   "sign_center": [0.0, 1.05, 0.24]}
    m.notes = "ShR11 street cabinet; one box collider; atlas plate in zone."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
