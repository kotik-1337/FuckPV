"""Build bv3_gms - fuel depot pump house 6x4x3 with pipes and signs."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_gms"
X0, X1 = -3.0, 3.0
Z0, Z1 = -2.0, 2.0
H = 3.0
WT = 0.3


def build():
    m = C.Model(ASSET_ID, "Fuel depot pump house 6x4x3 with pipes and fire-safety signs",
                ["mat_brick", "mat_concrete", "mat_concrete_dark",
                 "mat_roof_rust", "mat_metal", "mat_rust", "mat_paint_yellow",
                 "mat_sign_dark", "mat_sign_white", "mat_sign_yellow",
                 "mat_sign_red"])
    walls = m.part("walls", "mat_brick")
    plinth = m.part("plinth", "mat_concrete_dark")
    roof = m.part("roof", "mat_roof_rust")
    door = m.part("door", "mat_metal")
    pipes = m.part("pipes", "mat_rust")
    valves = m.part("valves", "mat_paint_yellow")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")
    signs_red = m.part("signs_red", "mat_sign_red")

    holes = [(0.5, 2.5, 0.0, 2.1)]  # door 2.0x2.1 on south (+Z), not centered
    m.wall_x(walls, X0, Z0, Z1, 0.0, H, WT)
    m.wall_x(walls, X1, Z0, Z1, 0.0, H, WT)
    m.wall_z(walls, Z1, X0, X1, 0.0, H, WT, holes=holes)
    m.wall_z(walls, Z0, X0, X1, 0.0, H, WT)
    m.colliders_wall_x(X0, Z0, Z1, 0.0, H, WT)
    m.colliders_wall_x(X1, Z0, Z1, 0.0, H, WT)
    m.colliders_wall_z(Z1, X0, X1, 0.0, H, WT, holes)
    m.colliders_wall_z(Z0, X0, X1, 0.0, H, WT)
    m.box_bounds(plinth, X0 - 0.05, X1 + 0.05, 0.0, 0.45, Z0 - 0.05, Z1 + 0.05)
    m.box_bounds(plinth, X0 + WT, X1 - WT, -0.05, 0.05, Z0 + WT, Z1 - WT)
    m.box_bounds(roof, X0 - 0.25, X1 + 0.25, H, H + 0.2, Z0 - 0.25, Z1 + 0.25)
    m.collider((0.0, H + 0.1, 0.0), (3.2, 0.15, 2.2), "gms roof")
    # open steel door leaf + frame on the outer south face (+0.15)
    m.box_bounds(door, 2.5, 2.58, 0.05, 2.05, Z1 + 0.16, Z1 + 1.75)
    m.box_bounds(door, 0.42, 0.5, 0.0, 2.15, Z1 + 0.15, Z1 + 0.29)
    m.box_bounds(door, 2.5, 2.58, 0.0, 2.15, Z1 + 0.15, Z1 + 0.29)
    # external pipes: two lines leaving the west wall, elbows down
    for zz, yy in ((-0.8, 1.2), (0.2, 1.8)):
        m.cylinder(pipes, (X0 - 0.02, yy, zz), (X0 - 1.6, yy, zz), 0.12,
                   seg=8)
        m.cylinder(pipes, (X0 - 1.6, yy, zz), (X0 - 1.6, 0.0, zz), 0.12,
                   seg=8)
        m.cylinder(valves, (X0 - 0.9, yy, zz), (X0 - 0.75, yy, zz), 0.17,
                   seg=8)
    # vent pipe on roof
    m.cylinder(pipes, (-1.8, H + 0.2, -1.0), (-1.8, H + 1.0, -1.0), 0.12,
               seg=6)

    # T-019: flush on wall outer faces (south Z1+0.15, west X0-0.15, east X1+0.15)
    m.sign(signs_dark, signs_white, "ГСМ — ОГНЕОПАСНО", (0.0, 2.62, Z1 + 0.21),
           3.2, 0.5, yaw=0)
    m.sign(signs_dark, signs_yellow, "НЕ КУРИТЬ!", (-1.6, 1.75, Z1 + 0.21),
           1.6, 0.36, yaw=0)
    m.sign(signs_dark, signs_white, "СКЛАД ГОРЮЧЕГО", (X0 - 0.21, 2.3, 0.0),
           2.6, 0.42, yaw=-90)
    m.sign(signs_dark, signs_yellow, "ОГНЕОПАСНО", (X1 + 0.21, 2.2, 0.0),
           2.0, 0.4, yaw=90)

    m.origin_note = "base y=0, centred x=z=0; door on +Z at x 0.5..2.5"
    m.placement = {"size_m": [6.0, 3.0, 4.0], "door": [1.5, 0.0, Z1],
                   "pipes_exit_west": True}
    m.notes = "Door opening 2.0x2.1 flyable; pipes decorative."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
