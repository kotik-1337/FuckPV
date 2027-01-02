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
                 "mat_glass_dark", "mat_metal", "mat_rust",
                 "mat_sign_dark", "mat_sign_white", "mat_sign_yellow",
                 "mat_sign_white_lit"])
    walls = m.part("walls", "mat_brick_light")
    seams = m.part("panel_seams", "mat_concrete_dark")
    plinth = m.part("plinth", "mat_brick")
    corridor_walls = m.part("corridor_walls", "mat_concrete")
    ceiling = m.part("corridor_ceiling", "mat_concrete_dark")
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

    # ground floor through-corridor along X, z -1.2..1.2, height 3.3
    m.wall_z(corridor_walls, 1.2, X0 + 0.25, X1 - 0.25, 0.0, 3.3, 0.2)
    m.wall_z(corridor_walls, -1.2, X0 + 0.25, X1 - 0.25, 0.0, 3.3, 0.2)
    m.collider((0.0, 1.65, 1.2), (17.75, 1.65, 0.1), "corridor wall south")
    m.collider((0.0, 1.65, -1.2), (17.75, 1.65, 0.1), "corridor wall north")
    m.box_bounds(ceiling, X0 + 0.25, X1 - 0.25, 3.3, 3.5, -1.35, 1.35)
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
        "corridor": {"y": [0.0, 3.3], "z": [-1.2, 1.2],
                     "doors_x": [X0, X1], "door_size": [2.2, 2.1]},
        "entrance": {"x": [-7.2, -4.8], "z": Z1},
    }
    m.notes = ("Through-corridor along X at z -1.2..1.2 height 3.3 m with open "
               "2.2x2.1 doors at x=-18 and x=+18; upper floors solid. Annex is "
               "a closed volume with door on its south facade.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
