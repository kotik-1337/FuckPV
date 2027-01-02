"""Build bv3_boiler - brick boiler house 34x18x11 with interior (T-011).

Brick shell with 4 arched-tall windows (decorative), 2 doors 2.2x2.1, 8x6
roof breach with fallen trusses, two boiler units 6x3x4 inside, service
gallery y=4.5 with stairs, pipes, brick rubble, signs "КОТЕЛЬНАЯ",
"ТОПОЧНАЯ", "ПАР — ОПАСНО", "НЕ ВХОДИТЬ", "ГАЗ — ОПАСНО".
Local frame: x -17..17 (east), z -9..9 (south), y 0..11.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_boiler"
X0, X1 = -17.0, 17.0
Z0, Z1 = -9.0, 9.0
H = 11.0
WT = 0.5


def build():
    m = C.Model(ASSET_ID, "Brick boiler house 34x18x11 with boilers and roof breach",
                ["mat_brick", "mat_brick_soot", "mat_concrete",
                 "mat_concrete_dark", "mat_metal", "mat_metal_dark",
                 "mat_rust", "mat_roof_rust", "mat_glass_dark",
                 "mat_paint_green", "mat_sign_dark", "mat_sign_white",
                 "mat_sign_yellow", "mat_sign_white_lit"])
    walls = m.part("walls", "mat_brick")
    soot = m.part("soot", "mat_brick_soot")
    floor = m.part("floor", "mat_concrete_dark")
    roof = m.part("roof", "mat_roof_rust")
    metal = m.part("metal", "mat_metal")
    dark_metal = m.part("metal_dark", "mat_metal_dark")
    rust = m.part("rust", "mat_rust")
    glass = m.part("windows", "mat_glass_dark")
    boilers = m.part("boilers", "mat_paint_green")
    boiler_metal = m.part("boiler_metal", "mat_metal")
    rubble = m.part("rubble", "mat_brick_soot")
    gallery = m.part("gallery", "mat_metal")
    stairs = m.part("stairs", "mat_metal")
    pipes = m.part("pipes", "mat_rust")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")
    signs_lit = m.part("signs_lit", "mat_sign_white_lit")

    # floor reaches the outer wall faces to cover the ground-partition hole
    m.box_bounds(floor, X0 - 0.25, X1 + 0.25, -0.3, 0.0,
                 Z0 - 0.25, Z1 + 0.25, tile=6.0)

    # walls with 2 doors (2.2x2.1) on south facade and 8x6 roof breach in roof.
    # T-016: tall windows are real openings in the visual walls with the dark
    # glazing recessed at the wall centreline (the old glass box sat 1 cm in
    # front of the outer face and z-fought with it in 16-bit depth).
    south_holes = [(-12.0, -9.8, 0.0, 2.1), (9.8, 12.0, 0.0, 2.1)]
    win_s = [-5.8, 5.8]
    win_n = [-10.5, -3.5, 3.5, 10.5]
    south_vis = south_holes + [(wx - 1.0, wx + 1.0, 3.2, 8.2)
                               for wx in win_s]
    north_vis = [(wx - 1.0, wx + 1.0, 3.2, 8.2) for wx in win_n]
    m.wall_x(walls, X0, Z0, Z1, 0.0, H, WT)
    m.wall_x(walls, X1, Z0, Z1, 0.0, H, WT)
    m.wall_z(walls, Z1, X0, X1, 0.0, H, WT, holes=south_vis)
    m.wall_z(walls, Z0, X0, X1, 0.0, H, WT, holes=north_vis)
    m.colliders_wall_x(X0, Z0, Z1, 0.0, H, WT)
    m.colliders_wall_x(X1, Z0, Z1, 0.0, H, WT)
    m.colliders_wall_z(Z1, X0, X1, 0.0, H, WT, south_holes)
    m.colliders_wall_z(Z0, X0, X1, 0.0, H, WT)

    # tall arched-ish windows: 2 on south between doors, 4 on north
    for zi, sgn, wxs in ((Z1, 1.0, win_s), (Z0, -1.0, win_n)):
        for wx in wxs:
            m.box_bounds(glass, wx - 1.0, wx + 1.0, 3.2, 8.2,
                         zi - 0.05, zi + 0.05)
            m.box_bounds(soot, wx - 1.2, wx + 1.2, 8.1, 8.5,
                         zi + sgn * 0.25, zi + sgn * 0.37)
            m.box_bounds(soot, wx - 1.2, wx + 1.2, 2.8, 3.2,
                         zi + sgn * 0.25, zi + sgn * 0.37)
        # inner face soot band
        m.box_bounds(soot, X0 + 0.26, X1 - 0.26, 0.0, 1.0,
                     zi - sgn * 0.28, zi - sgn * 0.21)

    # doors (opened leaves) on the outer south face
    for dx0, dx1 in ((-12.0, -9.8), (9.8, 12.0)):
        m.box_bounds(metal, dx0 - 0.1, dx0 + 0.05, 0.0, 2.2,
                     Z1 + 0.25, Z1 + 0.40)
        m.box_bounds(metal, dx1 - 0.05, dx1 + 0.1, 0.0, 2.2,
                     Z1 + 0.25, Z1 + 0.40)
        m.box_bounds(metal, dx0, dx1, 2.1, 2.25, Z1 + 0.25, Z1 + 0.40)
    m.box_bounds(rust, -12.0, -11.92, 0.1, 2.05, Z1 + 0.41, Z1 + 1.9)
    m.box_bounds(rust, 11.92, 12.0, 0.1, 2.05, Z1 + 0.41, Z1 + 1.9)

    # roof with 8x6 breach at x -4..4, z -3..3 (y=11)
    bx0, bx1, bz0, bz1 = -4.0, 4.0, -3.0, 3.0
    m.box_bounds(roof, X0 - 0.3, bx0, H - 0.05, H + 0.25, Z0 - 0.3, Z1 + 0.3)
    m.box_bounds(roof, bx1, X1 + 0.3, H - 0.05, H + 0.25, Z0 - 0.3, Z1 + 0.3)
    m.box_bounds(roof, bx0, bx1, H - 0.05, H + 0.25, Z0 - 0.3, bz0)
    m.box_bounds(roof, bx0, bx1, H - 0.05, H + 0.25, bz1, Z1 + 0.3)
    # roof truss remnants around the breach.  T-021: every beam is anchored
    # at both ends (wall-to-wall trusses or beams resting on the breach rim
    # / rubble); the old diagonal beams with free ends in mid-air are gone.
    for tx in (-12.0, -4.0, 4.0, 12.0):
        m.beam(metal, (tx, H - 0.7, Z0 + 0.4), (tx, H - 0.7, Z1 - 0.4), 0.22)
        m.collider((tx, H - 0.7, 0.0), (0.12, 0.12, 8.2),
                   "roof truss %.0f" % tx)
    m.beam(metal, (bx0 - 0.4, H + 0.25, bz0), (bx1 + 0.4, H + 0.25, bz0), 0.18)
    m.beam(metal, (bx0 - 0.4, H + 0.25, bz1), (bx1 + 0.4, H + 0.25, bz1), 0.18)
    m.collider((0.0, H + 0.18, bz0), (4.4, 0.12, 0.14), "breach edge beam n")
    m.collider((0.0, H + 0.18, bz1), (4.4, 0.12, 0.14), "breach edge beam s")
    # edge trim around the 8x6 breach so the cut in the roof reads intended
    for zz in (bz0 - 0.12, bz1 + 0.12):
        m.box_bounds(metal, bx0 - 0.12, bx1 + 0.12, H - 0.08, H + 0.22,
                     zz - 0.10, zz + 0.10)
    for xx in (bx0 - 0.12, bx1 + 0.12):
        m.box_bounds(metal, xx - 0.10, xx + 0.10, H - 0.08, H + 0.22,
                     bz0 - 0.12, bz1 + 0.12)
    m.box_bounds(rubble, -4.5, 4.5, 0.0, 1.2, -2.0, 3.2)

    # boiler units 6x3x4 (two), inside along north side
    for bi, bx in enumerate((-9.0, 9.0)):
        m.box_bounds(boiler_metal, bx - 3.0, bx + 3.0, 0.0, 0.7,
                     -6.5, -3.5)
        m.box_bounds(boilers, bx - 2.6, bx + 2.6, 0.7, 3.6,
                     -6.2, -3.8)
        m.cylinder(boiler_metal, (bx - 2.6, 2.6, -5.0),
                   (bx - 4.2, 2.6, -5.0), 0.75, seg=10)
        m.box_bounds(dark_metal, bx - 0.7, bx + 0.7, 1.3, 2.3,
                     -3.82, -3.68)
        m.box_bounds(metal, bx - 0.4, bx + 0.4, 3.6, 4.6,
                     -5.5, -4.5)
        m.collider((bx, 2.0, -5.0), (3.0, 2.0, 1.5),
                   "boiler unit %d" % (bi + 1))
    # flue pipes from boilers through roof (colliders hug the visible pipes)
    for bx in (-9.0, 9.0):
        m.cylinder(pipes, (bx, 4.4, -5.0), (bx, H + 2.8, -5.0), 0.45, seg=8)
        m.collider((bx, 9.1, -5.0), (0.36, 4.7, 0.36),
                   "flue pipe %.0f" % bx)
    # T-021: long horizontal pipe used to end in mid-air at x=0; now spans
    # wall-to-wall and is anchored at both ends.
    m.cylinder(pipes, (X0 + 0.5, 9.5, -7.5), (X1 - 0.5, 9.5, -7.5), 0.35,
               seg=8)
    m.collider((0.0, 9.5, -7.5), (16.5, 0.30, 0.30), "horizontal pipe")

    # service gallery y=4.5 along north wall + stair (T-021: visible
    # support brackets under the cantilevered slab, stringers + handrails
    # on the stairs; no floating platform / dark steps)
    m.box_bounds(gallery, X0 + 0.3, X1 - 0.3, 4.35, 4.5, Z0 + 0.3, Z0 + 2.3)
    for bx in (-15.0, -11.0, -7.0, -3.0, 1.0, 5.0, 9.0, 13.0):
        m.beam(metal, (bx, 3.15, Z0 + 0.35), (bx, 4.35, Z0 + 2.15), 0.10)
        m.collider((bx, 3.75, Z0 + 1.25), (0.07, 0.62, 0.95),
                   "gallery bracket %.0f" % bx)
    m.railing(metal, X0 + 0.5, Z0 + 2.3, X1 - 0.5, Z0 + 2.3, 4.5,
              height=0.95, spacing=2.5)
    m.stairs(stairs, 14.0, 1.2, 3.0, -7.0, 0.0, 4.5, steps=14)
    m.collider((0.0, 4.42, Z0 + 1.3), (16.7, 0.2, 1.0), "service gallery")
    # T-016: rubble pile is box x -4.5..4.5, y 0..1.2, z -2..3.2 under the
    # roof breach; the old collider sat at x -13..-6 where nothing is visible
    # (invisible box) while the real rubble had no collider.
    m.collider((0.0, 0.6, 0.6), (4.6, 0.6, 2.7), "brick rubble")

    # brick rubble inside (under breach)
    m.box_bounds(rubble, -6.0, -2.0, 0.0, 0.9, 2.0, 5.5)
    m.box_bounds(rubble, 2.5, 6.0, 0.0, 0.6, 1.0, 4.0)

    # signs (T-019: wall-attached flat front-facing OFL text; no red plates)
    m.sign(signs_dark, signs_lit, "КОТЕЛЬНАЯ", (0.0, 9.4, Z1 + 0.31),
           7.0, 1.1, yaw=0)
    m.sign(signs_dark, signs_yellow, "ОПАСНО", (-11.0, 2.9, Z1 + 0.31),
           1.6, 0.5, yaw=0)
    m.sign(signs_dark, signs_yellow, "ОГНЕОПАСНО", (10.9, 2.9, Z1 + 0.31),
           2.0, 0.5, yaw=0)
    m.sign(signs_dark, signs_yellow, "ТОПОЧНАЯ", (-9.0, 5.2, Z0 + 0.31),
           2.6, 0.6, yaw=0)
    m.sign(signs_dark, signs_yellow, "ПАР — ОПАСНО", (9.0, 5.0, Z0 + 0.31),
           2.8, 0.55, yaw=0)
    m.sign(signs_dark, signs_yellow, "НЕ ВХОДИТЬ", (11.0, 2.6, Z0 + 0.31),
           2.2, 0.5, yaw=0)
    m.sign(signs_dark, signs_yellow, "ГАЗ — ОПАСНО", (X0 + 0.31, 2.9, -3.0),
           2.4, 0.5, yaw=90)

    m.origin_note = "base y=0, centred x/z; front doors on south (+Z)"
    m.placement = {
        "door_centers": [[-10.9, 0.0, 9.0], [10.9, 0.0, 9.0]],
        "roof_breach_8x6": {"x": [-4.0, 4.0], "z": [-3.0, 3.0], "y": 11.0},
        "boiler_units": [[-9.0, 0.0, -5.0], [9.0, 0.0, -5.0]],
        "gallery_y": 4.5,
    }
    m.notes = ("Doors and 8x6 roof breach provide flight paths; boiler colliders "
               "and gallery slab included. Tall windows are decorative dark glass.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
