"""Build bv3_autopark - motor pool 26x12x6 with 3 bays, gates 4x4 (T-011).

Brick 3-bay building with roof slab, open/closed gates (left closed, middle
raised 2 m, right open leaf), hollow bays with partitions, signs "АВТОПАРК",
"ВОРОТА НЕ ЗАКРЫВАТЬ".
Local: x -13..13, z -6..6, front +Z, h=6.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_autopark"
HX, HZ, H = 13.0, 6.0, 6.0
WT = 0.35
GATE_XS = (-8.3, 0.0, 8.3)


def build():
    m = C.Model(ASSET_ID, "Motor pool 26x12x6 with 3 bays and 4x4 gates",
                ["mat_brick", "mat_concrete", "mat_concrete_dark",
                 "mat_roof_rust", "mat_corr_rust", "mat_metal",
                 "mat_rust", "mat_glass_dark", "mat_sign_dark",
                 "mat_sign_white", "mat_sign_yellow", "mat_sign_red"])
    walls = m.part("walls", "mat_brick")
    plinth = m.part("plinth", "mat_concrete_dark")
    floor = m.part("floor", "mat_concrete")
    roof = m.part("roof", "mat_roof_rust")
    gate_closed = m.part("gate_closed", "mat_corr_rust")
    gate_open = m.part("gate_open", "mat_corr_rust")
    frame = m.part("gate_frames", "mat_metal")
    rust = m.part("rust", "mat_rust")
    windows = m.part("windows", "mat_glass_dark")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")
    signs_red = m.part("signs_red", "mat_sign_red")

    front_holes = [(gx - 2.0, gx + 2.0, 0.0, 4.0) for gx in GATE_XS]
    m.wall_z(walls, HZ, -HX, HX, 0.0, H, WT, holes=front_holes)
    m.wall_z(walls, -HZ, -HX, HX, 0.0, H, WT)
    m.wall_x(walls, -HX, -HZ, HZ, 0.0, H, WT)
    m.wall_x(walls, HX, -HZ, HZ, 0.0, H, WT)
    m.colliders_wall_z(HZ, -HX, HX, 0.0, H, WT, front_holes)
    m.colliders_wall_z(-HZ, -HX, HX, 0.0, H, WT)
    m.colliders_wall_x(-HX, -HZ, HZ, 0.0, H, WT)
    m.colliders_wall_x(HX, -HZ, HZ, 0.0, H, WT)
    m.box_bounds(floor, -HX + WT, HX - WT, -0.05, 0.05, -HZ + WT, HZ)
    m.box_bounds(plinth, -HX - 0.04, HX + 0.04, 0.0, 0.5, -HZ - 0.04,
                 HZ + 0.04)
    m.box_bounds(roof, -HX - 0.25, HX + 0.25, H, H + 0.22, -HZ - 0.25,
                 HZ + 0.25)
    m.box_bounds(roof, -HX - 0.15, HX + 0.15, H + 0.22, H + 0.42,
                 -HZ - 0.15, HZ + 0.15)
    m.collider((0.0, H + 0.2, 0.0), (HX + 0.25, 0.22, HZ + 0.25), "roof slab")
    # partitions between bays at x=-4.15, 4.15 with doorways 1.6x2.4
    for px in (-4.15, 4.15):
        m.wall_x(walls, px, -HZ + WT, HZ - WT, 0.0, H, 0.28,
                 holes=[(-1.0, 1.0, 0.0, 2.6)])
        m.colliders_wall_x(px, -HZ + WT, HZ - WT, 0.0, H, 0.28,
                           [(-1.0, 1.0, 0.0, 2.6)])
    # gates: bay 1 closed, bay 2 raised 2 m (opening 0..2), bay 3 open leaf
    # bay 1
    m.box_bounds(gate_closed, GATE_XS[0] - 2.0, GATE_XS[0] + 2.0, 0.08, 3.92,
                 HZ - 0.04, HZ + 0.04, tile=2.0)
    m.collider((GATE_XS[0], 2.0, HZ), (2.0, 2.0, 0.1), "closed gate bay 1")
    # bay 2 raised (visible under-gate opening 2 m)
    m.box_bounds(gate_closed, GATE_XS[1] - 2.0, GATE_XS[1] + 2.0, 2.0, 3.92,
                 HZ - 0.04, HZ + 0.04, tile=2.0)
    m.collider((GATE_XS[1], 3.0, HZ), (2.0, 1.0, 0.1), "raised gate bay 2")
    # bay 3 open leaf folded inward along partition
    m.box_bounds(gate_open, 4.4, 4.48, 0.1, 3.9, HZ - 4.0, HZ - 0.05, tile=2.0)
    # frames for all three gates
    for gx in GATE_XS:
        for fx in (gx - 2.05, gx + 2.05):
            m.box_bounds(frame, fx - 0.09, fx + 0.09, 0.0, 4.1, HZ - 0.08,
                         HZ + 0.1)
        m.box_bounds(frame, gx - 2.05, gx + 2.05, 4.0, 4.14, HZ - 0.08,
                     HZ + 0.1)
    # small high windows on outer side-wall faces (+-0.175 wall half-thickness)
    for wx in (-9.5, 9.5):
        m.box_bounds(windows, -HX - 0.27, -HX - 0.18, 3.6, 4.8, wx - 1.2,
                     wx + 1.2)
    for wz in (-3.0, 3.0):
        m.box_bounds(windows, HX + 0.18, HX + 0.27, 3.6, 4.8, wz - 1.2,
                     wz + 1.2)
        m.box_bounds(windows, -HX - 0.27, -HX - 0.18, 3.6, 4.8, wz - 1.2,
                     wz + 1.2)

    # T-019: flush on the south wall outer face (HZ+WT/2 = 6.175; +0.06)
    m.sign(signs_dark, signs_white, "АВТОПАРК", (0.0, 5.15, HZ + 0.235),
           4.2, 0.8, yaw=0, font="russo")
    m.sign(signs_dark, signs_yellow, "ВОРОТА НЕ ЗАКРЫВАТЬ",
           (GATE_XS[2], 4.48, HZ + 0.235), 2.4, 0.38, yaw=0)
    for i, gx in enumerate(GATE_XS, start=1):
        m.sign(signs_dark, signs_yellow, "БОКС %d" % i,
               (gx, 4.45, HZ + 0.235), 1.1, 0.3, yaw=0, thickness=0.04,
               text_offset=0.02)

    m.origin_note = "base y=0, centred x -13..13, z -6..6; gates on south (+Z)"
    m.placement = {"size_m": [26.0, H, 12.0],
                   "gates_x": list(GATE_XS), "gate_m": [4.0, 4.0],
                   "bays_open": [False, True, True],
                   "partition_doors_m": [1.6, 2.6]}
    m.notes = ("Hollow bays with partitions (doorways 2x2.6); bay 1 gate closed, "
               "bay 2 raised 2 m, bay 3 open leaf -> fly-in access.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
