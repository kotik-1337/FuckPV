"""Build bv3_admin - factory management building 36x14x15 (4 floors) + canteen.

Brick/pilaster 4-storey block with hollow ground-floor through-corridor
2.4 m wide (fly-through from west to east side doors 2.2x2.1), solid upper
floors with window grids, entrance portico with 4 columns and canopy, flat
roof with parapet and exit booth, "ДОСКА ПОЧЁТА" board, canteen annex
16x10x5 with sign "СТОЛОВАЯ".  Signs: "ЗАВОДОУПРАВЛЕНИЕ", "ДИРЕКЦИЯ",
"ПРОФКОМ", "ДОСКА ПОЧЁТА", "СТОЛОВАЯ", "ВЫХОД".
Local: main block x -18..18, z -7..7; annex x 18..34, z 1.5..11.5.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_admin"
X0, X1 = -18.0, 18.0
Z0, Z1 = -7.0, 7.0
H = 15.0
WT = 0.5


def add_window_grid(m, part, frames, xs, floors, facade, fixed, skip=None,
                    tile=4.0):
    skip = skip or set()
    sgn = 1.0 if facade.endswith("+") else -1.0
    is_z = facade[0] == "z"

    def pq(prt, u0, u1, y0, y1, off):
        a = fixed + sgn * off
        if is_z:
            if sgn > 0:
                pts = [(u0, y0, a), (u1, y0, a), (u1, y1, a), (u0, y1, a)]
            else:
                pts = [(u1, y0, a), (u0, y0, a), (u0, y1, a), (u1, y1, a)]
            uvs = [(p[0] / tile, p[1] / tile) for p in pts]
        else:
            if sgn > 0:
                pts = [(a, y0, u1), (a, y0, u0), (a, y1, u0), (a, y1, u1)]
            else:
                pts = [(a, y0, u0), (a, y0, u1), (a, y1, u1), (a, y1, u0)]
            uvs = [(p[2] / tile, p[1] / tile) for p in pts]
        m.quad(prt, pts, uvs)

    for fi, yb in enumerate(floors):
        for xi, xc in enumerate(xs):
            if (xi, fi) in skip:
                continue
            y0, y1 = yb + 1.05, yb + 2.45
            lo, hi = xc - 0.75, xc + 0.75
            # T-021: dark glass quad + flat concrete frame strips
            pq(part, lo, hi, y0, y1, 0.32)
            pq(frames, lo - 0.10, lo, y0 - 0.10, y1 + 0.10, 0.38)
            pq(frames, hi, hi + 0.10, y0 - 0.10, y1 + 0.10, 0.38)
            pq(frames, lo, hi, y1, y1 + 0.10, 0.38)


def build():
    m = C.Model(ASSET_ID, "Factory management 36x14x15 (4 floors) with canteen annex",
                ["mat_brick_light", "mat_brick", "mat_concrete",
                 "mat_concrete_dark", "mat_concrete_light", "mat_roof_rust",
                 "mat_glass_dark", "mat_glass_blocks", "mat_metal",
                 "mat_rust", "mat_wood_dark", "mat_wood_grey",
                 "mat_cold_lamp", "mat_sign_dark", "mat_sign_white",
                 "mat_sign_yellow", "mat_sign_white_lit"])
    walls = m.part("walls", "mat_brick_light")
    seams = m.part("panel_seams", "mat_concrete_dark")
    plinth = m.part("plinth", "mat_brick")
    corridor_walls = m.part("corridor_walls", "mat_concrete")
    ceiling = m.part("corridor_ceiling", "mat_concrete_dark")
    floor_slabs = m.part("floors", "mat_concrete")
    furniture = m.part("furniture", "mat_wood_dark")
    furniture_light = m.part("furniture_light", "mat_wood_grey")
    kitchen = m.part("kitchen", "mat_concrete_dark")
    glass_blocks = m.part("glass_blocks", "mat_glass_blocks")
    lamps = m.part("lamps", "mat_cold_lamp")
    upper = m.part("upper_block", "mat_brick")
    roof = m.part("roof", "mat_roof_rust")
    roof_booth = m.part("roof_booth", "mat_concrete")
    windows = m.part("windows", "mat_glass_dark")
    frames = m.part("window_frames", "mat_concrete_light")
    portico = m.part("portico", "mat_concrete_light")
    columns = m.part("portico_columns", "mat_concrete_light")
    doors = m.part("doors", "mat_rust")
    annex_wall = m.part("annex_walls", "mat_brick")
    annex_roof = m.part("annex_roof", "mat_roof_rust")
    annex_frames = m.part("annex_frames", "mat_concrete_light")
    board = m.part("honor_board", "mat_sign_yellow")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")
    signs_lit = m.part("signs_lit", "mat_sign_white_lit")

    # ---- outer walls full height with west/east corridor doors and entrance
    west_holes = [(-1.1, 1.1, 0.0, 2.1)]
    east_holes = [(-1.1, 1.1, 0.0, 2.1)]
    south_holes = [(-7.1, -4.9, 0.0, 2.4)]  # main entrance door at x=-6
    m.wall_x(walls, X0, Z0, Z1, 0.0, H, WT, holes=west_holes)
    m.wall_x(walls, X1, Z0, Z1, 0.0, H, WT, holes=east_holes)
    m.wall_z(walls, Z1, X0, X1, 0.0, H, WT, holes=south_holes)
    m.wall_z(walls, Z0, X0, X1, 0.0, H, WT)
    m.colliders_wall_x(X0, Z0, Z1, 0.0, H, WT, west_holes)
    m.colliders_wall_x(X1, Z0, Z1, 0.0, H, WT, east_holes)
    m.colliders_wall_z(Z1, X0, X1, 0.0, H, WT, south_holes)
    m.colliders_wall_z(Z0, X0, X1, 0.0, H, WT)

    # ground floor through-corridor along X, z -1.2..1.2, height 3.3.
    # T-023: door openings into five ground-floor rooms on both sides.
    north_doors = [(-11.5, -10.5, 0.0, 2.05), (-0.5, 0.5, 0.0, 2.05),
                   (10.5, 11.5, 0.0, 2.05)]
    south_doors = [(-8.5, -7.5, 0.0, 2.05), (7.5, 8.5, 0.0, 2.05)]
    m.wall_z(corridor_walls, 1.2, X0 + 0.25, X1 - 0.25, 0.0, 3.3, 0.2,
             holes=south_doors)
    m.wall_z(corridor_walls, -1.2, X0 + 0.25, X1 - 0.25, 0.0, 3.3, 0.2,
             holes=north_doors)
    m.colliders_wall_z(1.2, X0 + 0.25, X1 - 0.25, 0.0, 3.3, 0.2, south_doors)
    m.colliders_wall_z(-1.2, X0 + 0.25, X1 - 0.25, 0.0, 3.3, 0.2, north_doors)
    m.box_bounds(ceiling, X0 + 0.25, X1 - 0.25, 3.3, 3.5, -1.35, 1.35)
    # room floors (top 1 cm below the corridor slab; no coplanar overlap)
    m.box_bounds(floor_slabs, X0 + WT, X1 - WT, -0.12, -0.01, Z0 + WT, -1.30)
    m.box_bounds(floor_slabs, X0 + WT, X1 - WT, -0.12, -0.01, 1.30, Z1 - WT)
    # room partitions: 3 north rooms, 2 south rooms
    for px in (-6.0, 6.0):
        m.wall_x(corridor_walls, px, Z0 + WT, -1.30, 0.0, 3.5, 0.2)
        m.colliders_wall_x(px, Z0 + WT, -1.30, 0.0, 3.5, 0.2)
    m.wall_x(corridor_walls, 0.0, 1.30, Z1 - WT, 0.0, 3.5, 0.2)
    m.colliders_wall_x(0.0, 1.30, Z1 - WT, 0.0, 3.5, 0.2)
    # ---- ground-floor room furniture (дирекция, бухгалтерия, профком,
    # приёмная, склад)
    # дирекция (N-left)
    m.box_bounds(furniture_light, -13.6, -11.9, 0.72, 0.79, -4.1, -3.3)
    for dx in (-13.55, -12.07):
        m.box_bounds(furniture, dx, dx + 0.12, 0.0, 0.72, -4.05, -3.35)
    m.box_bounds(furniture, -12.9, -12.45, 0.42, 0.48, -2.95, -2.5)
    m.box_bounds(furniture, -12.95, -12.45, 0.48, 0.98, -2.50, -2.44)
    m.box_bounds(furniture, -17.2, -16.5, 0.0, 1.9, -6.1, -5.1)
    m.box_bounds(furniture, -17.2, -16.6, 0.0, 1.2, -4.9, -4.3)
    m.collider((-12.75, 0.4, -3.7), (0.95, 0.4, 0.45), "director desk")
    m.collider((-16.85, 0.95, -5.6), (0.38, 0.95, 0.52), "director cabinet")
    # бухгалтерия (N-mid)
    for xc in (-4.55, 4.55):
        m.box_bounds(furniture_light, xc - 0.85, xc + 0.85, 0.72, 0.79,
                     -6.2, -5.4)
        for dx in (xc - 0.80, xc + 0.70):
            m.box_bounds(furniture, dx, dx + 0.10, 0.0, 0.72,
                         -6.15, -5.45)
        m.box_bounds(furniture, xc - 0.22, xc + 0.22, 0.42, 0.48,
                     -4.95, -4.50)
        m.box_bounds(furniture, xc - 0.24, xc + 0.24, 0.48, 0.96,
                     -4.50, -4.44)
    for cx in (-2.15, 1.85):
        m.box_bounds(furniture, cx, cx + 0.70, 0.0, 1.8, -6.3, -5.7)
    m.collider((-4.55, 0.4, -5.8), (0.9, 0.4, 0.45), "accounting desk W")
    m.collider((4.55, 0.4, -5.8), (0.9, 0.4, 0.45), "accounting desk E")
    # профком / архив (N-right)
    m.box_bounds(furniture_light, 8.0, 10.6, 0.72, 0.79, -5.8, -5.0)
    for dx in (8.05, 10.45):
        m.box_bounds(furniture, dx, dx + 0.12, 0.0, 0.72, -5.75, -5.05)
    m.box_bounds(furniture, 14.2, 16.8, 0.0, 2.1, -6.3, -5.8)
    m.box_bounds(furniture, 14.2, 16.8, 0.0, 2.1, -5.3, -4.8)
    m.collider((9.3, 0.4, -5.4), (1.35, 0.4, 0.42), "profkom table")
    # приёмная (S-left)
    m.box_bounds(furniture_light, -10.5, -8.5, 0.72, 0.79, 4.2, 5.0)
    for dx in (-10.45, -8.65):
        m.box_bounds(furniture, dx, dx + 0.12, 0.0, 0.72, 4.25, 4.95)
    m.box_bounds(furniture, -10.4, -8.6, 0.42, 0.48, 5.3, 5.7)
    m.box_bounds(furniture, -17.0, -16.3, 0.0, 1.8, 4.5, 5.6)
    m.collider((-9.5, 0.4, 4.6), (1.05, 0.4, 0.42), "reception table")
    # склад (S-right)
    for rx in (1.0, 4.0):
        m.box_bounds(furniture, rx, rx + 2.2, 0.0, 2.0, 5.6, 6.2)
    m.box_bounds(furniture, 12.0, 12.8, 0.0, 0.8, 5.2, 6.0)
    m.box_bounds(furniture, 13.0, 13.7, 0.0, 0.7, 5.3, 6.0)
    m.collider((3.6, 1.0, 5.9), (2.6, 1.0, 0.32), "storage racks")
    # room ceiling lamps (geometry; halos added in zone)
    for (lx, lz) in ((-11.8, -3.9), (0.0, -3.9), (11.8, -3.9),
                     (-8.8, 3.9), (8.8, 3.9)):
        m.box_bounds(lamps, lx - 0.30, lx + 0.30, 3.36, 3.42,
                     lz - 0.09, lz + 0.09)
    # solid upper block y 3.5..14.8 (floors 2-4 + roof deck)
    m.box_bounds(upper, X0 + WT, X1 - WT, 3.5, 14.8, Z0 + WT, Z1 - WT)
    m.collider((0.0, 9.15, 0.0), (17.5, 5.65, 6.5), "upper floors block")
    # floor under the corridor
    m.box_bounds(ceiling, X0 + 0.25, X1 - 0.25, -0.15, 0.0, -1.35, 1.35)

    # brick plinth 0..1.0 outside (skip west/east doors)
    for x in (X0 - 0.30, X1 + 0.30):
        m.box_bounds(plinth, x - 0.06, x + 0.06, 0.0, 1.0, Z0, -1.2)
        m.box_bounds(plinth, x - 0.06, x + 0.06, 0.0, 1.0, 1.2, Z1)
    m.box_bounds(plinth, X0, -7.2, 0.0, 1.0, Z1 + 0.24, Z1 + 0.36)
    m.box_bounds(plinth, -4.8, X1, 0.0, 1.0, Z1 + 0.24, Z1 + 0.36)
    m.box_bounds(plinth, X0, X1, 0.0, 1.0, Z0 - 0.36, Z0 - 0.24)

    # horizontal floor seams / panel joints (both long facades + ends)
    for f in range(1, 5):
        yy = 0.8 + (f - 1) * 3.5
        if yy > H - 0.4:
            yy = H - 0.4
        m.box_bounds(seams, X0, X1, yy - 0.07, yy + 0.07,
                     Z1 + 0.25, Z1 + 0.34)
        m.box_bounds(seams, X0, X1, yy - 0.07, yy + 0.07,
                     Z0 - 0.34, Z0 - 0.25)
    for xs in (X0 - 0.34, X1 + 0.34):
        for zz in (-3.5, 0.0, 3.5):
            m.box_bounds(seams, xs - 0.04, xs + 0.04, 0.8, H,
                         zz - 0.08, zz + 0.08)

    # ---- window grids: floors y base 0.8 + f*2.7 (4 floors)
    floors = [0.8 + f * 2.7 for f in range(4)]
    xs = [-14.0, -9.0, -3.0, 3.0, 9.0, 14.0]
    add_window_grid(m, windows, frames, xs, floors, "z+", Z1)
    add_window_grid(m, windows, frames, xs, floors, "z-", Z0)
    zs = [-3.5, 0.0, 3.5]
    add_window_grid(m, windows, frames, zs, floors, "x+", X1,
                    skip={(1, 0)})
    add_window_grid(m, windows, frames, zs, floors, "x-", X0,
                    skip={(1, 0)})

    # ---- main entrance portico at x -7.2..-4.8 on south facade
    m.box_bounds(portico, -8.4, -3.6, 0.0, 0.25, Z1, Z1 + 1.8, tile=2.0)
    m.box_bounds(portico, -8.4, -3.6, 0.25, 0.55, Z1 + 0.7, Z1 + 1.8, tile=2.0)
    m.box_bounds(portico, -8.3, -3.7, 3.4, 3.65, Z1, Z1 + 1.9, tile=2.0)
    for cx in (-8.0, -6.9, -5.1, -4.0):
        m.box_bounds(columns, cx - 0.22, cx + 0.22, 0.25, 3.4,
                     Z1 + 1.45, Z1 + 1.85, tile=2.0)
    m.collider((-6.0, 0.3, Z1 + 1.2), (2.4, 0.3, 0.9), "entrance steps")
    m.collider((-6.0, 1.9, Z1 + 1.65), (2.35, 1.7, 0.25), "portico")
    # open entrance door leaf (swung outward from the south wall face)
    m.box_bounds(doors, -7.1, -7.02, 0.55, 2.4, Z1 + 0.26, Z1 + 2.1)

    # ---- roof parapet + exit booth + vent
    m.box_bounds(roof, X0 + WT, X1 - WT, 14.8, 14.95, Z0 + WT, Z1 - WT)
    for (a, b, c, d) in ((X0, X1, Z0, Z0 + 0.35), (X0, X1, Z1 - 0.35, Z1),
                         (X0, X0 + 0.35, Z0, Z1), (X1 - 0.35, X1, Z0, Z1)):
        m.box_bounds(seams, a, b, 14.95, 15.55, c, d)
    m.box_bounds(roof_booth, 10.0, 12.8, 14.95, 17.1, -4.5, -1.8)
    m.box_bounds(roof_booth, 9.7, 13.1, 17.1, 17.3, -4.8, -1.5)
    m.collider((11.4, 16.03, -3.15), (1.4, 1.08, 1.35), "roof booth")
    m.collider((11.4, 17.2, -3.15), (1.7, 0.1, 1.65), "roof booth cap")
    m.box_bounds(frames, -10.0, -8.6, 14.95, 16.0, 2.0, 3.4)

    # ---- canteen annex 16x10x5 at x 18..34, z 1.5..11.5
    ax0, ax1, az0, az1 = X1, 34.0, 1.5, 11.5
    aw = 0.4
    ah = 5.0
    a_south = [(-4.0, -2.2, 0.0, 2.2)]  # door on annex south (local x 22..? use x 22.8..24.6)
    # convert to annex-local x coords: use absolute coords x. door at x 22.6..24.6
    a_south = [(22.6, 24.6, 0.0, 2.15)]
    a_east = []
    # walls: west wall shared with main block (not built), build N/S/E
    m.wall_z(annex_wall, az1, ax0, ax1, 0.0, ah, aw, holes=a_south)
    m.wall_z(annex_wall, az0, ax0, ax1, 0.0, ah, aw)
    m.wall_x(annex_wall, ax1, az0, az1, 0.0, ah, aw)
    m.wall_x(annex_wall, ax0, az0, az1, 0.0, ah, aw)
    m.box_bounds(annex_roof, ax0, ax1 + 0.2, ah, ah + 0.25, az0 - 0.2,
                 az1 + 0.2)
    m.collider((26.1, 5.125, 6.5), (8.1, 0.125, 5.2), "annex roof")
    # annex windows on outer faces (annex wall thickness 0.4 => +-0.2)
    for wx in (26.5, 29.0, 31.5):
        m.box_bounds(windows, wx - 0.9, wx + 0.9, 1.6, 3.0, az1 + 0.19,
                     az1 + 0.28)
        m.box_bounds(annex_frames, wx - 1.0, wx + 1.0, 1.48, 1.6,
                     az1 + 0.18, az1 + 0.34)
    m.box_bounds(windows, ax1 + 0.19, ax1 + 0.28, 1.6, 3.0, 5.0, 8.0)
    m.box_bounds(annex_frames, ax1 + 0.18, ax1 + 0.34, 1.48, 1.6, 4.8, 8.2)
    # door leaf open
    m.box_bounds(doors, 24.6, 24.68, 0.05, 2.1, az1 + 0.21, az1 + 1.3)
    m.colliders_wall_z(az1, ax0, ax1, 0.0, ah, aw, a_south)
    m.colliders_wall_z(az0, ax0, ax1, 0.0, ah, aw)
    m.colliders_wall_x(ax1, az0, az1, 0.0, ah, aw)
    m.colliders_wall_x(ax0, az0, az1, 0.0, ah, aw)

    # ---- T-023 canteen interior (fly-in through the 2.0x2.15 south door):
    # concrete floor, kitchen partition at x=29 with door + serving hatch,
    # glass-block band above the hatch, 6 dining table/bench sets, serving
    # counter, kitchen equipment and ceiling lamps.
    m.box_bounds(floor_slabs, 18.2, 33.8, -0.12, 0.0, az0 + 0.2, az1 - 0.2)
    part_holes = [(4.2, 5.2, 0.0, 2.05), (6.8, 9.2, 1.05, 2.0),
                  (6.8, 9.2, 2.2, 3.1)]
    m.wall_x(corridor_walls, 29.0, az0 + 0.2, az1 - 0.2, 0.0, ah, 0.2,
             holes=part_holes)
    m.colliders_wall_x(29.0, az0 + 0.2, az1 - 0.2, 0.0, ah, 0.2,
                       [(4.2, 5.2, 0.0, 2.05), (6.8, 9.2, 1.05, 2.0)])
    m.box_bounds(glass_blocks, 28.96, 29.04, 2.2, 3.1, 6.8, 9.2, tile=2.0)
    # dining hall tables: 2 columns x 3 rows (picnic-style table + 2 benches)
    for xc in (21.5, 25.5):
        for zc in (3.2, 5.6, 8.0):
            m.box_bounds(furniture, xc - 0.95, xc - 0.87, 0.02, 0.78,
                         zc - 0.78, zc + 0.78)
            m.box_bounds(furniture, xc + 0.87, xc + 0.95, 0.02, 0.78,
                         zc - 0.78, zc + 0.78)
            m.box_bounds(furniture_light, xc - 0.95, xc + 0.95, 0.72, 0.78,
                         zc - 0.33, zc + 0.33)
            m.box_bounds(furniture_light, xc - 0.95, xc + 0.95, 0.42, 0.48,
                         zc - 0.72, zc - 0.36)
            m.box_bounds(furniture_light, xc - 0.95, xc + 0.95, 0.42, 0.48,
                         zc + 0.36, zc + 0.72)
    for xc in (21.5, 25.5):
        for zc in (3.2, 5.6, 8.0):
            m.collider((xc, 0.4, zc), (0.98, 0.4, 0.80), "canteen table")
    # serving counter (kitchen side of the hatch) + kitchen equipment
    m.box_bounds(furniture, 29.15, 30.35, 0.0, 0.98, 6.7, 9.3)
    m.box_bounds(furniture_light, 29.15, 30.45, 0.98, 1.04, 6.65, 9.35)
    m.collider((29.8, 0.52, 8.0), (0.65, 0.52, 1.35), "serving counter")
    m.box_bounds(kitchen, 31.2, 33.2, 0.0, 0.9, 3.2, 4.8)
    m.box_bounds(kitchen, 32.0, 33.4, 0.0, 1.25, 6.0, 7.2)
    m.box_bounds(kitchen, 32.6, 33.75, 1.60, 1.66, 7.8, 10.6)
    m.box_bounds(kitchen, 32.6, 33.75, 2.10, 2.16, 7.8, 10.6)
    m.box_bounds(furniture, 30.3, 32.1, 0.0, 0.86, 8.2, 9.4)
    m.box_bounds(furniture_light, 30.25, 32.15, 0.86, 0.92, 8.15, 9.45)
    m.box_bounds(furniture, 30.6, 31.4, 0.0, 0.75, 2.6, 3.3)
    m.box_bounds(furniture, 31.6, 32.3, 0.0, 0.7, 2.7, 3.3)
    m.collider((32.2, 0.45, 4.0), (1.0, 0.45, 0.8), "kitchen stove")
    m.collider((32.7, 0.62, 6.6), (0.7, 0.62, 0.6), "kitchen boiler")
    m.collider((31.2, 0.43, 8.8), (0.9, 0.43, 0.6), "kitchen worktable")
    # canteen ceiling lamps (geometry; halos added in zone)
    for (lx, lz) in ((21.5, 3.2), (25.5, 3.2), (21.5, 7.0),
                     (25.5, 7.0), (31.2, 5.2), (31.2, 9.0)):
        m.box_bounds(lamps, lx - 0.30, lx + 0.30, 4.86, 4.92,
                     lz - 0.09, lz + 0.09)

    # ---- "ДОСКА ПОЧЁТА" board 2.5x1.5 at south facade x=8, y 1.4..2.9
    m.box_bounds(board, 6.75, 9.25, 1.4, 2.9, Z1 + 0.26, Z1 + 0.35)
    for i in range(3):
        for j in range(2):
            fx = 7.0 + i * 0.8
            fy = 1.7 + j * 0.65
            m.box_bounds(frames, fx - 0.02, fx + 0.55, fy - 0.02, fy + 0.42,
                         Z1 + 0.35, Z1 + 0.39)

    # ---- signs (flush on the wall outer faces Z1+0.25 / annex az1+0.20)
    m.sign(signs_dark, signs_lit, "ЗАВОДОУПРАВЛЕНИЕ", (-6.0, 4.0, Z1 + 0.31),
           6.4, 0.9, yaw=0, font="russo")
    m.sign(signs_dark, signs_white, "ДИРЕКЦИЯ", (-11.8, 2.9, Z1 + 0.31),
           1.9, 0.42, yaw=0)
    m.sign(signs_dark, signs_white, "ПРОФКОМ", (-1.4, 2.9, Z1 + 0.31),
           1.9, 0.42, yaw=0)
    m.sign(signs_dark, signs_yellow, "ДОСКА ПОЧЁТА", (8.0, 3.7, Z1 + 0.31),
           2.3, 0.36, yaw=0)
    m.sign(signs_dark, signs_lit, "СТОЛОВАЯ", (28.0, 4.05, az1 + 0.26),
           4.2, 0.85, yaw=0, font="russo")
    m.sign(signs_dark, signs_white, "ВЫХОД", (X0 - 0.31, 2.65, 0.0),
           1.2, 0.40, yaw=-90)
    m.sign(signs_dark, signs_white, "ПРИЁМ ГРАЖДАН", (-6.0, 2.72, Z1 + 0.31),
           2.2, 0.35, yaw=0)

    m.origin_note = ("main block centred x -18..18, z -7..7; canteen annex "
                     "attached east x 18..34, z 1.5..11.5")
    m.placement = {
        "main_block": {"x": [X0, X1], "z": [Z0, Z1], "h": H},
        "annex": {"x": [ax0, ax1], "z": [az0, az1], "h": ah},
        "canteen": {"dining_x": [18.2, 28.9], "kitchen_x": [29.1, 33.8],
                    "partition_x": 29.0,
                    "door": [23.6, 0.0, az1],
                    "kitchen_door_z": [4.2, 5.2],
                    "serving_hatch_z": [6.8, 9.2],
                    "tables": [[21.5, 3.2], [21.5, 5.6], [21.5, 8.0],
                               [25.5, 3.2], [25.5, 5.6], [25.5, 8.0]]},
        "corridor": {"y": [0.0, 3.3], "z": [-1.2, 1.2],
                     "doors_x": [X0, X1], "door_size": [2.2, 2.1],
                     "room_doors_north_x": [[-11.5, -10.5], [-0.5, 0.5],
                                            [10.5, 11.5]],
                     "room_doors_south_x": [[-8.5, -7.5], [7.5, 8.5]]},
        "rooms": {"north": [[-17.5, -6.1], [-5.9, 5.9], [6.1, 17.5]],
                  "south": [[-17.5, -0.1], [0.1, 17.5]]},
        "entrance": {"x": [-7.2, -4.8], "z": Z1},
    }
    m.notes = ("Through-corridor along X at z -1.2..1.2 height 3.3 m with open "
               "2.2x2.1 doors at x=-18 and x=+18 and five ground-floor room "
               "doorways (director/accounting/profkom/reception/storage rooms "
               "furnished). Canteen annex interior: floor, kitchen partition "
               "x=29 with door + serving hatch + glass-block band, 6 dining "
               "table sets, serving counter, kitchen equipment, cold lamps. "
               "Upper floors solid.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
