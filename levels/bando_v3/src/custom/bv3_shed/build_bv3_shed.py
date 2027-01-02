"""Build bv3_shed - storage shed / canopy 20x10x5 (semi-open, T-011).

Corrugated back and side walls, mono-pitch roof (5.0 m rear, 4.3 m front),
open south front on 4 posts, stacked crates/pallets inside, signs "СКЛАД №2",
"ПОДДОНЫ НЕ БРАТЬ".
Local: x -10..10, z -5..5, open front +Z.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_shed"


def build():
    m = C.Model(ASSET_ID, "Storage shed / canopy 20x10x5 with open front",
                ["mat_corr_rust", "mat_corr_teal_faded", "mat_metal",
                 "mat_roof_rust", "mat_concrete", "mat_concrete_dark",
                 "mat_wood_dark", "mat_wood_grey", "mat_rust",
                 "mat_sign_dark", "mat_sign_white", "mat_sign_yellow"])
    corr = m.part("walls_corrugated", "mat_corr_rust")
    corr2 = m.part("walls_corrugated_b", "mat_corr_teal_faded")
    metal = m.part("frame", "mat_metal")
    roof = m.part("roof", "mat_roof_rust")
    concrete = m.part("floor", "mat_concrete")
    plinth = m.part("plinth", "mat_concrete_dark")
    crates = m.part("crates", "mat_wood_dark")
    pallets = m.part("pallets", "mat_wood_grey")
    rusty = m.part("rusty", "mat_rust")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    # floor slab 20 x 10
    m.box_bounds(concrete, -10.0, 10.0, -0.05, 0.12, -5.0, 5.0)
    # back wall z=-5 corrugated 20 x 5
    m.box_bounds(corr, -10.0, 10.0, 0.12, 5.0, -5.1, -4.96, tile=4.0)
    # side walls x=+-10, tapered top approx: 2 strips each
    for sx, sgn in ((-10.0, 1.0), (10.0, -1.0)):
        m.box_bounds(corr2, sx - 0.06, sx + 0.06, 0.12, 4.4, -5.0, 0.0,
                     tile=4.0)
        m.box_bounds(corr2, sx - 0.06, sx + 0.06, 0.12, 4.3, 0.0, 5.0,
                     tile=4.0)
    # plinth
    m.box_bounds(plinth, -10.05, 10.05, 0.0, 0.5, -5.02, -4.9)
    m.box_bounds(plinth, -10.05, -9.9, 0.0, 0.5, -5.0, 5.0)
    m.box_bounds(plinth, 9.9, 10.05, 0.0, 0.5, -5.0, 5.0)
    # mono-pitch roof: rear y=5.0, front y=4.35 (slope 0.65 over 10 m)
    ez = C.vnorm((0.0, 0.65, -10.0))
    ex = (1.0, 0.0, 0.0)
    ey = C.vcross(ez, ex)
    m.box_oriented(roof, (0.0, 4.675, 0.0), (20.6, 0.18, 10.3), ex, ey, ez,
                   tile=4.0)
    # front posts (4) at z=4.8
    for px in (-9.8, -3.3, 3.3, 9.8):
        m.box_bounds(metal, px - 0.09, px + 0.09, 0.12, 4.4, 4.7, 4.88)
    # front beam
    m.box_bounds(metal, -10.0, 10.0, 4.28, 4.44, 4.68, 4.88)
    # roof trusses across z
    for px in (-10.0, -5.0, 0.0, 5.0, 10.0):
        m.beam(metal, (px, 4.95, -5.0), (px, 4.32, 5.0), 0.12)

    # stacked crates and pallets inside (visual)
    for (bx, bz, sx, sy, sz) in ((-6.5, -3.2, 2.2, 1.2, 1.2),
                                 (-4.0, -3.0, 1.6, 1.0, 1.1),
                                 (-6.2, -1.7, 1.8, 0.9, 1.1),
                                 (3.0, -3.4, 2.4, 1.4, 1.3),
                                 (5.8, -3.1, 1.5, 1.0, 1.0),
                                 (4.2, -1.7, 1.8, 0.8, 1.1)):
        m.box_bounds(crates, bx - sx * 0.5, bx + sx * 0.5, sy,
                     sy + sy * 0.0 + 0.0, bz - sz * 0.5, bz + sz * 0.5)
    # redo crates properly (stacked boxes from floor y=0.12)
    crates.tris.clear()
    stacks = ((-6.5, -3.1, 2.2, 1.2, 1.2, 2), (-3.6, -3.0, 1.6, 1.0, 1.1, 1),
              (3.2, -3.3, 2.4, 1.4, 1.3, 2), (6.0, -3.0, 1.5, 1.0, 1.0, 1))
    for (bx, bz, sx, sy, sz, layers) in stacks:
        for li in range(layers):
            y0 = 0.12 + li * sy
            m.box_bounds(crates, bx - sx * 0.5, bx + sx * 0.5, y0, y0 + sy,
                         bz - sz * 0.5, bz + sz * 0.5, tile=2.0)
    for (px, pz) in ((-1.0, -2.0), (0.8, -1.6), (-0.2, 1.5), (7.5, 2.0)):
        m.box_bounds(pallets, px - 0.6, px + 0.6, 0.12, 0.26, pz - 0.5,
                     pz + 0.5, tile=2.0)
    m.box_bounds(rusty, -8.6, -7.8, 0.12, 1.0, 1.5, 2.3)
    # T-023 shed interior: 2 shelf racks hugging the side walls (4 m through
    # passage stays clear), shelved cargo, 3 steel drums at the back corner
    # (west rack)
    for bz in (-4.0, -0.08):
        m.box_bounds(crates, -9.85, -9.25, 0.12, 2.30, bz, bz + 0.08,
                     tile=2.0)
    for sy in (0.70, 1.40, 2.10):
        m.box_bounds(crates, -9.85, -9.25, sy, sy + 0.06, -3.92, -0.08,
                     tile=2.0)
    m.box_bounds(crates, -9.80, -9.30, 0.76, 1.25, -3.2, -2.4, tile=2.0)
    m.box_bounds(crates, -9.80, -9.30, 1.46, 1.90, -1.8, -1.0, tile=2.0)
    # east rack
    for bz in (0.22, 3.12):
        m.box_bounds(crates, 9.25, 9.85, 0.12, 2.30, bz, bz + 0.08,
                     tile=2.0)
    for sy in (0.70, 1.40, 2.10):
        m.box_bounds(crates, 9.25, 9.85, sy, sy + 0.06, 0.30, 3.12,
                     tile=2.0)
    # three rusted drums at the rear-east corner
    for (dx, dz) in ((7.75, -4.35), (8.40, -4.35), (9.05, -4.35)):
        m.cylinder(rusty, (dx, 0.12, dz), (dx, 1.00, dz), 0.30,
                   seg=8, caps=True, tile=2.0)

    # colliders: walls, roof, posts, large crate stacks
    m.collider((0.0, 2.56, -5.0), (10.0, 2.44, 0.1), "shed back wall")
    m.collider((-10.0, 2.2, 0.0), (0.1, 2.2, 5.0), "shed side wall W")
    m.collider((10.0, 2.2, 0.0), (0.1, 2.2, 5.0), "shed side wall E")
    m.collider((0.0, 4.75, 0.0), (10.3, 0.3, 5.15), "shed roof")
    for px in (-9.8, -3.3, 3.3, 9.8):
        m.collider((px, 2.2, 4.8), (0.12, 2.2, 0.12), "shed post")
    m.collider((-6.5, 1.1, -3.1), (1.1, 1.1, 0.65), "crate stack")
    m.collider((3.2, 1.3, -3.3), (1.2, 1.3, 0.7), "crate stack")
    m.collider((-9.55, 1.21, -2.0), (0.32, 1.21, 2.0), "west shelf rack")
    m.collider((9.55, 1.21, 1.71), (0.32, 1.21, 1.49), "east shelf rack")
    m.collider((8.40, 0.56, -4.35), (0.98, 0.56, 0.36), "steel drums")

    # T-019: «СКЛАД №2» on the east side wall outer face x=10.06 (yaw=90),
    # «ПОДДОНЫ НЕ БРАТЬ» on the back wall inner face z=-4.96
    m.sign(signs_dark, signs_white, "СКЛАД №2", (10.12, 3.10, 0.0),
           2.6, 0.70, yaw=90)
    m.sign(signs_dark, signs_yellow, "ПОДДОНЫ НЕ БРАТЬ", (0.0, 3.40, -4.90),
           2.4, 0.40, yaw=0)

    m.origin_note = "base y=0, x -10..10, z -5..5; open front +Z"
    m.placement = {"size_m": [20.0, 5.0, 10.0], "open_front": "+Z",
                   "clear_height_front_m": 4.3, "clear_height_rear_m": 5.0,
                   "interior": {"west_rack": [-9.55, 0.0, -2.0],
                                "east_rack": [9.55, 0.0, 1.71],
                                "drums": [[7.75, 0.0, -4.35],
                                          [8.40, 0.0, -4.35],
                                          [9.05, 0.0, -4.35]]}}
    m.notes = ("Semi-open canopy; roof/walls/posts/crate stacks/shelf racks/"
               "drums have box colliders; 4 m central passage stays clear.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
