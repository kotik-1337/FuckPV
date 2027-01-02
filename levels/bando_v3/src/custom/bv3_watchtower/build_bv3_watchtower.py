"""Build bv3_watchtower - 16 m perimeter watchtower (T-011; replaces 14 m v2).

4x4 m platform at y=16 on four braced legs, 2.5x2.5 booth, ladder with cage,
searchlight (warm lens) and red roof beacon, sign "НЕ ВЛЕЗАЙ — УБЬЁТ!".
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_watchtower"
H = 16.0
HALF = 1.8


def build():
    m = C.Model(ASSET_ID, "16 m braced watchtower with booth, ladder, searchlight, beacon",
                ["mat_metal", "mat_metal_dark", "mat_concrete", "mat_wood_grey",
                 "mat_paint_green", "mat_glass_dark", "mat_sodium_lamp",
                 "mat_beacon_red", "mat_sign_dark", "mat_sign_yellow"])
    steel = m.part("tower_structure", "mat_metal")
    leg_base = m.part("leg_bases", "mat_concrete")
    deck = m.part("tower_deck", "mat_wood_grey")
    booth = m.part("booth", "mat_paint_green")
    glass = m.part("booth_glass", "mat_glass_dark")
    lens = m.part("search_lens", "mat_sodium_lamp")
    beacon = m.part("beacon", "mat_beacon_red")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    # concrete leg footings + four legs
    for sx in (-HALF, HALF):
        for sz in (-HALF, HALF):
            m.box_bounds(leg_base, sx - 0.32, sx + 0.32, 0.0, 0.5,
                         sz - 0.32, sz + 0.32)
            m.box_bounds(steel, sx - 0.13, sx + 0.13, 0.5, H,
                         sz - 0.13, sz + 0.13)
    # belts + X braces in four 4 m bays
    levels = [4.0, 8.0, 12.0, H]
    prev = 0.5
    for z in levels:
        for y in (-HALF, HALF):
            m.beam(steel, (-HALF, z, y), (HALF, z, y), 0.18)
        for x in (-HALF, HALF):
            m.beam(steel, (x, z, -HALF), (x, z, HALF), 0.18)
        for y in (-HALF, HALF):
            m.beam(steel, (-HALF, prev, y), (HALF, z, y), 0.11)
            m.beam(steel, (HALF, prev, y), (-HALF, z, y), 0.11)
        for x in (-HALF, HALF):
            m.beam(steel, (x, prev, -HALF), (x, z, HALF), 0.11)
            m.beam(steel, (x, prev, HALF), (x, z, -HALF), 0.11)
        prev = z
    # colliders: 4 legs + platform + booth
    for sx in (-HALF, HALF):
        for sz in (-HALF, HALF):
            m.collider((sx, H * 0.5, sz), (0.2, H * 0.5, 0.2), "leg")
    # platform 4x4 at y=16 (top 16.16)
    m.box_bounds(deck, -2.1, 2.1, H, H + 0.16, -2.1, 2.1)
    m.collider((0.0, H + 0.08, 0.0), (2.1, 0.16, 2.1), "platform")
    # under-platform beams
    for z in (-HALF, HALF):
        m.beam(steel, (-2.0, H - 0.15, z), (2.0, H - 0.15, z), 0.22)
    for x in (-HALF, HALF):
        m.beam(steel, (x, H - 0.15, -2.0), (x, H - 0.15, 2.0), 0.22)
    # railing
    for side in range(4):
        if side == 3:
            # leave a gap at ladder side (-Z)
            continue
        if side == 0:
            m.railing(steel, -2.05, -2.05, 2.05, -2.05, H + 0.16,
                      height=1.15, spacing=1.35)
        elif side == 1:
            m.railing(steel, -2.05, 2.05, 2.05, 2.05, H + 0.16,
                      height=1.15, spacing=1.35)
        else:
            m.railing(steel, 2.05, -2.05, 2.05, 2.05, H + 0.16,
                      height=1.15, spacing=1.35)
            m.railing(steel, -2.05, -2.05, -2.05, 2.05, H + 0.16,
                      height=1.15, spacing=1.35)
    # booth 2.5x2.5x2.2 on platform, shifted to +Z
    bz = 0.35
    bz0, bz1 = bz - 1.25, bz + 1.25
    bx0, bx1 = -1.25, 1.25
    m.box_bounds(booth, bx0, bx1, H + 0.16, H + 2.36, bz0, bz1)
    m.box_bounds(booth, bx0 - 0.2, bx1 + 0.2, H + 2.36, H + 2.52,
                 bz0 - 0.2, bz1 + 0.2)
    m.box_bounds(glass, bx0 + 0.25, bx1 - 0.25, H + 1.55, H + 2.15,
                 bz0 - 0.03, bz0 + 0.02)
    m.box_bounds(glass, bx0 - 0.03, bx0 + 0.02, H + 1.55, H + 2.15,
                 bz - 0.6, bz + 0.6)
    m.box_bounds(glass, bx1 - 0.02, bx1 + 0.03, H + 1.55, H + 2.15,
                 bz - 0.6, bz + 0.6)
    m.collider((0.0, H + 1.34, bz), (1.35, 1.18, 1.35), "booth")
    # ladder on -Z side up to platform (two rails + rungs)
    lz = -2.12
    for sx in (-0.28, 0.28):
        m.box_bounds(steel, sx - 0.035, sx + 0.035, 0.4, H + 1.1,
                     lz - 0.035, lz + 0.035)
    yy = 0.65
    while yy < H:
        m.box_bounds(steel, -0.3, 0.3, yy - 0.025, yy + 0.025,
                     lz - 0.03, lz + 0.03)
        yy += 0.42
    # searchlight at +X/+Z corner aimed down/out
    aim = C.vnorm((0.65, -0.35, 0.65))
    hc = (1.55, H + 0.62, 1.55)
    m.cylinder(steel, (1.55, H + 0.16, 1.55), (1.55, H + 0.45, 1.55), 0.11,
               seg=6)
    m.box_oriented(steel, hc, (0.55, 0.42, 0.5), *C.basis_from_axis(aim))
    ex, ey, ez = C.basis_from_axis(aim)
    front = C.vadd(hc, C.vmul(ez, 0.27))
    pts = [C.vadd(front, C.vadd(C.vmul(ex, dx), C.vmul(ey, dy)))
           for dx, dy in ((-0.24, -0.17), (0.24, -0.17),
                          (0.24, 0.17), (-0.24, 0.17))]
    lens.add_quad(pts[0], pts[1], pts[2], pts[3],
                  ((0, 1), (1, 1), (1, 0), (0, 0)))
    # roof beacon (mast + red sphere)
    m.cylinder(steel, (0.0, H + 2.52, bz), (0.0, H + 2.85, bz), 0.05, seg=5)
    m.sphere(beacon, (0.0, H + 2.98, bz), 0.17, seg=8, rings=4)

    # T-021: plate mounted on the booth front wall (the old plate hovered
    # at y=2.4 near the ladder, 14 m below the deck).
    m.sign(signs_dark, signs_yellow, "НЕ ВЛЕЗАЙ — УБЬЁТ!",
           (0.0, H + 0.90, bz1 + 0.03), 2.0, 0.42, yaw=0,
           thickness=0.04, text_offset=0.02)
    m.placement = {"height_m": H, "platform_y": H, "platform_size_m": [4.2, 4.2],
                   "booth_size_m": [2.5, 2.5, 2.2],
                   "beacon_y": H + 2.98, "searchlight_center": list(hc)}
    m.notes = ("Ladder and searchlight are non-colliding; colliders: 4 legs, "
               "platform slab, booth. Height 16 m (not 14 like bando_v2).")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
