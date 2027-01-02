"""Build bv3_rail_tank - 60 m3 railway tank car 12x2.8x3.2 (T-011).

Tank D2.8 x 10.4 m on a flat frame with two bogies (8 wheels), dome hatch,
side ladder, handrails, brake wheel; signs "ГСМ", "ОГНЕОПАСНО".
Axis along X, rail level y=0, tank axis y=1.75.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_rail_tank"


def build():
    m = C.Model(ASSET_ID, "Railway tank car 12x2.8x3.2 (60 m3) on bogies",
                ["mat_metal", "mat_metal_dark", "mat_rust", "mat_roof_rust",
                 "mat_metal_light", "mat_rubber", "mat_sign_dark",
                 "mat_sign_yellow", "mat_sign_red"])
    tank = m.part("tank_body", "mat_roof_rust")
    tank_bands = m.part("tank_bands", "mat_metal")
    frame = m.part("frame", "mat_metal_dark")
    bogies = m.part("bogies", "mat_metal")
    wheels = m.part("wheels", "mat_metal_light")
    rust = m.part("rust_details", "mat_rust")
    ladder = m.part("ladder_handrails", "mat_metal")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")
    signs_red = m.part("signs_red", "mat_sign_red")

    # tank: D2.8 (r=1.4) x 10.4 along X at y=1.75
    ty, tr, tx = 1.75, 1.4, 5.2
    m.cylinder(tank, (-tx, ty, 0), (tx, ty, 0), tr, tr, seg=14, caps=True,
               tile=4.0)
    # end domes (tapered short cylinders)
    for sgn in (-1.0, 1.0):
        m.cylinder(tank, (sgn * tx, ty, 0), (sgn * (tx + 0.55), ty, 0),
                   1.27, 0.85, seg=14, caps=True, tile=4.0)
    # bands
    for bx in (-4.2, -2.0, 2.0, 4.2):
        m.cylinder(tank_bands, (bx - 0.06, ty, 0), (bx + 0.06, ty, 0),
                   tr + 0.03, tr + 0.03, seg=14, caps=False)
    # dome hatch on top (y ~ 3.15..3.35)
    m.cylinder(tank_bands, (0.0, ty + tr - 0.05, 0.0), (0.0, ty + tr + 0.28, 0.0),
               0.42, 0.36, seg=10, caps=True)
    m.cylinder(rust, (0.0, ty + tr + 0.28, 0.0), (0.0, ty + tr + 0.38, 0.0),
               0.38, 0.30, seg=10, caps=True)
    # frame flat car 12 x 2.6, deck y 0.85..1.05; tank lowered between beams
    m.box_bounds(frame, -6.0, 6.0, 0.85, 1.05, -1.3, -1.05)
    m.box_bounds(frame, -6.0, 6.0, 0.85, 1.05, 1.05, 1.3)
    for bx in (-5.2, -3.4, 3.4, 5.2):
        m.box_bounds(frame, bx - 0.18, bx + 0.18, 0.9, 1.1, -1.3, 1.3)
    # saddles
    for sx in (-3.6, 3.6):
        m.box_bounds(frame, sx - 0.25, sx + 0.25, 0.95, 1.55, -1.25, 1.25)
    # couplers
    for sgn in (-1.0, 1.0):
        m.box_bounds(frame, sgn * 6.0, sgn * 6.35, 0.82, 1.0, -0.16, 0.16)
    # bogies: 2 per car at x=+-4.2, each 2 axles (4 wheels), wheel r=0.42
    for bx in (-4.2, 4.2):
        m.box_bounds(bogies, bx - 1.25, bx + 1.25, 0.58, 0.88, -0.9, 0.9)
        for ax in (-0.78, 0.78):
            m.cylinder(bogies, (bx + ax, 0.44, -1.0), (bx + ax, 0.44, 1.0),
                       0.16, seg=6)
            for wz in (-0.78, 0.78):
                m.cylinder(wheels, (bx + ax, 0.42, wz - 0.07),
                           (bx + ax, 0.42, wz + 0.07), 0.42, seg=12,
                           caps=True, tile=1.0)
    # side ladder + handrail on +Z side near end
    m.ladder(ladder, 4.3, 1.48, 1.0, 3.0, width=0.5, facing="z")
    m.cylinder(ladder, (-1.0, ty + tr + 0.1, 0.9), (1.0, ty + tr + 0.1, 0.9),
               0.035, seg=4)
    m.cylinder(ladder, (-1.0, ty + tr + 0.1, 0.9), (-1.0, ty + 1.0, 0.9),
               0.035, seg=4)
    m.cylinder(ladder, (1.0, ty + tr + 0.1, 0.9), (1.0, ty + 1.0, 0.9),
               0.035, seg=4)
    # brake wheel at east end
    m.cylinder(rust, (6.35, 1.35, 0.0), (6.45, 1.35, 0.0), 0.28, 0.28, seg=10)

    # T-019: narrower plates follow the D2.8 tank curve (less edge gap)
    m.sign(signs_dark, signs_yellow, "ГСМ", (-2.5, 2.5, 1.43), 1.0, 0.45,
           yaw=0, thickness=0.04, text_offset=0.02)
    m.sign(signs_dark, signs_yellow, "ОГНЕОПАСНО", (2.0, 2.5, 1.43),
           1.3, 0.36, yaw=0, thickness=0.04, text_offset=0.02)
    m.collider((0.0, 2.1, 0.0), (5.6, 1.25, 1.4), "rail tank body")
    m.collider((0.0, 0.55, 0.0), (4.6, 0.55, 1.1), "rail tank bogies/frame")

    m.origin_note = "rail level y=0, tank along X (-6..6), centred z=0"
    m.placement = {"length_m": 12.0, "width_m": 2.8, "height_m": 3.35,
                   "tank_axis_y": ty, "tank_diameter_m": 2.8,
                   "bogie_x": [-4.2, 4.2]}
    m.notes = "Rail vehicle decor; bottom y=0 for rail level; 2 box colliders."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
