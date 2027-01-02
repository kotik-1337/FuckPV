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
                 "mat_rust", "mat_glass_dark", "mat_wood_dark",
                 "mat_rubber", "mat_cold_lamp", "mat_sign_dark",
                 "mat_sign_white", "mat_sign_yellow"])
    walls = m.part("walls", "mat_brick")
    plinth = m.part("plinth", "mat_concrete_dark")
    floor = m.part("floor", "mat_concrete")
    roof = m.part("roof", "mat_roof_rust")
    gate_closed = m.part("gate_closed", "mat_corr_rust")
    gate_open = m.part("gate_open", "mat_corr_rust")
    frame = m.part("gate_frames", "mat_metal")
    rust = m.part("rust", "mat_rust")
    windows = m.part("windows", "mat_glass_dark")
    furniture = m.part("furniture", "mat_wood_dark")
    rubber = m.part("rubber", "mat_rubber")
    lamps = m.part("lamps", "mat_cold_lamp")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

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

    # ---- T-023 bay interiors: workbenches, cabinets, rack, tyres, lamps.
    # Bay 1 (left, closed gate): workbench + wall shelf + cabinet
    m.box_bounds(furniture, -11.8, -9.6, 0.80, 0.86, -5.65, -5.12)
    for bx in (-11.75, -9.77):
        m.box_bounds(furniture, bx, bx + 0.12, 0.05, 0.80, -5.60, -5.17)
    m.box_bounds(furniture, -11.8, -10.2, 1.55, 1.60, -5.65, -5.30)
    m.box_bounds(frame, -8.2, -7.2, 0.05, 1.85, -5.65, -5.20)
    m.collider((-10.70, 0.45, -5.39), (1.10, 0.45, 0.28), "bay1 workbench")
    m.collider((-7.70, 0.95, -5.43), (0.50, 0.95, 0.24), "bay1 cabinet")
    # Bay 2 (middle): tool cabinet against the back wall (truck bay)
    m.box_bounds(frame, 2.4, 3.5, 0.05, 1.90, -5.65, -5.20)
    m.collider((2.95, 0.975, -5.43), (0.55, 0.95, 0.24), "bay2 cabinet")
    # Bay 3 (right, open gate): rack, tyre stack, workbench on the east wall
    m.box_bounds(furniture, 6.5, 9.5, 0.80, 0.86, -5.60, -5.15)
    m.box_bounds(furniture, 6.5, 9.5, 1.70, 1.76, -5.60, -5.15)
    for bx in (6.5, 9.40):
        m.box_bounds(furniture, bx, bx + 0.10, 0.05, 2.20, -5.60, -5.20)
    m.cylinder(rubber, (7.0, 0.05, -4.35), (7.0, 0.38, -4.35), 0.32,
               seg=8, caps=True, tile=1.5)
    m.box_bounds(furniture, 12.0, 12.6, 0.80, 0.86, -2.0, 0.5)
    for bz in (-1.95, 0.40):
        m.box_bounds(furniture, 12.08, 12.20, 0.05, 0.80, bz, bz + 0.10)
    m.collider((8.0, 1.10, -5.38), (1.55, 1.10, 0.28), "bay3 rack")
    m.collider((12.30, 0.45, -0.75), (0.32, 0.45, 1.28), "bay3 workbench")
    # hanging cold lamp boxes (halos added in zone)
    for lx in (-8.4, 0.0, 8.4):
        m.box_bounds(lamps, lx - 0.28, lx + 0.28, 5.52, 5.60, -0.12, 0.12)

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
                   "partition_doors_m": [1.6, 2.6],
                   "interior": {"bay1_workbench": [-10.7, 0.0, -5.4],
                                "bay2_cabinet": [2.95, 0.0, -5.4],
                                "bay3_rack": [8.0, 0.0, -5.4],
                                "bay3_workbench": [12.3, 0.0, -0.75],
                                "truck_slot": [0.0, 0.0, -1.0],
                                "lamps_y": 5.56}}
    m.notes = ("Hollow bays with partitions (doorways 2x2.6); bay 1 gate closed, "
               "bay 2 raised 2 m, bay 3 open leaf -> fly-in access. T-023: "
               "interior workbenches, cabinets, rack, tyres, cold lamp boxes; "
               "ZIL-130 truck parked in bay 2 (merged in zone); colliders by "
               "visible furniture.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
