"""Build bv3_pipe_rack - pipe rack / trestle ~90 m (T-011).

3 pipes D1.2 / 0.8 / 0.6 along X at y 5.5..7.0, 11 portal supports every
9 m (x -45..45), footings, pipe saddles, 2 valves, maintenance platform with
ladder at x=9.  Signs "ПАР — ОПАСНО" on the rack.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_pipe_rack"
LEN = 90.0
HALF = LEN * 0.5


def build():
    m = C.Model(ASSET_ID, "Pipe rack 90 m: 3 pipes D1.2/0.8/0.6, 11 portal supports",
                ["mat_metal", "mat_metal_dark", "mat_metal_light",
                 "mat_rust", "mat_roof_rust", "mat_concrete",
                 "mat_concrete_dark", "mat_sign_dark", "mat_sign_yellow"])
    steel = m.part("supports", "mat_metal")
    foot = m.part("footings", "mat_concrete")
    steel_light = m.part("crossbeams", "mat_metal_light")
    pipe_big = m.part("pipe_1200", "mat_roof_rust")
    pipe_mid = m.part("pipe_800", "mat_rust")
    pipe_small = m.part("pipe_600", "mat_metal_dark")
    flanges = m.part("flanges_valves", "mat_metal")
    platform = m.part("platform", "mat_metal")
    deck = m.part("deck", "mat_concrete_dark")
    ladder = m.part("ladder", "mat_metal")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    # pipes along X
    y_big, z_big, r_big = 6.2, -1.15, 0.60     # top 6.8
    y_mid, z_mid, r_mid = 5.9, 0.0, 0.40       # top 6.3
    y_sml, z_sml, r_sml = 5.8, 1.15, 0.30      # top 6.1
    m.cylinder(pipe_big, (-HALF, y_big, z_big), (HALF, y_big, z_big),
               r_big, seg=10, caps=True, tile=4.0)
    m.cylinder(pipe_mid, (-HALF, y_mid, z_mid), (HALF, y_mid, z_mid),
               r_mid, seg=8, caps=True, tile=4.0)
    m.cylinder(pipe_small, (-HALF, y_sml, z_sml), (HALF, y_sml, z_sml),
               r_sml, seg=8, caps=True, tile=4.0)
    # pipe flanges every 18 m
    for fx in range(-36, 37, 18):
        for (yy, zz, rr) in ((y_big, z_big, r_big + 0.05),
                             (y_mid, z_mid, r_mid + 0.04),
                             (y_sml, z_sml, r_sml + 0.04)):
            m.cylinder(flanges, (fx - 0.08, yy, zz), (fx + 0.08, yy, zz),
                       rr, rr, seg=8 if rr > 0.4 else 6, caps=True)

    # 11 portal supports every 9 m
    for px in range(-45, 46, 9):
        for pz in (-1.75, 1.75):
            m.box_bounds(steel, px - 0.16, px + 0.16, 0.3, 5.5,
                         pz - 0.16, pz + 0.16, tile=2.0)
            m.box_bounds(foot, px - 0.4, px + 0.4, 0.0, 0.35,
                         pz - 0.4, pz + 0.4, tile=2.0)
        # cross beam + diagonal knee braces
        m.box_bounds(steel_light, px - 0.16, px + 0.16, 5.3, 5.62,
                     -1.9, 1.9, tile=2.0)
        for sgn in (-1.0, 1.0):
            m.beam(steel, (px, 4.3, sgn * 1.7), (px, 5.35, sgn * 0.6), 0.12)
        # saddles under pipes
        for (zz, rr) in ((z_big, r_big), (z_mid, r_mid), (z_sml, r_sml)):
            m.box_bounds(flanges, px - 0.12, px + 0.12,
                         5.55, 5.62 + (y_mid - rr) - 5.5 if False else 5.62,
                         zz - 0.18, zz + 0.18)
        # T-016: colliders follow the real steel frame (two legs + the cross
        # beam) instead of one solid 3.8 m wide slab per portal; the old
        # portal/pipe-run boxes formed invisible walls in the open air.
        for pz in (-1.75, 1.75):
            m.collider((px, 2.75, pz), (0.22, 2.75, 0.22),
                       "pipe rack portal leg")
        m.collider((px, 5.46, 0.0), (0.16, 0.16, 1.9),
                   "pipe rack cross beam")
    # pipe-run colliders: one tight box per cylinder (no solid bundle slab)
    m.collider((0.0, y_big, z_big), (HALF, r_big + 0.02, r_big + 0.02),
               "pipe D1.2")
    m.collider((0.0, y_mid, z_mid), (HALF, r_mid + 0.02, r_mid + 0.02),
               "pipe D0.8")
    m.collider((0.0, y_sml, z_sml), (HALF, r_sml + 0.02, r_sml + 0.02),
               "pipe D0.6")
    # platform at x=9 y=5.62 on top of the crossbeam + railing + ladder
    m.box_bounds(platform, 7.6, 10.4, 5.62, 5.72, 0.45, 1.75)
    m.deck if False else None
    m.railing(steel_light, 7.6, 0.45, 7.6, 1.75, 5.72, height=1.0,
              spacing=0.7, thickness=0.05)
    m.railing(steel_light, 7.6, 1.75, 10.4, 1.75, 5.72, height=1.0,
              spacing=1.4, thickness=0.05)
    m.ladder(ladder, 10.35, 1.85, 0.0, 5.7, width=0.5, facing="z")
    # valves on the big pipe (handwheels at x=-15 and +20)
    for vx in (-15.0, 20.0):
        m.box_bounds(flanges, vx - 0.3, vx + 0.3, 6.2 + 0.58, 6.2 + 1.05,
                     z_big - 0.22, z_big + 0.22)
        m.cylinder(flanges, (vx, 6.2 + 1.1, z_big - 0.05),
                   (vx, 6.2 + 1.1, z_big + 0.45), 0.22, seg=10)
    # warning plate on a portal near x=-18
    m.sign(signs_dark, signs_yellow, "ПАР — ОПАСНО", (-18.0, 3.4, 1.93),
           2.2, 0.45, yaw=0)

    m.origin_note = "x -45..45 along X, z -1.75..1.75, y 0..7.2; base y=0"
    m.placement = {"length_m": LEN, "supports_x": list(range(-45, 46, 9)),
                   "pipes": [
                       {"d": 1.2, "y": y_big, "z": z_big},
                       {"d": 0.8, "y": y_mid, "z": z_mid},
                       {"d": 0.6, "y": y_sml, "z": z_sml}],
                   "collider_portal_pitch_m": 9}
    m.notes = ("Per-portal leg + cross-beam colliders and tight per-pipe "
               "boxes (T-016); ladder/valves/railings visual. 90 m total; "
               "scale/rotate along route Z11->Z04.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
