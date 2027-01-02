"""Build bv3_zil130 - Soviet ZIL-130 flatbed truck 6.68x2.5x2.44 (T-023).

Low-poly recognizable silhouette: conventional cab + hood + grille, flatbed
with drop sides, 4 wheels with dual rear tyres. Front +Z; origin base y=0.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_zil130"


def _wheel(m, part, x0, x1, z, r, seg=8):
    m.cylinder(part, (x0, r, z), (x1, r, z), r, seg=seg, caps=True,
               tile=1.5)


def build():
    m = C.Model(ASSET_ID, "ZIL-130 flatbed truck 6.68x2.5x2.44",
                ["mat_paint_blue", "mat_metal", "mat_glass_dark",
                 "mat_rubber"])
    body = m.part("body", "mat_paint_blue")
    metal = m.part("metal", "mat_metal")
    glass = m.part("glass", "mat_glass_dark")
    rubber = m.part("rubber", "mat_rubber")

    # chassis frame + bumpers + grille
    m.box_bounds(metal, -0.90, 0.90, 0.52, 0.78, -3.25, 3.15, tile=2.0)
    m.box_bounds(metal, -1.20, 1.20, 0.48, 0.72, 3.15, 3.33, tile=1.5)
    m.box_bounds(metal, -1.15, 1.15, 0.62, 0.86, -3.34, -3.18, tile=1.5)
    # hood, grille, front fenders
    m.box_bounds(body, -0.78, 0.78, 0.95, 1.72, 1.72, 3.18, tile=2.0)
    m.box_bounds(metal, -0.62, 0.62, 0.98, 1.62, 3.18, 3.24, tile=1.5)
    for x0, x1 in ((-1.18, -0.78), (0.78, 1.18)):
        m.box_bounds(body, x0, x1, 0.98, 1.16, 1.95, 3.15, tile=2.0)
    # cab + roof + glazing
    m.box_bounds(body, -1.15, 1.15, 0.86, 2.34, 0.18, 1.72, tile=2.0)
    m.box_bounds(body, -1.18, 1.18, 2.34, 2.44, 0.26, 1.64, tile=2.0)
    m.box_bounds(glass, -1.00, 1.00, 1.72, 2.24, 1.72, 1.765, tile=1.5)
    for x0, x1 in ((-1.195, -1.15), (1.15, 1.195)):
        m.box_bounds(glass, x0, x1, 1.62, 2.18, 0.50, 1.50, tile=1.5)
    # flatbed deck, drop sides, tailgate, headboard
    m.box_bounds(metal, -1.24, 1.24, 0.98, 1.12, -3.25, 0.02, tile=2.0)
    for x0, x1 in ((-1.24, -1.14), (1.14, 1.24)):
        m.box_bounds(body, x0, x1, 1.12, 1.78, -3.22, 0.00, tile=2.0)
    m.box_bounds(body, -1.20, 1.20, 1.12, 1.78, -3.24, -3.14, tile=2.0)
    m.box_bounds(body, -1.20, 1.20, 1.12, 1.66, -0.06, 0.04, tile=2.0)
    # wheels: front single, rear dual-width
    _wheel(m, rubber, -1.16, -0.86, 2.35, 0.52)
    _wheel(m, rubber, 0.86, 1.16, 2.35, 0.52)
    _wheel(m, rubber, -1.28, -0.78, -1.95, 0.52)
    _wheel(m, rubber, 0.78, 1.28, -1.95, 0.52)

    m.collider((0.0, 1.45, 1.70), (1.18, 0.95, 1.65), "zil cab and hood")
    m.collider((0.0, 1.27, -1.60), (1.25, 0.77, 1.70), "zil flatbed")
    m.origin_note = "base y=0, front +Z, x -1.28..1.28, z -3.34..3.34"
    m.placement = {"size_m": [2.56, 2.44, 6.68], "front": "+Z",
                   "wheel_radius_m": 0.52}
    m.notes = ("ZIL-130 flatbed truck; two box colliders (cab/hood, flatbed); "
               "wheels decorative under body.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
