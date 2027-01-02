"""Build bv3_unloading - loading dock / ramp 8x12x3 with canopy (T-011).

Raised platform 8x7 m at y=1.15 with a 5 m ramp down to ground, side
railings, 4 canopy posts and a corrugated roof at 3 m, sign
"ПОГРУЗКА-РАЗГРУЗКА".  Local: x -4..4, z -6..6 (ramp toward +Z).
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_unloading"


def build():
    m = C.Model(ASSET_ID, "Loading dock 8x12x3 with ramp and canopy",
                ["mat_concrete", "mat_concrete_dark", "mat_concrete_light",
                 "mat_corr_rust", "mat_metal", "mat_roof_rust",
                 "mat_sign_dark", "mat_sign_white", "mat_sign_yellow"])
    concrete = m.part("platform", "mat_concrete")
    edges = m.part("edges", "mat_concrete_light")
    ramp = m.part("ramp", "mat_concrete_dark")
    corr = m.part("canopy_corrugated", "mat_corr_rust")
    metal = m.part("canopy_frame", "mat_metal")
    roof = m.part("canopy_roof", "mat_roof_rust")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    # platform x -4..4, z -6..1, top y=1.15
    m.box_bounds(concrete, -4.0, 4.0, 0.0, 1.15, -6.0, 1.0)
    m.box_bounds(edges, -4.06, 4.06, 1.15, 1.22, -6.06, 1.06)
    m.collider((0.0, 0.58, -2.5), (4.0, 0.58, 3.5), "loading platform")
    # ramp from z=1 y=1.15 to z=6 y=0
    dy, dz = -1.15, 5.0
    ez = C.vnorm((0.0, dy, dz))
    ex = (1.0, 0.0, 0.0)
    ey = C.vcross(ez, ex)
    m.box_oriented(ramp, (0.0, 0.55, 3.5), (7.8, 0.18, 5.25), ex, ey, ez,
                   tile=4.0)
    m.collider((0.0, 0.45, 3.5), (3.9, 0.45, 2.5), "ramp (approx)")
    # side railings on platform (x=+-4 - skip east? both)
    m.railing(metal, 4.0, -6.0, 4.0, 1.0, 1.2, height=1.0, spacing=2.3)
    m.railing(metal, -4.0, -6.0, -4.0, 1.0, 1.2, height=1.0, spacing=2.3)
    # canopy posts at corners (x +-3.8, z -5.8, 0.9)
    for px in (-3.8, 3.8):
        for pz in (-5.8, 0.9):
            m.box_bounds(metal, px - 0.1, px + 0.1, 0.0, 3.0, pz - 0.1, pz + 0.1)
            m.collider((px, 1.5, pz), (0.12, 1.5, 0.12), "canopy post")
    # beams + mono-pitch roof from rear 3.1 to front 2.85
    for pz in (-5.8, 0.9):
        m.box_bounds(metal, -4.1, 4.1, 2.86, 3.02, pz - 0.08, pz + 0.08)
    ez2 = C.vnorm((0.0, 0.28, 6.9))
    ey2 = C.vcross(ez2, ex)
    m.collider((0.0, 3.08, -2.45), (4.2, 0.2, 3.6), "canopy roof")
    m.box_oriented(roof, (0.0, 3.08, -2.45), (8.4, 0.14, 7.2), ex, ey2, ez2,
                   tile=4.0)
    # low corrugated back/side upstand 0.6 m on platform edge
    m.box_bounds(corr, -4.0, 4.0, 1.22, 1.9, -6.08, -5.98, tile=4.0)
    m.box_bounds(corr, -4.08, -3.98, 1.22, 1.8, -5.8, 0.8, tile=4.0)
    m.box_bounds(corr, 3.98, 4.08, 1.22, 1.8, -5.8, 0.8, tile=4.0)

    # T-019: «ПОГРУЗКА-РАЗГРУЗКА» on the canopy front-beam fascia (beam face
    # z=0.98, y 2.86..3.02), «РАЗГРУЗКА» on the back upstand outer face
    # z=-6.08; the old signs floated 9..70 cm off the geometry.
    m.sign(signs_dark, signs_yellow, "ПОГРУЗКА-РАЗГРУЗКА", (0.0, 2.92, 1.04),
           3.6, 0.30, yaw=0)
    m.sign(signs_dark, signs_white, "РАЗГРУЗКА", (0.0, 1.56, -6.14),
           2.2, 0.34, yaw=180)

    m.origin_note = "base y=0, x -4..4, z -6..6; ramp descends toward +Z"
    m.placement = {"size_m": [8.0, 3.0, 12.0], "platform_y": 1.15,
                   "ramp": {"z": [1.0, 6.0], "y": [1.15, 0.0]},
                   "canopy_roof_y": 3.1}
    m.notes = "Ramp/platform/post colliders; railings decorative."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
