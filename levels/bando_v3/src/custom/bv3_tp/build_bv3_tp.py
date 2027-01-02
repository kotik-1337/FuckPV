"""Build bv3_tp - transformer substation 6x4x3 brick with signs and bushings."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_tp"
X0, X1 = -3.0, 3.0
Z0, Z1 = -2.0, 2.0
H = 3.0
WT = 0.3


def build():
    m = C.Model(ASSET_ID, "Transformer substation TP No.4 6x4x3 brick",
                ["mat_brick", "mat_brick_soot", "mat_concrete",
                 "mat_concrete_dark", "mat_roof_rust", "mat_metal",
                 "mat_metal_dark", "mat_rust", "mat_glass_dark",
                 "mat_sign_dark", "mat_sign_white", "mat_sign_yellow",
                 "mat_sign_red"])
    walls = m.part("walls", "mat_brick")
    plinth = m.part("plinth", "mat_concrete_dark")
    roof = m.part("roof", "mat_roof_rust")
    door = m.part("door", "mat_rust")
    frame = m.part("door_frame", "mat_metal")
    cables = m.part("cables_bushings", "mat_metal_dark")
    box = m.part("transformer_box", "mat_metal")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")
    signs_red = m.part("signs_red", "mat_sign_red")

    holes = [(-0.7, 0.7, 0.0, 2.1)]
    m.wall_x(walls, X0, Z0, Z1, 0.0, H, WT)
    m.wall_x(walls, X1, Z0, Z1, 0.0, H, WT)
    m.wall_z(walls, Z1, X0, X1, 0.0, H, WT, holes=holes)
    m.wall_z(walls, Z0, X0, X1, 0.0, H, WT)
    m.colliders_wall_x(X0, Z0, Z1, 0.0, H, WT)
    m.colliders_wall_x(X1, Z0, Z1, 0.0, H, WT)
    m.colliders_wall_z(Z1, X0, X1, 0.0, H, WT, holes)
    m.colliders_wall_z(Z0, X0, X1, 0.0, H, WT)
    m.box_bounds(plinth, X0 - 0.05, X1 + 0.05, 0.0, 0.5, Z0 - 0.05, Z1 + 0.05)
    m.box_bounds(roof, X0 - 0.25, X1 + 0.25, H, H + 0.2, Z0 - 0.25, Z1 + 0.25)
    m.collider((0.0, H + 0.1, 0.0), (3.2, 0.15, 2.2), "tp roof")
    # floor slab inside (dark)
    m.box_bounds(plinth, X0 + WT, X1 - WT, -0.05, 0.05, Z0 + WT, Z1 - WT)
    # door leaf ajar + frame on the outer south face (+0.15)
    for fx in (-0.75, 0.75):
        m.box_bounds(frame, fx - 0.08, fx + 0.08, 0.0, 2.15, Z1 + 0.15,
                     Z1 + 0.28)
    m.box_bounds(frame, -0.75, 0.75, 2.1, 2.22, Z1 + 0.15, Z1 + 0.28)
    m.box_bounds(door, 0.75, 0.84, 0.05, 2.05, Z1 + 0.16, Z1 + 1.1)
    # vent louver on west wall + transformer unit on the roof
    m.box_bounds(cables, X0 - 0.04, X0 + 0.06, 1.6, 2.3, -1.2, 1.0)
    m.box_bounds(box, -1.4, 1.4, H + 0.2, H + 1.15, -1.1, 0.5)
    for bx in (-1.0, 0.0, 1.0):
        m.cylinder(cables, (bx, H + 1.15, -0.3), (bx, H + 1.55, -0.3), 0.09,
                   0.05, seg=6)
    for bx in (-1.2, 1.2):
        m.cylinder(cables, (bx, H + 0.2, -1.1), (bx, 0.0, -1.1), 0.04, seg=4)
    m.box_bounds(cables, X0 - 0.02, X0 + 0.04, 0.5, 3.0, 1.2, 1.32)

    # T-019: flush on the wall outer faces (Z1+0.15); one «ВЫСОКОЕ
    # НАПРЯЖЕНИЕ» plate only (the east duplicate is removed)
    m.sign(signs_dark, signs_white, "ТП №4", (0.0, 2.55, Z1 + 0.21), 1.2,
           0.42, yaw=0, font="mono")
    m.sign(signs_dark, signs_yellow, "ВЫСОКОЕ НАПРЯЖЕНИЕ",
           (-1.85, 2.35, Z1 + 0.21), 1.9, 0.42, yaw=0)
    m.sign(signs_dark, signs_yellow, "НЕ ВЛЕЗАЙ — УБЬЁТ!",
           (1.8, 1.45, Z1 + 0.21), 1.6, 0.36, yaw=0)

    m.origin_note = "base y=0, centred x=z=0; door on +Z front"
    m.placement = {"size_m": [6.0, 3.0, 4.0], "door": [0.0, 0.0, Z1],
                   "transformer_top_y": H + 1.15}
    m.notes = "Door opening 1.4x2.1 is flyable; walls/roof have colliders."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
