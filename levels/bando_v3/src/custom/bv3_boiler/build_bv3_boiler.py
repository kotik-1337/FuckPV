"""Build bv3_boiler - brick boiler house 34x18x11 with DKVR boilers (T-023).

T-023 rework: two DKVR-6,5-13 boilers 8.5x4.7x5.2 along the north wall,
deaerator + feed pumps + ash bin on the west side, smoke exhauster on the
east side, service gallery moved to the south wall (y=4.5) with a stair at
x=14, steam risers / flues, telfer beam over the boiler fronts.
T-021 fixes kept: roof trusses anchored, 8x6 roof breach, gallery brackets
and stair stringers/handrails, wall-attached mesh signs; no red plates.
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
    m = C.Model(ASSET_ID, "Brick boiler house 34x18x11 with two DKVR boilers",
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

    # tall windows (decorative dark glazing recessed in the openings)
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
    # roof trusses anchored wall-to-wall
    for tx in (-12.0, -4.0, 4.0, 12.0):
        m.beam(metal, (tx, H - 0.7, Z0 + 0.4), (tx, H - 0.7, Z1 - 0.4), 0.22)
        m.collider((tx, H - 0.7, 0.0), (0.12, 0.12, 8.2),
                   "roof truss %.0f" % tx)
    m.beam(metal, (bx0 - 0.4, H + 0.25, bz0), (bx1 + 0.4, H + 0.25, bz0), 0.18)
    m.beam(metal, (bx0 - 0.4, H + 0.25, bz1), (bx1 + 0.4, H + 0.25, bz1), 0.18)
    m.collider((0.0, H + 0.18, bz0), (4.4, 0.12, 0.14), "breach edge beam n")
    m.collider((0.0, H + 0.18, bz1), (4.4, 0.12, 0.14), "breach edge beam s")
    for zz in (bz0 - 0.12, bz1 + 0.12):
        m.box_bounds(metal, bx0 - 0.12, bx1 + 0.12, H - 0.08, H + 0.22,
                     zz - 0.10, zz + 0.10)
    for xx in (bx0 - 0.12, bx1 + 0.12):
        m.box_bounds(metal, xx - 0.10, xx + 0.10, H - 0.08, H + 0.22,
                     bz0 - 0.12, bz1 + 0.12)

    # ---- two DKVR-6,5-13 boilers 8.5 x 4.7 x 5.2 along the north wall
    zc = -5.8
    for bi, bx in enumerate((-8.25, 8.25)):
        m.box_bounds(boiler_metal, bx - 4.1, bx + 4.1, 0.0, 0.35,
                     zc - 2.15, zc + 2.15, tile=4.0)
        m.box_bounds(boilers, bx - 3.9, bx + 3.9, 0.35, 2.70,
                     zc - 1.95, zc + 1.95, tile=4.0)
        m.box_bounds(boilers, bx - 3.6, bx + 3.6, 2.70, 4.35,
                     zc - 1.75, zc + 1.75, tile=4.0)
        # upper steam drum along X
        m.cylinder(boiler_metal, (bx - 3.95, 4.75, zc),
                   (bx + 3.95, 4.75, zc), 0.55, seg=10, caps=True, tile=4.0)
        # front furnace hatches / ash door on the aisle (+Z) face
        for hx in (-2.2, 0.0, 2.2):
            m.box_bounds(dark_metal, bx + hx - 0.40, bx + hx + 0.40,
                         1.15, 1.70, zc + 1.95, zc + 2.03, tile=2.0)
        m.box_bounds(dark_metal, bx - 1.2, bx + 1.2, 0.35, 0.95,
                     zc + 1.95, zc + 2.04, tile=2.0)
        # flue pipe up through the roof + steam riser
        m.cylinder(pipes, (bx, 4.35, -7.55), (bx, H + 2.8, -7.55), 0.42,
                   seg=8, caps=True, tile=4.0)
        m.collider((bx, (H + 2.8) * 0.5 + 2.2, -7.55), (0.30, 5.0, 0.30),
                   "flue pipe %.0f" % bx)
        m.cylinder(pipes, (bx, 5.25, zc), (bx, 9.45, zc), 0.16,
                   seg=6, caps=False, tile=2.0)
        m.box_bounds(dark_metal, bx - 0.22, bx + 0.22, 6.2, 6.6,
                     zc - 0.22, zc + 0.22, tile=1.0)
        m.collider((bx, 2.65, zc), (4.1, 2.65, 2.15),
                   "DKVR boiler %d" % (bi + 1))
    # horizontal main steam/water header (anchored wall-to-wall)
    m.cylinder(pipes, (X0 + 0.5, 9.5, -7.8), (X1 - 0.5, 9.5, -7.8), 0.35,
               seg=8, caps=True, tile=4.0)
    m.collider((0.0, 9.5, -7.8), (16.5, 0.30, 0.30), "horizontal pipe")
    # second lower header along the front of the boilers
    m.cylinder(pipes, (-12.5, 6.2, -3.3), (12.5, 6.2, -3.3), 0.22,
               seg=6, caps=False, tile=2.0)

    # ---- service gallery on the south wall (y=4.5) + stair at x=14
    GZ0, GZ1 = 6.35, 8.35
    m.box_bounds(gallery, X0 + 0.3, X1 - 0.3, 4.35, 4.50, GZ0, GZ1)
    for bx in (-15.0, -11.0, -7.0, -3.0, 1.0, 5.0, 9.0, 13.0):
        m.beam(metal, (bx, 3.15, Z1 - 0.35), (bx, 4.35, GZ0 + 0.15), 0.10)
        m.collider((bx, 3.75, 7.5), (0.07, 0.62, 0.80),
                   "gallery bracket %.0f" % bx)
    m.railing(metal, X0 + 0.5, GZ0, X1 - 0.5, GZ0, 4.50,
              height=0.95, spacing=2.5)
    m.stairs(stairs, 14.0, 1.2, -0.6, 6.25, 0.0, 4.50, steps=12)
    m.collider((0.0, 4.42, 7.35), (16.6, 0.18, 1.0), "service gallery")
    m.collider((14.0, 0.75, 0.6), (0.62, 0.75, 1.5), "gallery stair lower")
    m.collider((14.0, 2.05, 3.7), (0.62, 1.2, 1.6), "gallery stair upper")

    # ---- equipment: deaerator, feed pumps, ash bin, smoke exhauster
    # deaerator D1.2 x 3 m on stands along the west wall
    m.cylinder(metal, (-14.7, 3.0, -2.2), (-14.7, 3.0, 0.8), 0.62,
               seg=8, caps=True, tile=3.0)
    m.collider((-14.7, 3.0, -0.7), (0.64, 0.64, 1.52), "deaerator")
    for zc2 in (-1.8, 0.4):
        m.box_bounds(metal, -15.1, -14.3, 0.0, 2.55, zc2 - 0.2,
                     zc2 + 0.2, tile=2.0)
        m.collider((-14.7, 1.275, zc2), (0.40, 1.275, 0.20),
                   "deaerator stand")
    # two feed pumps on a skid
    for pz in (1.85, 3.05):
        m.box_bounds(boiler_metal, -15.4, -14.0, 0.0, 0.20,
                     pz - 0.45, pz + 0.45, tile=2.0)
        m.box_bounds(metal, -15.2, -14.2, 0.20, 0.85,
                     pz - 0.32, pz + 0.32, tile=2.0)
        m.cylinder(pipes, (-14.55, 0.55, pz), (-14.55, 0.55, pz + 0.65),
                   0.09, seg=6, caps=False, tile=1.5)
    m.collider((-14.7, 0.43, 2.45), (0.72, 0.43, 1.10), "feed pumps")
    # ash/coal bin near the west wall
    m.box_bounds(dark_metal, -15.4, -13.8, 0.0, 1.25, -4.1, -2.9,
                 tile=2.0)
    m.collider((-14.6, 0.625, -3.5), (0.80, 0.625, 0.60), "ash bin")
    # smoke exhauster + motor on the east side
    m.box_bounds(boiler_metal, 13.8, 15.8, 0.0, 0.30, -3.2, -1.4,
                 tile=3.0)
    m.cylinder(metal, (14.2, 0.85, -2.3), (15.4, 0.85, -2.3), 0.55,
               seg=8, caps=True, tile=3.0)
    m.box_bounds(metal, 14.9, 15.7, 0.30, 1.25, -2.75, -1.85, tile=2.0)
    m.collider((14.8, 0.78, -2.3), (1.05, 0.78, 0.95), "smoke exhauster")
    # telfer beam over the boiler fronts + trolley/hook
    m.box_bounds(metal, -15.8, 15.8, 7.52, 7.74, -4.32, -4.08, tile=4.0)
    m.box_bounds(dark_metal, -10.3, -9.5, 7.10, 7.52, -4.42, -3.98,
                 tile=2.0)
    m.box_bounds(metal, -9.98, -9.82, 5.60, 7.10, -4.25, -4.09, tile=1.0)
    m.box_bounds(dark_metal, -10.06, -9.74, 5.30, 5.60, -4.25, -3.93,
                 tile=1.0)
    m.collider((0.0, 7.63, -4.2), (15.8, 0.12, 0.14), "telfer beam")

    # rubble under the roof breach
    m.box_bounds(rubble, -4.5, 4.5, 0.0, 1.2, -2.0, 3.2)
    m.box_bounds(rubble, -6.0, -2.0, 0.0, 0.9, 2.0, 5.5)
    m.box_bounds(rubble, 2.5, 6.0, 0.0, 0.6, 1.0, 4.0)
    m.collider((0.0, 0.6, 0.6), (4.6, 0.6, 2.7), "brick rubble")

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
        "dkvr_boilers": [[-8.25, 0.0, -5.8, 8.5, 4.7, 5.2],
                         [8.25, 0.0, -5.8, 8.5, 4.7, 5.2]],
        "gallery_y": 4.5, "gallery_z": [6.35, 8.35],
    }
    m.notes = ("Two DKVR-6,5-13 boilers (8.5x4.7x5.2), deaerator, feed pumps, "
               "ash bin, smoke exhauster, south-wall service gallery y=4.5, "
               "stair x=14, flues and telfer beam. Doors + 8x6 roof breach are "
               "the flight paths; colliders hug visible geometry.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
