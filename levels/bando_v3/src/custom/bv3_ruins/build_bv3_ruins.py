"""Build bv3_ruins - ruins of an old brick workshop 30x20x3-8 m (T-011).

Roof-less brick walls with window/door openings, jagged broken tops 3..8 m,
rebar stubs, interior rubble piles, signs "ОПАСНАЯ ЗОНА", "ПРОХОД ЗАПРЕЩЁН",
"БЕТОННЫЕ ИЗДЕЛИЯ".
Local: x -15..15, z -10..10.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_ruins"
WT = 0.45


def seg_x(m, part, x, z0, z1, h, holes=()):
    m.wall_x(part, x, z0, z1, 0.0, h, WT, holes=holes)
    m.colliders_wall_x(x, z0, z1, 0.0, h, WT, holes)


def seg_z(m, part, z, x0, x1, h, holes=()):
    m.wall_z(part, z, x0, x1, 0.0, h, WT, holes=holes)
    m.colliders_wall_z(z, x0, x1, 0.0, h, WT, holes)


def build():
    m = C.Model(ASSET_ID, "Ruins of old brick workshop 30x20, walls 3-8 m, no roof",
                ["mat_brick", "mat_brick_soot", "mat_brick_light",
                 "mat_concrete", "mat_concrete_dark", "mat_metal",
                 "mat_wood_dark", "mat_dirt", "mat_sign_dark",
                 "mat_sign_white", "mat_sign_yellow"])
    walls = m.part("walls", "mat_brick")
    walls_b = m.part("walls_soot", "mat_brick_soot")
    walls_c = m.part("walls_light", "mat_brick_light")
    slabs = m.part("fallen_slabs", "mat_concrete")
    rebar = m.part("rebar", "mat_metal")
    rubble = m.part("rubble", "mat_brick_soot")
    dirt = m.part("dirt", "mat_dirt")
    wood = m.part("beams", "mat_wood_dark")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    # ---- west wall x=-15, three segments
    seg_x(m, walls, -15.0, -10.0, -3.0, 7.2, [(-8.2, -5.8, 1.8, 4.0)])
    seg_x(m, walls_b, -15.0, -3.0, 4.0, 4.6, [(-1.6, 1.6, 0.0, 3.4)])
    seg_x(m, walls_c, -15.0, 4.0, 10.0, 6.2, [(5.4, 7.9, 1.2, 3.4)])
    # ---- north wall z=-10
    seg_z(m, walls_c, -10.0, -15.0, -5.0, 5.6, [(-12.6, -10.0, 1.4, 3.4),
                                                (-8.6, -6.2, 1.4, 3.4)])
    seg_z(m, walls, -10.0, -5.0, 5.0, 8.0, [(-3.8, -1.4, 3.0, 5.2),
                                            (0.6, 3.2, 0.0, 3.8),
                                            (3.4, 4.6, 3.2, 5.0)])
    seg_z(m, walls_b, -10.0, 5.0, 15.0, 4.0, [(7.0, 9.6, 1.2, 3.0)])
    # ---- east wall x=15
    seg_x(m, walls_b, 15.0, -10.0, -2.0, 3.2)
    seg_x(m, walls, 15.0, -2.0, 5.0, 6.5, [(0.0, 2.6, 1.6, 3.8)])
    seg_x(m, walls_c, 15.0, 5.0, 10.0, 4.2, [(6.0, 8.4, 1.0, 2.8)])
    # ---- south wall z=10 (low broken parts, fly-in gap x -1..1)
    seg_z(m, walls_b, 10.0, -15.0, -7.0, 3.0)
    seg_z(m, walls, 10.0, -7.0, -1.0, 5.0, [(-5.6, -3.4, 1.6, 3.6)])
    seg_z(m, walls_c, 10.0, 1.0, 7.0, 4.4, [(2.4, 4.8, 1.4, 3.2)])
    seg_z(m, walls_b, 10.0, 7.0, 15.0, 3.6)
    # low sill under the south gap (0.6 m) so the gap is flyable
    m.box_bounds(walls_b, -1.0, 1.0, 0.0, 0.5, 10.0 - WT * 0.5, 10.0 + WT * 0.5)

    # ---- broken top steps (jagged silhouette)
    jag = ((-15.0, -12.5, -10.0, -6.0, 0.9), (-14.6, -9.0, -4.0, -3.0, 0.8),
           (-15.0, 7.0, 8.0, 9.0, 1.1), (8.0, 12.5, -10.0, -8.5, 1.4),
           (13.0, 15.0, -6.0, -3.0, 0.9), (14.6, 10.0, 6.5, 8.0, 1.0),
           (10.5, 13.5, 10.0, 8.0, 0.7), (-13.0, -10.0, 10.0, 8.0, 0.6))
    for x0, x1, z0, z1, dh in jag:
        yy = 0.0
        if abs(x0 + 15.0) < 0.2 or abs(x1 - 15.0) < 0.2:
            m.box_bounds(walls_b,
                         min(x0, x1) - 0.0, max(x0, x1) + 0.0, 0.0, 0.0,
                         0.0, 0.0)
    # rebar stubs along broken wall tops
    rebar_pos = [(-15.0, 7.4, -8.0), (-15.0, 7.4, -6.2), (-15.0, 4.8, 2.0),
                 (-15.0, 6.4, 6.0), (-2.0, 8.2, -10.0), (1.5, 8.2, -10.0),
                 (15.0, 6.7, 1.0), (15.0, 6.7, 3.0), (15.0, 4.4, 7.0),
                 (-10.0, 5.8, -10.0), (7.0, 3.4, 10.0), (-4.0, 5.2, 10.0)]
    for (rx, ry, rz) in rebar_pos:
        m.cylinder(rebar, (rx, ry, rz), (rx + 0.12, ry + 0.75, rz + 0.08),
                   0.025, seg=4, caps=False)

    # ---- interior: dirt floor, rubble heaps, fallen slabs, beams
    m.box_bounds(dirt, -14.7, 14.7, -0.05, 0.06, -9.6, 9.6, tile=4.0)
    m.box_bounds(rubble, -13.0, -8.0, 0.06, 1.4, -2.0, 3.0)
    m.box_bounds(rubble, 2.0, 8.0, 0.06, 0.9, 2.0, 7.0)
    m.box_bounds(rubble, 5.0, 10.0, 0.06, 1.8, -7.5, -3.5)
    m.box_bounds(rubble, -6.0, -2.0, 0.06, 0.7, 5.0, 8.5)
    # fallen slabs leaning
    m.box_oriented(slabs, (-10.5, 1.0, 0.5), (5.0, 0.22, 2.2),
                   (1.0, 0.0, 0.0), C.vnorm((0.0, 1.0, 0.45)),
                   C.vnorm((0.0, -0.45, 1.0)))
    m.box_oriented(slabs, (7.0, 0.35, 4.5), (4.0, 0.22, 1.8),
                   (1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))
    m.beam(wood, (2.0, 0.4, -4.0), (9.0, 2.2, -2.0), 0.22)
    m.beam(wood, (-9.0, 0.4, 4.0), (-3.0, 2.6, 5.5), 0.18)
    m.collider((-10.5, 1.0, 0.5), (2.5, 1.0, 1.2), "rubble + slab")
    m.collider((7.5, 0.9, -5.5), (2.5, 0.9, 2.0), "rubble heap")

    # ---- signs on south/west remnants
    # T-021: west-wall plates moved from x=-11.18 (4 m inside the ruins,
    # floating) to the outer wall face x=-15.225.
    m.sign(signs_dark, signs_yellow, "ОПАСНАЯ ЗОНА", (-4.0, 4.2, 10.28),
           3.0, 0.55, yaw=0)
    m.sign(signs_dark, signs_yellow, "ПРОХОД ЗАПРЕЩЁН", (4.0, 3.4, 10.28),
           2.4, 0.48, yaw=0)
    m.sign(signs_dark, signs_white, "БЕТОННЫЕ ИЗДЕЛИЯ", (-15.225, 3.7, -6.5),
           3.2, 0.5, yaw=-90)
    m.sign(signs_dark, signs_yellow, "НЕ ВЛЕЗАЙ — УБЬЁТ!", (-15.225, 2.6, 6.8),
           2.2, 0.45, yaw=-90)

    m.origin_note = "base y=0, x -15..15, z -10..10; roof-less brick shell"
    m.placement = {"size_m": [30.0, 8.0, 20.0], "wall_heights_m": [3.0, 8.0],
                   "south_gap_x": [-1.0, 1.0],
                   "rebar_non_colliding": True}
    m.notes = ("Wall segment colliders with window/door holes; rebar, beams and "
               "small rubble are visual only.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
