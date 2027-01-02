"""Build bv3_tp - transformer substation TP No.4 7.2x7.2x4.2 (T-023 rework).

T-023: enlarged to the research-20 P1 module 7.2x7.2x4.2 with a real fly-in
interior: two TM transformers along the north wall, a 4-cell KSO-10
switchgear row on the east wall, a wall-mounted 0.4 kV panel on the west
wall, a floor cable channel, roof bushings, louvres and a cold ceiling lamp.
Door hole 1.4x2.1 on the south (+Z) facade; all colliders follow visible
geometry. Signs remain wall-attached OFL mesh plates (no red plates).
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_tp"
X0, X1 = -3.6, 3.6
Z0, Z1 = -3.6, 3.6
H = 4.2
WT = 0.35


def build():
    m = C.Model(ASSET_ID, "Transformer substation TP No.4 7.2x7.2x4.2 brick",
                ["mat_brick", "mat_brick_soot", "mat_concrete",
                 "mat_concrete_dark", "mat_roof_rust", "mat_metal",
                 "mat_metal_dark", "mat_rust", "mat_glass_dark",
                 "mat_cold_lamp", "mat_sign_dark", "mat_sign_white",
                 "mat_sign_yellow"])
    walls = m.part("walls", "mat_brick")
    plinth = m.part("plinth", "mat_concrete_dark")
    roof = m.part("roof", "mat_roof_rust")
    door = m.part("door", "mat_rust")
    frame = m.part("door_frame", "mat_metal")
    cables = m.part("cables_bushings", "mat_metal_dark")
    transformer = m.part("transformers", "mat_metal")
    switchgear = m.part("switchgear", "mat_metal_dark")
    panel = m.part("lv_panel", "mat_metal")
    lamps = m.part("lamp", "mat_cold_lamp")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    holes = [(-0.7, 0.7, 0.0, 2.1)]
    m.wall_x(walls, X0, Z0, Z1, 0.0, H, WT)
    m.wall_x(walls, X1, Z0, Z1, 0.0, H, WT)
    m.wall_z(walls, Z1, X0, X1, 0.0, H, WT, holes=holes)
    m.wall_z(walls, Z0, X0, X1, 0.0, H, WT)
    m.colliders_wall_x(X0, Z0, Z1, 0.0, H, WT)
    m.colliders_wall_x(X1, Z0, Z1, 0.0, H, WT)
    m.colliders_wall_z(Z1, X0, X1, 0.0, H, WT, holes)
    m.colliders_wall_z(Z0, X0, X1, 0.0, H, WT)
    # exterior plinth skirt + interior floor slab (top y=0.05)
    m.box_bounds(plinth, X0 - 0.18, X1 + 0.18, 0.0, 0.5, Z1 + 0.12, Z1 + 0.20)
    m.box_bounds(plinth, X0 - 0.18, X1 + 0.18, 0.0, 0.5, Z0 - 0.20, Z0 - 0.12)
    m.box_bounds(plinth, X0 - 0.20, X0 - 0.12, 0.0, 0.5, Z0, Z1)
    m.box_bounds(plinth, X1 + 0.12, X1 + 0.20, 0.0, 0.5, Z0, Z1)
    m.box_bounds(plinth, X0 + WT, X1 - WT, -0.05, 0.05, Z0 + WT, Z1 - WT)
    m.box_bounds(roof, X0 - 0.30, X1 + 0.30, H, H + 0.22, Z0 - 0.30, Z1 + 0.30)
    m.collider((0.0, H + 0.11, 0.0), (3.9, 0.11, 3.9), "tp roof")
    # door frame + ajar rust leaf on the outer south face
    for fx in (-0.78, 0.78):
        m.box_bounds(frame, fx - 0.08, fx + 0.08, 0.0, 2.18,
                     Z1 + 0.175, Z1 + 0.31)
    m.box_bounds(frame, -0.78, 0.78, 2.10, 2.22, Z1 + 0.175, Z1 + 0.31)
    m.box_bounds(door, 0.70, 0.78, 0.05, 2.05, Z1 + 0.18, Z1 + 1.25)
    # louvre vents on west/east walls
    for sx in (X0 - 0.20, X1 + 0.16):
        m.box_bounds(cables, sx, sx + 0.04, 2.80, 3.50, -1.2, 1.2)
    # roof cable bushings (3) + lightning rods
    for bx in (-1.4, 0.0, 1.4):
        m.cylinder(cables, (bx, H + 0.22, -2.6), (bx, H + 0.78, -2.6), 0.09,
                   seg=6, caps=True, tile=1.0)
    # two TM-250/1000 transformers along the north wall
    for tx in (-2.1, 2.1):
        m.box_bounds(transformer, tx - 0.95, tx + 0.95, 0.05, 0.30,
                     -3.10, -1.60, tile=3.0)
        m.box_bounds(transformer, tx - 1.00, tx + 1.00, 0.30, 2.05,
                     -3.10, -1.60, tile=3.0)
        m.box_bounds(transformer, tx - 0.90, tx + 0.90, 2.05, 2.25,
                     -3.00, -1.70, tile=3.0)
        for bx in (-0.55, 0.0, 0.55):
            m.cylinder(cables, (tx + bx, 2.25, -2.35),
                       (tx + bx, 2.68, -2.35), 0.09, seg=6, caps=True,
                       tile=1.0)
        m.collider((tx, 1.16, -2.35), (1.00, 1.16, 0.78),
                   "tp transformer %.0f" % tx)
    # KSO-10 switchgear row (4 cells) along the east wall
    for i in range(4):
        z0 = -0.60 + i * 0.80
        m.box_bounds(switchgear, 2.35, 3.25, 0.05, 2.25, z0, z0 + 0.80,
                     tile=2.0)
    m.collider((2.80, 1.15, 1.00), (0.45, 1.15, 1.65), "tp kso-10 row")
    # LV panel on the west wall
    m.box_bounds(panel, X0 + WT, X0 + WT + 0.40, 0.90, 2.10, 0.30, 1.70,
                 tile=2.0)
    m.collider((-3.05, 1.50, 1.00), (0.20, 0.60, 0.70), "tp lv panel")
    # floor cable channel cover (low decor, no collider)
    m.box_bounds(cables, -0.50, 0.50, 0.05, 0.09, -1.50, 2.80, tile=2.0)
    # cold ceiling lamp box (halo added in zone)
    m.box_bounds(lamps, -0.30, 0.30, 4.04, 4.12, 0.40, 0.70, tile=1.0)

    # T-019: flush on the wall outer face (Z1+0.175; plate face +0.06)
    ZS = Z1 + 0.235
    m.sign(signs_dark, signs_white, "ТП №4", (0.0, 3.60, ZS), 1.2,
           0.42, yaw=0, font="mono")
    m.sign(signs_dark, signs_yellow, "ВЫСОКОЕ НАПРЯЖЕНИЕ",
           (-2.15, 3.60, ZS), 1.9, 0.42, yaw=0)
    m.sign(signs_dark, signs_yellow, "НЕ ВЛЕЗАЙ — УБЬЁТ!",
           (2.25, 2.45, ZS), 1.6, 0.36, yaw=0)

    m.origin_note = "base y=0, centred x=z=0, 7.2x7.2; door on +Z front"
    m.placement = {"size_m": [7.2, H, 7.2], "door": [0.0, 0.0, Z1],
                   "interior": {"transformers": [[-2.1, 0.0, -2.35],
                                                 [2.1, 0.0, -2.35]],
                                "kso10_row": [2.8, 0.0, 1.0],
                                "lv_panel": [-3.05, 1.5, 1.0],
                                "lamp": [0.0, 4.08, 0.55]},
                   "transformer_top_y": H + 0.78}
    m.notes = ("T-023 rework: 7.2x7.2x4.2 substation with two transformers, "
               "KSO-10 row, 0.4 kV panel, cable channel, roof bushings and a "
               "cold lamp. Door opening 1.4x2.1 is flyable; colliders hug "
               "walls/roof/transformers/switchgear/panel.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
