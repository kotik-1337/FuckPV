"""Build bv3_tank_rgs - horizontal RGS tank D2.8 x 12 m on two saddles (T-011)."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_tank_rgs"


def build():
    m = C.Model(ASSET_ID, "Horizontal RGS tank D2.8x12 m on two saddles",
                ["mat_metal_light", "mat_metal", "mat_metal_dark",
                 "mat_rust", "mat_roof_rust", "mat_concrete",
                 "mat_concrete_dark", "mat_sign_dark", "mat_sign_red",
                 "mat_sign_yellow"])
    tank = m.part("tank_body", "mat_metal_light")
    bands = m.part("tank_bands", "mat_metal")
    saddles = m.part("saddles", "mat_concrete_dark")
    pipes = m.part("pipes", "mat_rust")
    metal = m.part("metal_parts", "mat_metal")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_red = m.part("signs_red", "mat_sign_red")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    ty, tr, tx = 2.0, 1.4, 6.0
    m.cylinder(tank, (-tx, ty, 0.0), (tx, ty, 0.0), tr, tr, seg=14,
               caps=True, tile=4.0)
    for sgn in (-1.0, 1.0):
        m.cylinder(tank, (sgn * tx, ty, 0.0), (sgn * (tx + 0.25), ty, 0.0),
                   1.2, 0.8, seg=14, caps=True)
    for bx in (-4.5, -1.5, 1.5, 4.5):
        m.cylinder(bands, (bx - 0.07, ty, 0.0), (bx + 0.07, ty, 0.0),
                   tr + 0.03, tr + 0.03, seg=14, caps=False)
    # two concrete saddles at x=+-3.5
    for sx in (-3.5, 3.5):
        m.box_bounds(saddles, sx - 0.45, sx + 0.45, 0.0, 0.75, -1.5, 1.5)
        m.box_bounds(saddles, sx - 0.35, sx + 0.35, 0.75, 1.1, -1.25, 1.25)
    # top manhole + vent pipe + outlet pipe with valve at west end
    m.cylinder(metal, (0.0, ty + tr - 0.05, 0.0), (0.0, ty + tr + 0.35, 0.0),
               0.42, 0.34, seg=10, caps=True)
    m.cylinder(pipes, (-tx - 0.1, 1.6, 0.0), (-tx - 1.1, 1.6, 0.0), 0.16,
               seg=8)
    m.cylinder(pipes, (-tx - 1.1, 1.6, 0.0), (-tx - 1.1, 0.0, 0.0), 0.16,
               seg=8)
    m.cylinder(metal, (-tx - 0.55, 1.6, 0.0), (-tx - 0.42, 1.6, 0.0), 0.22,
               seg=8)
    # ladder on south side
    m.ladder(metal, 2.0, 1.55, 0.9, 3.0, width=0.5, facing="z")
    m.collider((0.0, 2.0, 0.0), (6.0, 1.4, 1.4), "rgs tank")
    m.collider((-3.5, 0.4, 0.0), (0.45, 0.4, 1.5), "saddle 1")
    m.collider((3.5, 0.4, 0.0), (0.45, 0.4, 1.5), "saddle 2")

    m.sign(signs_dark, signs_yellow, "ГСМ", (-1.0, 2.2, 1.43), 1.1, 0.45,
           yaw=0, thickness=0.04, text_offset=0.02)
    m.sign(signs_dark, signs_yellow, "ОГНЕОПАСНО", (2.5, 2.2, 1.43), 1.8, 0.4,
           yaw=0, thickness=0.04, text_offset=0.02)

    m.origin_note = "base y=0, tank along X -6..6, axis y=2.0, z=0"
    m.placement = {"length_m": 12.0, "tank_axis_y": ty,
                   "tank_diameter_m": 2.8, "saddles_x": [-3.5, 3.5],
                   "top_y": ty + tr + 0.35}
    m.notes = "Horizontal tank on saddles; colliders tank + saddles."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
