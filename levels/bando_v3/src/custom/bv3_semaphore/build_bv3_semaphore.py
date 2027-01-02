"""Build bv3_semaphore - railway two-wing semaphore h 10.9 m (T-023).

Concrete base, steel lattice-style mast, service platform, two weathered ochre
wings with counterweights, dark lenses (no lit/coloured emissive: overcast dusk,
PO T-016), ladder on the rear side. Front/side readable along the rail axis.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_semaphore"


def build():
    m = C.Model(ASSET_ID, "Railway two-wing semaphore h 10.9 m",
                ["mat_concrete", "mat_metal_dark", "mat_paint_yellow",
                 "mat_glass_dark"])
    base = m.part("base", "mat_concrete")
    metal = m.part("metal", "mat_metal_dark")
    wing = m.part("wings", "mat_paint_yellow")
    glass = m.part("lenses", "mat_glass_dark")

    m.box_bounds(base, -0.40, 0.40, 0.0, 0.55, -0.40, 0.40, tile=2.0)
    # mast (thicker base section + slim upper section)
    m.box_bounds(metal, -0.18, 0.18, 0.55, 3.20, -0.18, 0.18, tile=2.0)
    m.box_bounds(metal, -0.14, 0.14, 3.20, 9.40, -0.14, 0.14, tile=2.0)
    # service platform
    m.box_bounds(metal, -0.45, 0.45, 8.40, 8.52, -0.45, 0.45, tile=1.5)
    # brackets + two wings (arms) + counterweights
    for (y0, y1, cy0, cy1) in ((9.45, 9.80, 9.50, 9.75),
                               (8.62, 8.97, 8.67, 8.92)):
        m.box_bounds(metal, 0.14, 0.34, y0, y1, -0.10, 0.10, tile=1.5)
        m.box_bounds(wing, 0.15, 1.90, y0, y1, -0.04, 0.04, tile=2.0)
        m.box_bounds(metal, -0.45, -0.14, cy0, cy1, -0.06, 0.06, tile=1.5)
    # dark lens housings on the front (+Z) face of the mast
    for hy in (9.45, 8.62):
        m.box_bounds(metal, -0.12, 0.12, hy, hy + 0.42, 0.14, 0.22, tile=1.0)
        yc, xc = hy + 0.21, 0.0
        q = [(xc - 0.09, yc - 0.09, 0.225),
             (xc + 0.09, yc - 0.09, 0.225),
             (xc + 0.09, yc + 0.09, 0.225),
             (xc - 0.09, yc + 0.09, 0.225)]
        uv = [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)]
        m.quad(glass, q, uv)
    # rear ladder: two rails + 6 rungs
    for lx0, lx1 in ((-0.24, -0.19), (0.19, 0.24)):
        m.box_bounds(metal, lx0, lx1, 0.55, 8.40, -0.27, -0.22, tile=1.5)
    for i in range(6):
        ry = 1.2 + i * 1.20
        m.box_bounds(metal, -0.19, 0.19, ry - 0.025, ry + 0.025,
                     -0.29, -0.24, tile=1.0)

    m.collider((0.0, 0.275, 0.0), (0.40, 0.275, 0.40), "semaphore base")
    m.collider((0.0, 4.95, 0.0), (0.16, 4.45, 0.16), "semaphore mast")
    m.collider((1.02, 9.625, 0.0), (0.88, 0.175, 0.05), "semaphore wing upper")
    m.collider((1.02, 8.795, 0.0), (0.88, 0.175, 0.05), "semaphore wing lower")
    m.origin_note = "base y=0 at mast centre; wings extend +X; lenses face +Z"
    m.placement = {"size_m": [2.35, 10.94, 0.9], "wing_span_x": [0.15, 1.90],
                   "mast_x": 0.0}
    m.notes = ("Two-wing railway semaphore; weathered ochre wings in "
               "mat_paint_yellow (no red due to T-023 palette); lenses dark "
               "(unlit); colliders for base/mast/wings.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
