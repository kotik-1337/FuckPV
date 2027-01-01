"""Build bv3_mine_cart - VG-4.5 mine cart 3.35x1.35x1.55 m (T-011)."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_mine_cart"


def build():
    m = C.Model(ASSET_ID, "Mine cart VG-4.5 3.35x1.35x1.55 m",
                ["mat_metal", "mat_metal_dark", "mat_rust",
                 "mat_rust_light", "mat_rubber"])
    tub = m.part("tub", "mat_rust")
    frame = m.part("frame", "mat_metal_dark")
    wheels = m.part("wheels", "mat_metal")
    couplings = m.part("couplings", "mat_rust_light")

    # frame y 0.52..0.72, length 2.8, width 1.1
    m.box_bounds(frame, -1.4, 1.4, 0.52, 0.72, -0.55, 0.55)
    for zz in (-0.55, 0.55):
        m.box_bounds(frame, -1.4, 1.4, 0.72, 0.86, zz - 0.05, zz + 0.05)
    # tub: lower body 2.5 x 1.0, flared top 2.7 x 1.3, y 0.86..1.5
    m.box_bounds(tub, -1.25, 1.25, 0.86, 1.22, -0.5, 0.5)
    # sloped sides as thin oriented boxes
    for sgn in (-1.0, 1.0):
        ez = C.vnorm((0.0, 0.28, sgn * 0.15))
        ey = C.vcross(ez, (1.0, 0.0, 0.0))
        m.box_oriented(tub, (0.0, 1.36, sgn * 0.575), (2.5, 0.06, 0.4),
                       (1.0, 0.0, 0.0), ey, ez)
        ez2 = C.vnorm((0.0, 0.28, sgn * 0.15))
        m.box_oriented(tub, (0.0, 1.36, sgn * 0.575), (2.5, 0.06, 0.4),
                       (1.0, 0.0, 0.0), ey, ez2)
    # end walls flared
    for sgn in (-1.0, 1.0):
        ez = C.vnorm((sgn * 0.12, 0.28, 0.0))
        ey = C.vcross(ez, (0.0, 0.0, 1.0))
        m.box_oriented(tub, (sgn * 1.3, 1.36, 0.0), (0.06, 1.25, 0.4),
                       ey, (0.0, 0.0, 1.0), ez)
    # top rim
    m.box_bounds(frame, -1.42, 1.42, 1.48, 1.56, -0.68, 0.68)
    # wheels: 4, radius 0.28, axle along Z at x=+-0.85, y=0.28
    for wx in (-0.85, 0.85):
        m.cylinder(frame, (wx, 0.3, -0.62), (wx, 0.3, 0.62), 0.08, seg=6)
        for wz in (-0.58, 0.58):
            m.cylinder(wheels, (wx, 0.28, wz - 0.06), (wx, 0.28, wz + 0.06),
                       0.28, seg=10, caps=True, tile=1.0)
    # couplings at both ends (overall 3.35 m)
    for sgn in (-1.0, 1.0):
        m.box_bounds(couplings, sgn * 1.4, sgn * 1.675, 0.6, 0.78,
                     -0.12, 0.12)
        m.collider((sgn * 1.54, 0.69, 0.0), (0.14, 0.09, 0.12), "coupling")
    m.collider((0.0, 0.8, 0.0), (1.4, 0.78, 0.68), "mine cart body")

    m.origin_note = "base y=0, centred x=z=0; length along X (3.35 m with couplings)"
    m.placement = {"size_m": [3.35, 1.55, 1.35], "gauge_m": 0.6,
                   "wheel_r_m": 0.28}
    m.notes = "One main box collider + couplings; wheels visual."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
