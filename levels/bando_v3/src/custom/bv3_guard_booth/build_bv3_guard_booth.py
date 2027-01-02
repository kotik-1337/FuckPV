"""Build bv3_guard_booth - 3x3x2.8 guard booth with window, door, signs "ГСМ"."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_guard_booth"
H = 2.8


def build():
    m = C.Model(ASSET_ID, "Guard booth 3x3x2.8 with window, door, signs",
                ["mat_wood_dark", "mat_brick", "mat_concrete_dark",
                 "mat_roof_rust", "mat_glass_dark", "mat_rust",
                 "mat_metal", "mat_sign_dark", "mat_sign_white",
                 "mat_sign_yellow"])
    walls = m.part("walls", "mat_wood_dark")
    plinth = m.part("plinth", "mat_concrete_dark")
    roof = m.part("roof", "mat_roof_rust")
    glass = m.part("windows", "mat_glass_dark")
    door = m.part("door", "mat_rust")
    metal = m.part("metal", "mat_metal")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    hx = hz = 1.5
    holes = [(-1.35, -0.35, 0.0, 2.05)]
    m.wall_z(walls, hz, -hx, hx, 0.0, H - 0.2, 0.18, holes=holes)
    m.wall_z(walls, -hz, -hx, hx, 0.0, H - 0.2, 0.18)
    m.wall_x(walls, -hx, -hz, hz, 0.0, H - 0.2, 0.18)
    m.wall_x(walls, hx, -hz, hz, 0.0, H - 0.2, 0.18)
    m.colliders_wall_z(hz, -hx, hx, 0.0, H - 0.2, 0.18, holes)
    m.colliders_wall_z(-hz, -hx, hx, 0.0, H - 0.2, 0.18)
    m.colliders_wall_x(-hx, -hz, hz, 0.0, H - 0.2, 0.18)
    m.colliders_wall_x(hx, -hz, hz, 0.0, H - 0.2, 0.18)
    m.box_bounds(plinth, -1.55, 1.55, 0.0, 0.25, -1.55, 1.55)
    m.box_bounds(plinth, -1.4, 1.4, -0.05, 0.05, -1.4, 1.4)
    m.box_bounds(roof, -1.7, 1.7, H - 0.2, H, -1.7, 1.7)
    m.collider((0.0, H - 0.1, 0.0), (1.7, 0.1, 1.7), "booth roof")
    # window on south facade (outer wall face at hz+0.09)
    m.box_bounds(glass, 0.15, 1.2, 1.2, 2.0, hz + 0.10, hz + 0.17)
    m.box_bounds(metal, 0.05, 1.3, 1.1, 1.2, hz + 0.09, hz + 0.21)
    m.box_bounds(metal, 0.05, 1.3, 2.0, 2.1, hz + 0.09, hz + 0.21)
    # door open leaf (swung outward)
    m.box_bounds(door, -1.35, -1.27, 0.05, 2.0, hz + 0.10, hz + 1.05)
    m.box_bounds(metal, -1.42, -0.28, 2.02, 2.12, hz + 0.09, hz + 0.21)
    # small stove pipe on roof
    m.cylinder(metal, (0.9, H, -0.8), (0.9, H + 0.65, -0.8), 0.07, seg=6)

    m.sign(signs_dark, signs_white, "ПОСТОРОННИМ ВХОД ВОСПРЕЩЁН",
           (0.0, 2.36, hz + 0.20), 2.4, 0.34, yaw=0, thickness=0.04,
           text_offset=0.02)
    m.sign(signs_dark, signs_yellow, "НЕ КУРИТЬ!", (-0.85, 1.9, hz + 0.20),
           1.2, 0.32, yaw=0, thickness=0.04, text_offset=0.02)

    m.origin_note = "base y=0, centred x=z=0; door/window on +Z"
    m.placement = {"size_m": [3.0, 2.8, 3.0], "door": [-0.85, 0.0, hz],
                   "window": [0.68, 1.6, hz]}
    m.notes = "Hollow shell with flyable door 1.0x2.05; walls/roof colliders."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
