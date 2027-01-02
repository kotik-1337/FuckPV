"""Build bv3_cex1 - main production hall "ЦЕХ №1" (120x72x24 m, T-011).

Three 24 m bays (z -36..-12, -12..12, 12..36), concrete walls h=14, gabled
roof with ridge monitors (y 21..23.7) and two 12x4 m collapsed roof openings,
44 columns 0.6x0.6 on a 12 m grid, crane runway beams y=9.5, two overhead
cranes, north mezzanine y=7 with railing/stairs/rooms, south gallery y=4,
4 gates (8x6 west/east, 6x5 south/north), side doors 2.2x2.1, broken window
bands y=8..11, interior machines/lamps and Russian mesh-text signs.

Local frame: x -60..60 (east +X), z -36..36 (south +Z), y up (base 0).
Placement in level: centre at canonical (40, 0, 4) => west gate local x=-60
lands at global x=-20, south gate local z=+36 at global z=40.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_cex1"

X0, X1 = -60.0, 60.0
Z0, Z1 = -36.0, 36.0
WT = 0.5           # wall thickness
WALL_H = 14.0
EAVE_Y = 14.0
RIDGE_Y = 21.0
MON_W = 4.0        # monitor / roof opening width in z
MON_TOP = 23.7

BAYS = ((-24.0, -36.0, -12.0), (0.0, -12.0, 12.0), (24.0, 12.0, 36.0))
COL_X = [X0 + 12.0 * i for i in range(11)]  # -60..60 step 12 (11 lines)
COL_Z = [Z0, -12.0, 12.0, Z1]               # 4 lines => 44 columns

GATE_W = (Z0 - Z0, 0.0)  # placeholder to keep linters calm


def roof_slab(m, part, xa, xb, z_eave, z_ridge, y_eave, y_ridge, mat_tile=4.0):
    """One sloped roof half (thin oriented box) spanning xa..xb."""
    p0 = (0.0, y_eave, z_eave)
    p1 = (0.0, y_ridge, z_ridge)
    dz = z_ridge - z_eave
    dy = y_ridge - y_eave
    ez = C.vnorm((0.0, dy, dz))
    ex = (1.0, 0.0, 0.0)
    ey = C.vcross(ez, ex)
    mid = (0.0, (y_eave + y_ridge) * 0.5, (z_eave + z_ridge) * 0.5)
    m.box_oriented(part, ((xa + xb) * 0.5, mid[1], mid[2]),
                   (xb - xa, 0.28, math.hypot(dy, dz)), ex, ey, ez,
                   tile=mat_tile)


def build():
    names = [
        "mat_concrete", "mat_concrete_dark", "mat_concrete_light",
        "mat_brick_soot", "mat_roof_rust", "mat_metal", "mat_metal_light",
        "mat_metal_dark", "mat_glass_dark", "mat_corr_rust", "mat_rust",
        "mat_paint_yellow", "mat_paint_green", "mat_wood_dark",
        "mat_cold_lamp", "mat_sodium_lamp", "mat_sign_dark",
        "mat_sign_white", "mat_sign_yellow",         "mat_sign_white_lit",
    ]
    m = C.Model(ASSET_ID, "Main production hall CEX No.1 120x72x24 with interior",
                names)

    walls = m.part("walls", "mat_concrete", collider=False)
    plinth = m.part("plinth", "mat_brick_soot")
    floor = m.part("floor", "mat_concrete_dark")
    columns = m.part("columns", "mat_concrete")
    roof = m.part("roof", "mat_roof_rust")
    roof_cap = m.part("roof_cap", "mat_roof_rust")
    roof_frames = m.part("roof_frames", "mat_metal")
    roof_glass = m.part("roof_glass", "mat_glass_dark")
    roof_debris = m.part("roof_debris", "mat_metal")
    trusses = m.part("trusses", "mat_metal")
    crane_beams = m.part("crane_beams", "mat_metal")
    cranes = m.part("cranes", "mat_paint_yellow")
    crane_metal = m.part("crane_metal", "mat_metal")
    mezz = m.part("mezzanine", "mat_concrete")
    mezz_wall = m.part("mezzanine_wall", "mat_concrete")
    mezz_rail = m.part("mezzanine_railing", "mat_metal")
    gallery = m.part("gallery", "mat_concrete")
    gallery_rail = m.part("gallery_railing", "mat_metal")
    stairs = m.part("stairs", "mat_metal")
    gate_frame = m.part("gate_frames", "mat_metal")
    gate_leaves = m.part("gate_leaves", "mat_corr_rust")
    doors = m.part("doors", "mat_rust")
    windows = m.part("windows", "mat_glass_dark")
    mullions = m.part("window_mullions", "mat_metal")
    machines = m.part("machines", "mat_metal")
    machines_paint = m.part("machines_paint", "mat_paint_green")
    furniture = m.part("furniture", "mat_wood_dark")
    lamp_metal = m.part("lamps_metal", "mat_metal")
    lamp_lens = m.part("lamps_lens", "mat_cold_lamp")
    gate_lamps = m.part("gate_lamps", "mat_sodium_lamp")
    sign_panels = m.part("sign_panels", "mat_sign_dark")
    sign_white = m.part("signs_white", "mat_sign_white")
    sign_yellow = m.part("signs_yellow", "mat_sign_yellow")
    sign_lit = m.part("signs_lit", "mat_sign_white_lit")

    # ------------------------------------------------------------------ floor
    # Extends to the outer wall faces (X0-0.25..X1+0.25) so it fully covers
    # the hole cut in the level ground partition under the building and the
    # interior floor never z-fights with the terrain (PO T-016 item 2).
    m.box_bounds(floor, X0 - 0.25, X1 + 0.25, -0.30, 0.0,
                 Z0 - 0.25, Z1 + 0.25, tile=6.0)

    # ------------------------------------------------------------------ walls
    west_holes = [(-4.0, 4.0, 0.0, 6.0),      # west gate 8x6 (global z=4)
                  (-25.1, -22.9, 0.0, 2.1)]   # west side door 2.2x2.1
    east_holes = [(-4.0, 4.0, 0.0, 6.0),      # east gate 8x6
                  (22.9, 25.1, 0.0, 2.1)]     # east side door
    south_holes = [(-3.0, 3.0, 0.0, 5.0)]     # south gate 6x5 (global x=40)
    north_holes = [(-3.0, 3.0, 0.0, 5.0)]     # north gate 6x5
    # T-016: ribbon window band y 8.2..10.8 is a REAL opening in the visual
    # wall; the glazing sits recessed at the wall centreline.  The old glass
    # box pasted 1 cm in front of the outer face z-fought with the wall in
    # the 16-bit depth reference render (vertical dash moire on all four
    # facades).  Colliders below still use only the gate/door holes so the
    # wall stays solid for flight.
    bw0, bw1 = 8.2, 10.8
    west_vis = west_holes + [(Z0 + 2.0, Z1 - 2.0, bw0, bw1)]
    east_vis = east_holes + [(Z0 + 2.0, Z1 - 2.0, bw0, bw1)]
    south_vis = south_holes + [(X0 + 2.0, X1 - 2.0, bw0, bw1)]
    north_vis = north_holes + [(X0 + 2.0, X1 - 2.0, bw0, bw1)]
    m.wall_x(walls, X0, Z0, Z1, 0.0, WALL_H, WT, holes=west_vis)
    m.wall_x(walls, X1, Z0, Z1, 0.0, WALL_H, WT, holes=east_vis)
    m.wall_z(walls, Z1, X0, X1, 0.0, WALL_H, WT, holes=south_vis)
    m.wall_z(walls, Z0, X0, X1, 0.0, WALL_H, WT, holes=north_vis)
    # brick plinth strip (outside, 1.1 m) segmented around gates/doors.
    # T-016: it used to sit INSIDE the 0.5 m wall thickness (outer face
    # +-0.09 vs wall +-0.25), hidden and z-fighting through the wall in
    # the 16-bit depth buffer; now it is 12 cm proud of the outer face.
    for x, holes in ((X0 - 0.31, west_holes), (X1 + 0.31, east_holes)):
        zs = sorted({Z0, Z1} | {h[0] for h in holes} | {h[1] for h in holes})
        for i in range(len(zs) - 1):
            a, b = zs[i], zs[i + 1]
            mid = (a + b) * 0.5
            blocked = any(h[0] <= mid <= h[1] and h[2] <= 0.6
                          for h in holes)
            if not blocked:
                m.box_bounds(plinth, x - 0.06, x + 0.06, 0.0, 1.1, a, b)
    for z, holes in ((Z1 + 0.31, south_holes), (Z0 - 0.31, north_holes)):
        xs = sorted({X0, X1} | {h[0] for h in holes} | {h[1] for h in holes})
        for i in range(len(xs) - 1):
            a, b = xs[i], xs[i + 1]
            mid = (a + b) * 0.5
            blocked = any(h[0] <= mid <= h[1] and h[2] <= 0.6
                          for h in holes)
            if not blocked:
                m.box_bounds(plinth, a, b, 0.0, 1.1, z - 0.06, z + 0.06)

    # wall colliders (holes respected)
    m.colliders_wall_x(X0, Z0, Z1, 0.0, WALL_H, WT, west_holes)
    m.colliders_wall_x(X1, Z0, Z1, 0.0, WALL_H, WT, east_holes)
    m.colliders_wall_z(Z1, X0, X1, 0.0, WALL_H, WT, south_holes)
    m.colliders_wall_z(Z0, X0, X1, 0.0, WALL_H, WT, north_holes)

    # window bands y=8.2..10.8 (dark broken glass + mullions) recessed into
    # the real wall openings cut above (T-016: no coplanar paste-on glazing)
    for x in (X0, X1):
        m.box_bounds(windows, x - 0.05, x + 0.05, bw0, bw1,
                     Z0 + 2.0, Z1 - 2.0, tile=4.0)
        for i in range(11):
            z = Z0 + 4.0 + i * 4.2
            m.box_bounds(mullions, x - 0.09, x + 0.09, bw0, bw1,
                         z - 0.08, z + 0.08)
    for z in (Z0, Z1):
        m.box_bounds(windows, X0 + 2.0, X1 - 2.0, bw0, bw1,
                     z - 0.05, z + 0.05, tile=4.0)
        for i in range(12):
            x = X0 + 3.0 + i * 4.9
            m.box_bounds(mullions, x - 0.08, x + 0.08, bw0, bw1,
                         z - 0.09, z + 0.09)

    # ---------------------------------------------------------------- columns
    for cx in COL_X:
        for cz in COL_Z:
            m.box_bounds(columns, cx - 0.3, cx + 0.3, 0.0, WALL_H,
                         cz - 0.3, cz + 0.3)
            m.collider((cx, WALL_H * 0.5, cz), (0.3, WALL_H * 0.5, 0.3),
                       "column 0.6x0.6")

    # -------------------------------------------------------------- roof/trusses
    hole_centers = (-20.0, 30.0)   # local x of collapsed 12x4 openings
    hole_half = 6.0
    for bay_i, (zc, z_a, z_b) in enumerate(BAYS):
        # x segments split around collapsed openings only on middle bay (zc=0)
        cuts = [X0, X1]
        if bay_i == 1:
            for hc in hole_centers:
                cuts += [hc - hole_half, hc + hole_half]
        cuts = sorted(set(cuts))
        for i in range(len(cuts) - 1):
            xa, xb = cuts[i], cuts[i + 1]
            mid = (xa + xb) * 0.5
            is_hole = bay_i == 1 and any(
                abs(mid - hc) < hole_half for hc in hole_centers)
            # T-021: roof slabs always cover the two slopes; the collapsed
            # opening is the 12x4 m ridge-monitor strip z -2..2 (was 12x24
            # because the old `continue` skipped the whole roof halves).
            roof_slab(m, roof, xa, xb, z_a, zc - MON_W * 0.5, EAVE_Y, RIDGE_Y)
            roof_slab(m, roof, xa, xb, z_b, zc + MON_W * 0.5, EAVE_Y, RIDGE_Y)
            if is_hole:
                # torn monitor rim around the 12x4 opening
                for zz in (zc - MON_W * 0.5, zc + MON_W * 0.5):
                    m.box_bounds(roof_frames, xa, xb, RIDGE_Y - 0.10,
                                 RIDGE_Y + 0.10, zz - 0.10, zz + 0.10)
                for xx in (xa, xb):
                    m.box_bounds(roof_frames, xx - 0.10, xx + 0.10,
                                 RIDGE_Y - 0.10, RIDGE_Y + 0.18,
                                 zc - MON_W * 0.5 - 0.10,
                                 zc + MON_W * 0.5 + 0.10)
                # bent sheets hang from the rim (anchored at the opening
                # edge, colliders wrap each beam so the drone cannot pass
                # through visible metal)
                for k, xx in enumerate((xa + 1.4, xb - 1.4)):
                    b0 = (xx, RIDGE_Y + 0.06, zc - MON_W * 0.5)
                    b1 = (xx + (0.5 if k == 0 else -0.5), RIDGE_Y - 1.15,
                          zc - MON_W * 0.35)
                    m.beam(roof_debris, b0, b1, 0.16)
                    m.collider(
                        ((b0[0] + b1[0]) * 0.5, (b0[1] + b1[1]) * 0.5,
                         (b0[2] + b1[2]) * 0.5),
                        (abs(b1[0] - b0[0]) * 0.5 + 0.16,
                         abs(b1[1] - b0[1]) * 0.5 + 0.12,
                         abs(b1[2] - b0[2]) * 0.5 + 0.16),
                        "roof debris beam")
                    b0 = (xx, RIDGE_Y + 0.06, zc + MON_W * 0.5)
                    b1 = (xx + (-0.4 if k == 0 else 0.4), RIDGE_Y - 1.0,
                          zc + MON_W * 0.35)
                    m.beam(roof_debris, b0, b1, 0.16)
                    m.collider(
                        ((b0[0] + b1[0]) * 0.5, (b0[1] + b1[1]) * 0.5,
                         (b0[2] + b1[2]) * 0.5),
                        (abs(b1[0] - b0[0]) * 0.5 + 0.16,
                         abs(b1[1] - b0[1]) * 0.5 + 0.16,
                         abs(b1[2] - b0[2]) * 0.5 + 0.16),
                        "roof debris beam")
                continue
            # ridge monitor (aeration skylight): glazed sides + cap
            m.box_bounds(roof_glass, xa, xb, RIDGE_Y, MON_TOP - 0.35,
                         zc - MON_W * 0.5 + 0.05, zc - MON_W * 0.5 + 0.17)
            m.box_bounds(roof_glass, xa, xb, RIDGE_Y, MON_TOP - 0.35,
                         zc + MON_W * 0.5 - 0.17, zc + MON_W * 0.5 - 0.05)
            # monitor rails/frames
            for zz in (zc - MON_W * 0.5 + 0.11, zc + MON_W * 0.5 - 0.11):
                m.box_bounds(roof_frames, xa, xb, RIDGE_Y - 0.08,
                             RIDGE_Y + 0.12, zz - 0.06, zz + 0.06)
                m.box_bounds(roof_frames, xa, xb, MON_TOP - 0.42,
                             MON_TOP - 0.22, zz - 0.06, zz + 0.06)
            # vertical monitor ribs every ~6 m
            n_ribs = max(1, int(round((xb - xa) / 6.0)))
            for k in range(n_ribs + 1):
                xx = xa + (xb - xa) * k / n_ribs
                for zz in (zc - MON_W * 0.5 + 0.11, zc + MON_W * 0.5 - 0.11):
                    m.box_bounds(roof_frames, xx - 0.07, xx + 0.07,
                                 RIDGE_Y, MON_TOP - 0.35,
                                 zz - 0.07, zz + 0.07)
            # monitor cap slab
            m.box_bounds(roof_cap, xa - 0.1, xb + 0.1, MON_TOP - 0.22,
                         MON_TOP, zc - MON_W * 0.5 - 0.25,
                         zc + MON_W * 0.5 + 0.25)
            # gable end fills at xa/xb for end segments
        # gable ends (triangular-ish infill simplified as stepped boxes)
        for xg in (X0, X1):
            sign_in = 1.0 if xg == X0 else -1.0
            for k, (zz, yy) in enumerate(((zc - 9.0, 16.0), (zc, 20.5),
                                          (zc + 9.0, 16.0))):
                m.box_bounds(walls, xg - 0.25 * sign_in, xg + 0.25 * sign_in,
                             WALL_H, yy + 0.8, zz - 1.8, zz + 1.8)
    # roof trusses at every column line (11 frames x 3 bays)
    for xg in COL_X:
        for zc, z_a, z_b in BAYS:
            m.beam(trusses, (xg, 13.4, z_a), (xg, 13.4, z_b), 0.22)
            m.beam(trusses, (xg, 13.5, z_a), (xg, 20.4, zc - MON_W * 0.5),
                   0.16)
            m.beam(trusses, (xg, 13.5, z_b), (xg, 20.4, zc + MON_W * 0.5),
                   0.16)
            m.beam(trusses, (xg, 13.4, zc), (xg, 20.4, zc), 0.14)

    # ------------------------------------------------------ crane runway beams
    for cz in (-12.0, 12.0):
        m.box_bounds(crane_beams, X0 + 0.3, X1 - 0.3, 9.25, 9.75,
                     cz - 0.25, cz + 0.25, tile=2.0)
        m.box_bounds(crane_metal, X0 + 0.3, X1 - 0.3, 9.75, 9.87,
                     cz - 0.06, cz + 0.06, tile=2.0)
        m.collider((0.0, 9.5, cz), (60.0, 0.35, 0.3), "crane runway")
    # overhead cranes (bridge across z -12..12), two poses
    for ci, (bx, tz, hook_y) in enumerate(((-28.0, 3.0, 6.4),
                                          (24.0, -4.0, 7.0))):
        m.box_bounds(cranes, bx - 0.45, bx + 0.45, 9.95, 10.85,
                     -11.7, 11.7, tile=2.0)
        m.box_bounds(crane_metal, bx - 0.7, bx + 0.7, 10.85, 11.5,
                     -12.0, -10.8, tile=2.0)
        m.box_bounds(crane_metal, bx - 0.7, bx + 0.7, 10.85, 11.5,
                     10.8, 12.0, tile=2.0)
        # trolley on top of bridge
        m.box_bounds(crane_metal, bx - 0.9, bx + 0.9, 10.85, 11.65,
                     tz - 1.2, tz + 1.2, tile=2.0)
        # hoist cable (thin, non-colliding) + hook block
        for dx in (-0.25, 0.25):
            m.cylinder(crane_metal, (bx + dx, hook_y + 1.0, tz),
                       (bx + dx, 10.85, tz), 0.04, seg=5, caps=False)
        m.box_bounds(cranes, bx - 0.45, bx + 0.45, hook_y, hook_y + 0.8,
                     tz - 0.35, tz + 0.35)
        m.box_bounds(crane_metal, bx - 0.12, bx + 0.12, hook_y - 0.5,
                     hook_y, tz - 0.12, tz + 0.12)
        m.collider((bx, 10.4, 0.0), (0.55, 0.5, 12.0),
                   "crane bridge %d" % (ci + 1))

    # ------------------------------------------------------- mezzanine y=7.0
    m.box_bounds(mezz, X0 + 0.25, X1 - 0.25, 6.85, 7.0, Z0 + 0.25, -28.0,
                 tile=4.0)
    m.collider((0.0, 6.925, (Z0 + 0.25 - 28.0) * 0.5),
               (59.75, 0.2, (-28.0 - (Z0 + 0.25)) * 0.5), "mezzanine slab")
    m.railing(mezz_rail, X0 + 0.6, -28.0, X1 - 0.6, -28.0, 7.0,
              height=1.05, spacing=2.4)
    # inner wall under mezzanine with 3 doors 1.2x2.1
    door_centers = (-42.0, 0.0, 42.0)
    iw_holes = [(dc - 0.6, dc + 0.6, 0.0, 2.1) for dc in door_centers]
    m.wall_z(mezz_wall, -28.0, X0 + 0.25, X1 - 0.25, 0.0, 6.8, 0.25,
             holes=iw_holes)
    m.colliders_wall_z(-28.0, X0 + 0.25, X1 - 0.25, 0.0, 6.8, 0.25, iw_holes)
    # room partitions under mezzanine
    for px in (-24.0, 24.0):
        m.wall_x(mezz_wall, px, Z0 + 0.25, -28.0, 0.0, 6.8, 0.22)
        m.collider((px, 3.4, (Z0 + 0.25 - 28.0) * 0.5),
                   (0.11, 3.4, (-28.0 - (Z0 + 0.25)) * 0.5), "room partition")
    # room doors (ajar leaves)
    for dc in door_centers:
        m.box_bounds(doors, dc - 0.6, dc - 0.52, 0.0, 2.05,
                     -28.0, -29.4)
    # two stairs to mezzanine (local x=-36, +24), rise 7 m over 10 m
    for sx in (-36.0, 24.0):
        m.stairs(stairs, sx, 1.4, -18.0, -28.0, 0.0, 7.0, steps=18)

    # ------------------------------------------------------- south gallery y=4
    m.box_bounds(gallery, X0 + 0.25, X1 - 0.25, 3.85, 4.0, 33.25, Z1 - 0.25,
                 tile=4.0)
    m.collider((0.0, 3.925, (33.25 + Z1 - 0.25) * 0.5),
               (59.75, 0.2, (Z1 - 0.25 - 33.25) * 0.5), "south gallery slab")
    m.railing(gallery_rail, X0 + 0.6, 33.25, X1 - 0.6, 33.25, 4.0,
              height=1.0, spacing=2.4)
    m.stairs(stairs, 48.0, 1.4, 24.0, 33.25, 0.0, 4.0, steps=12)

    # --------------------------------------------------------------- gates
    # west gate (x=-60, z -4..4, y 0..6)
    for gx, sgn, gt, zc in ((X0, -1.0, "ВОРОТА №1", 0.0),
                            (X1, 1.0, "ВОРОТА №2", 0.0)):
        for zz in (-4.15, 4.15):
            m.box_bounds(gate_frame, gx - 0.36, gx + 0.36, 0.0, 6.35,
                         zz - 0.18, zz + 0.18)
        m.box_bounds(gate_frame, gx - 0.36, gx + 0.36, 6.0, 6.35,
                     -4.3, 4.3)
        # opened leaves folded outward along wall
        m.box_bounds(gate_leaves, gx + sgn * 0.15,
                     gx + sgn * 4.1, 0.15, 5.85, -4.2, -4.05)
        m.box_bounds(gate_leaves, gx + sgn * 0.15,
                     gx + sgn * 4.1, 0.15, 5.85, 4.05, 4.2)
    # south gate (z=36, x -3..3, y 0..5)
    for xx in (-3.15, 3.15):
        m.box_bounds(gate_frame, xx - 0.18, xx + 0.18, 0.0, 5.3,
                     Z1 - 0.36, Z1 + 0.36)
    m.box_bounds(gate_frame, -3.3, 3.3, 5.0, 5.3, Z1 - 0.36, Z1 + 0.36)
    m.box_bounds(gate_leaves, -3.2, -3.05, 0.15, 4.85, Z1 + 0.15, Z1 + 3.3)
    m.box_bounds(gate_leaves, 3.05, 3.2, 0.15, 4.85, Z1 + 0.15, Z1 + 3.3)
    # north gate (z=-36, x -3..3, y 0..5)
    for xx in (-3.15, 3.15):
        m.box_bounds(gate_frame, xx - 0.18, xx + 0.18, 0.0, 5.3,
                     Z0 - 0.36, Z0 + 0.36)
    m.box_bounds(gate_frame, -3.3, 3.3, 5.0, 5.3, Z0 - 0.36, Z0 + 0.36)
    m.box_bounds(gate_leaves, -3.2, -3.05, 0.15, 4.85, Z0 - 2.9, Z0 - 0.15)
    m.box_bounds(gate_leaves, 3.05, 3.2, 0.15, 4.85, Z0 - 2.9, Z0 - 0.15)
    # side door leaves (ajar, flat against inner wall)
    for gx, sgn, zc in ((X0, 1.0, -24.0), (X1, -1.0, 24.0)):
        m.box_bounds(doors, gx + sgn * 0.35, gx + sgn * 0.43, 0.0, 2.05,
                     zc - 2.1, zc - 0.05)

    # ---------------------------------------------------- machines / furniture
    machine_specs = ((-30.0, -20.0, 4.0, 2.0, 1.5),
                     (0.0, -20.0, 4.0, 2.0, 1.5),
                     (30.0, -20.0, 4.0, 2.0, 1.5),
                     (30.0, 20.0, 4.0, 2.0, 1.5))
    for (mx, mz, sx, sy, sz) in machine_specs:
        m.box_bounds(machines, mx - sx * 0.5, mx + sx * 0.5, 0.0, sy,
                     mz - sz * 0.5, mz + sz * 0.5, tile=2.0)
        m.box_bounds(machines_paint, mx - sx * 0.35, mx + sx * 0.35,
                     sy, sy + 0.55, mz - sz * 0.3, mz + sz * 0.3, tile=2.0)
        m.collider((mx, sy * 0.5 + 0.15, mz), (sx * 0.5, sy * 0.5 + 0.15,
                                               sz * 0.5), "machine base")
    # workbenches/lockers inside rooms under the mezzanine
    for (fx, fz, fw, fh, fd) in ((-52.0, -33.8, 2.6, 0.9, 0.9),
                                 (-8.0, -33.9, 3.0, 1.9, 0.7),
                                 (10.0, -33.9, 2.2, 1.8, 0.6),
                                 (52.0, -33.6, 2.4, 0.85, 0.8)):
        m.box_bounds(furniture, fx - fw * 0.5, fx + fw * 0.5, 0.0, fh,
                     fz - fd * 0.5, fz + fd * 0.5, tile=2.0)

    # ------------------------------------------------------- hanging lamps
    lamp_pos = [(-48.0, -24.0), (-24.0, -24.0), (0.0, -24.0),
                (24.0, -24.0), (48.0, -24.0),
                (-42.0, 0.0), (-18.0, 0.0), (6.0, 0.0), (30.0, 0.0),
                (54.0, 0.0),
                (-24.0, 24.0), (6.0, 24.0), (36.0, 24.0)]
    for (lx, lz) in lamp_pos:
        m.cylinder(lamp_metal, (lx, 13.4, lz), (lx, 11.2, lz), 0.03,
                   seg=4, caps=False)
        m.cylinder(lamp_metal, (lx, 11.2, lz), (lx, 10.7, lz), 0.42, 0.22,
                   seg=8, caps=True)
        m.box_bounds(lamp_lens, lx - 0.16, lx + 0.16, 10.62, 10.72,
                     lz - 0.16, lz + 0.16)
    # warm sodium lights at west/east gates (outside, on wall brackets)
    for gx, sgn in ((X0, -1.0), (X1, 1.0)):
        m.box_bounds(lamp_metal, gx + sgn * 0.3, gx + sgn * 0.95,
                     6.7, 6.8, -0.08, 0.08)
        m.box_bounds(lamp_metal, gx + sgn * 0.85, gx + sgn * 1.15,
                     6.42, 6.78, -0.2, 0.2)
        m.box_bounds(gate_lamps, gx + sgn * 0.88, gx + sgn * 1.12,
                     6.44, 6.5, -0.16, 0.16)

    # -------------------------------------------------------------- signs
    # T-019: facade «ЦЕХ №1» now comes from the 1024x256 hero decals placed
    # in bv3_zones (one per facade, Russo One), so no duplicate mesh signs
    # here.  All interior plates are flat front-facing mesh text (PT Sans
    # Narrow Bold), attached flush to the inner wall faces, clear of
    # columns (x = -60 + 12k, z = -36 / -12 / 12 / 36) and the glazing band
    # y 8.2..10.8.  No red plates (yellow/ivory only).
    m.sign(sign_panels, sign_yellow, "ВОРОТА №1", (X0 - 0.31, 6.85, 0.0),
           2.6, 0.55, yaw=-90)
    m.sign(sign_panels, sign_yellow, "ВОРОТА №2", (X1 + 0.31, 6.85, 0.0),
           2.6, 0.55, yaw=90)
    m.sign(sign_panels, sign_yellow, "ВОРОТА №3", (0.0, 5.75, Z1 + 0.31),
           2.6, 0.55, yaw=0)
    m.sign(sign_panels, sign_yellow, "ВОРОТА №4", (0.0, 5.75, Z0 - 0.31),
           2.6, 0.55, yaw=180)
    # interior bay / safety signs (inner wall faces + 0.06 panel thickness)
    m.sign(sign_panels, sign_white, "ПРОЛЁТ 1", (-30.0, 11.7, Z0 + 0.31),
           2.4, 0.5, yaw=0)
    m.sign(sign_panels, sign_white, "ПРОЛЁТ 2", (X0 + 0.31, 11.7, -6.0),
           2.4, 0.5, yaw=90)
    m.sign(sign_panels, sign_white, "ПРОЛЁТ 3", (X1 - 0.31, 11.7, 6.0),
           2.4, 0.5, yaw=-90)
    m.sign(sign_panels, sign_yellow, "ОСТОРОЖНО: КРАН",
           (X0 + 0.31, 11.7, -20.0), 3.0, 0.5, yaw=90)
    m.sign(sign_panels, sign_yellow, "НЕ ВЛЕЗАЙ — УБЬЁТ!",
           (X1 - 0.31, 3.1, 18.0), 2.6, 0.5, yaw=-90)
    m.sign(sign_panels, sign_yellow, "ВЫСОКОЕ НАПРЯЖЕНИЕ",
           (X1 - 0.31, 4.4, 21.0), 3.2, 0.55, yaw=-90)
    m.sign(sign_panels, sign_yellow, "ОПАСНО", (30.0, 11.7, Z0 + 0.31),
           1.6, 0.45, yaw=0)
    m.sign(sign_panels, sign_white, "РАБОТАТЬ В КАСКЕ",
           (X0 + 0.31, 3.1, -24.0), 2.4, 0.45, yaw=90)
    m.sign(sign_panels, sign_white, "КУРИТЬ ЗАПРЕЩЕНО",
           (X1 - 0.31, 3.1, 24.0), 2.6, 0.45, yaw=-90)
    m.sign(sign_panels, sign_yellow, "ОГНЕОПАСНО", (-42.0, 2.75, -27.815),
           1.8, 0.4, yaw=0)

    # ------------------------------------------------------------- metadata
    m.origin_note = ("base y=0, centred x=-60..60, z=-36..36; local -Z = north "
                     "(bays z -36..-12, -12..12, 12..36)")
    m.placement = {
        "level_position": [40.0, 0.0, 4.0],
        "global_footprint_x": [-20.0, 100.0],
        "global_footprint_z": [-32.0, 40.0],
        "gates": {
            "west_8x6": {"local_x": -60.0, "local_z": 0.0, "y": 0.0},
            "east_8x6": {"local_x": 60.0, "local_z": 0.0, "y": 0.0},
            "south_6x5": {"local_x": 0.0, "local_z": 36.0, "y": 0.0},
            "north_6x5": {"local_x": 0.0, "local_z": -36.0, "y": 0.0},
            "west_door_2.2x2.1": {"local_x": -60.0, "local_z": -24.0},
            "east_door_2.2x2.1": {"local_x": 60.0, "local_z": 24.0},
        },
        "roof_openings_12x4": [
            {"local_x": -20.0, "local_z": 0.0, "y": 21.0},
            {"local_x": 30.0, "local_z": 0.0, "y": 21.0},
        ],
        "mezzanine": {"y": 7.0, "z": [-36.0, -28.0], "x": [-60.0, 60.0]},
        "south_gallery": {"y": 4.0, "z": [33.25, 36.0], "x": [-60.0, 60.0]},
        "columns_grid": {"x": COL_X, "z": COL_Z, "size": 0.6, "height": 14.0},
        "crane_bridges_y": 10.4,
    }
    m.notes = ("Interior is free-flight: 120 m through-bay (bay 2 z -12..12), "
               "mezzanine y=7 (rooms under), south gallery y=4, two 12x4 roof "
               "openings at local (-20,0) and (30,0); colliders exclude gates, "
               "doors and roof openings. Stair colliders are stepped boxes built "
               "in build_z03 (T-017). Signs are flat front-facing mesh text "
               "(Cyrillic, OFL PT Sans Narrow Bold via Blender).")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
