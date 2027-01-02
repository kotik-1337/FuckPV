"""Build bv3_checkpoint - checkpoint / pass-through 9x5x3.6 + barrier + bollard.

Single-storey brick/plaster booth with window band, side door, flat roof with
overhang, barrier post with 5 m striped boom at local x -5.6..-0.6, concrete
bollard, Russian signs "КПП", "ПРОХОДНАЯ", "БЮРО ПРОПУСКОВ",
"ПОСТОРОННИМ ВХОД ВОСПРЕЩЁН", "РЕЖИМ РАБОТЫ: 7:00-19:00".
Local: building x -4.5..4.5, z -2.5..2.5, front window on +Z.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_checkpoint"
X0, X1 = -4.5, 4.5
Z0, Z1 = -2.5, 2.5
H = 3.6
WT = 0.3


def build():
    m = C.Model(ASSET_ID, "Checkpoint 9x5x3.6 with barrier 5 m and bollard",
                ["mat_brick_light", "mat_concrete", "mat_concrete_dark",
                 "mat_concrete_light", "mat_roof_rust", "mat_glass_dark",
                 "mat_metal", "mat_rust", "mat_paint_red", "mat_paint_white",
                 "mat_paint_green", "mat_wood_dark", "mat_wood_grey",
                 "mat_cold_lamp", "mat_sign_dark", "mat_sign_white",
                 "mat_sign_yellow", "mat_sign_white_lit"])
    walls = m.part("walls", "mat_brick_light")
    plinth = m.part("plinth", "mat_concrete_dark")
    roof = m.part("roof", "mat_roof_rust")
    trim = m.part("trim", "mat_concrete_light")
    windows = m.part("windows", "mat_glass_dark")
    frames = m.part("window_frames", "mat_concrete_light")
    door = m.part("door", "mat_paint_green")
    barrier_metal = m.part("barrier_metal", "mat_metal")
    barrier_red = m.part("barrier_red", "mat_paint_red")
    barrier_white = m.part("barrier_white", "mat_paint_white")
    bollard = m.part("bollard", "mat_concrete")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")
    signs_lit = m.part("signs_lit", "mat_sign_white_lit")
    partition = m.part("partition", "mat_concrete_light")
    furniture = m.part("furniture", "mat_wood_dark")
    furniture_top = m.part("furniture_top", "mat_wood_grey")
    lockers = m.part("lockers", "mat_metal")
    lamps = m.part("lamps", "mat_cold_lamp")

    # walls with side door on west (x=-4.5) 0.9x2.1
    west_holes = [(-0.45, 0.45, 0.0, 2.1)]
    m.wall_x(walls, X0, Z0, Z1, 0.0, H - 0.25, WT, holes=west_holes)
    m.wall_x(walls, X1, Z0, Z1, 0.0, H - 0.25, WT)
    m.wall_z(walls, Z1, X0, X1, 0.0, H - 0.25, WT)
    m.wall_z(walls, Z0, X0, X1, 0.0, H - 0.25, WT)
    m.colliders_wall_x(X0, Z0, Z1, 0.0, H - 0.25, WT, west_holes)
    m.colliders_wall_x(X1, Z0, Z1, 0.0, H - 0.25, WT)
    m.colliders_wall_z(Z1, X0, X1, 0.0, H - 0.25, WT)
    m.colliders_wall_z(Z0, X0, X1, 0.0, H - 0.25, WT)
    # T-021: perimeter plinth only (thin outside skirt) + interior floor
    # slab.  The old solid 9x5 plinth block filled the whole service room to
    # y=0.8 and blocked the lower half of the door opening.
    m.box_bounds(plinth, X0 - 0.20, X1 + 0.20, 0.0, 0.8, Z1 + 0.15, Z1 + 0.20)
    m.box_bounds(plinth, X0 - 0.20, X1 + 0.20, 0.0, 0.8, Z0 - 0.20, Z0 - 0.15)
    m.box_bounds(plinth, X0 - 0.20, X0 - 0.15, 0.0, 0.8, Z0, -0.45)
    m.box_bounds(plinth, X0 - 0.20, X0 - 0.15, 0.0, 0.8, 0.45, Z1)
    m.box_bounds(plinth, X1 + 0.15, X1 + 0.20, 0.0, 0.8, Z0, Z1)
    m.box_bounds(plinth, X0 + WT * 0.5, X1 - WT * 0.5, -0.05, 0.06,
                 Z0 + WT * 0.5, Z1 - WT * 0.5)
    m.collider((0.0, 2.615, Z1 + 0.525), (3.8, 0.065, 0.375),
               "window sill canopy")
    # roof with overhang
    m.box_bounds(roof, X0 - 0.5, X1 + 0.5, H - 0.25, H, Z0 - 0.5, Z1 + 0.5)
    m.box_bounds(trim, X0 - 0.55, X1 + 0.55, H - 0.35, H - 0.25,
                 Z0 - 0.55, Z1 + 0.55)
    m.collider((0.0, H - 0.125, 0.0),
               ((X1 - X0) * 0.5 + 0.5, 0.125, (Z1 - Z0) * 0.5 + 0.5),
               "checkpoint roof")

    # window band on south (+Z) and west/east small window; wall outer faces
    # are +-0.15 (WT=0.3) beyond the centrelines.  T-021: dark glass quad +
    # flat frame strips (low-poly, same look as panel frames).
    def qz(part, x0, x1, y0, y1, z, tile=4.0):
        pts = [(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)]
        m.quad(part, pts, [(p[0] / tile, p[1] / tile) for p in pts])

    def qx(part, x, z0, z1, y0, y1, nrm, tile=4.0):
        if nrm > 0:
            pts = [(x, y0, z1), (x, y0, z0), (x, y1, z0), (x, y1, z1)]
        else:
            pts = [(x, y0, z0), (x, y0, z1), (x, y1, z1), (x, y1, z0)]
        m.quad(part, pts, [(p[2] / tile, p[1] / tile) for p in pts])

    for wx0, wx1 in ((-3.4, -0.4), (0.4, 3.4)):
        qz(windows, wx0, wx1, 1.2, 2.45, Z1 + 0.20)
        zf = Z1 + 0.23
        qz(frames, wx0 - 0.08, wx0, 1.08, 2.53, zf)
        qz(frames, wx1, wx1 + 0.08, 1.08, 2.53, zf)
        qz(frames, wx0, wx1, 2.45, 2.53, zf)
        qz(frames, wx0, wx1, 1.08, 1.2, zf)
        qz(frames, (wx0 + wx1) * 0.5 - 0.03,
           (wx0 + wx1) * 0.5 + 0.03, 1.2, 2.45, zf + 0.01)
        qz(frames, wx0, wx1, 1.82, 1.88, zf + 0.01)
    qx(windows, X1 + 0.20, -1.3, 1.3, 1.2, 2.3, 1.0)
    xf = X1 + 0.23
    qx(frames, xf, -1.38, -1.3, 1.1, 2.38, 1.0)
    qx(frames, xf, 1.3, 1.38, 1.1, 2.38, 1.0)
    qx(frames, xf, -1.3, 1.3, 2.3, 2.38, 1.0)
    qx(frames, xf, -1.3, 1.3, 1.1, 1.2, 1.0)
    qx(windows, X0 - 0.20, 1.0, 2.0, 1.2, 2.3, -1.0)
    xf = X0 - 0.23
    qx(frames, xf, 0.92, 1.0, 1.1, 2.38, -1.0)
    qx(frames, xf, 2.0, 2.08, 1.1, 2.38, -1.0)
    qx(frames, xf, 1.0, 2.0, 2.3, 2.38, -1.0)
    qx(frames, xf, 1.0, 2.0, 1.1, 1.2, -1.0)
    # door leaf swung outward beside the west door
    m.box_bounds(door, X0 - 0.24, X0 - 0.16, 0.05, 2.05, 0.45, 1.35)
    # ---- T-023 duty room interior: partition x=-0.8 with doorway 1.0x2.05
    # (z 0.3..1.3), desk + chair + cabinet + bench in the west duty room,
    # locker + shelf + bench in the east lobby.
    part_holes = [(0.3, 1.3, 0.06, 2.11)]
    m.wall_x(partition, -0.8, -2.2, 2.2, 0.06, 3.35, 0.18,
             holes=part_holes)
    m.colliders_wall_x(-0.8, -2.2, 2.2, 0.06, 3.35, 0.18, part_holes)
    m.box_bounds(furniture_top, -3.50, -1.95, 0.78, 0.84, -2.15, -1.55)
    for dx in (-3.45, -2.10):
        m.box_bounds(furniture, dx, dx + 0.10, 0.06, 0.78, -2.10, -1.60)
    m.box_bounds(furniture, -3.05, -2.55, 0.48, 0.54, -1.30, -0.82)
    m.box_bounds(furniture, -3.05, -2.55, 0.54, 1.00, -0.82, -0.76)
    m.box_bounds(furniture, -4.15, -3.70, 0.06, 1.85, -0.25, 0.85)
    m.box_bounds(furniture, -2.30, -1.20, 0.42, 0.48, 1.55, 1.90)
    for bx in (-2.26, -1.30):
        m.box_bounds(furniture, bx, bx + 0.06, 0.06, 0.42, 1.57, 1.88)
    m.collider((-2.72, 0.45, -1.85), (0.80, 0.45, 0.32), "duty desk")
    m.collider((-3.925, 0.955, 0.30), (0.225, 0.955, 0.55),
               "duty cabinet")
    # east lobby
    m.box_bounds(lockers, 3.45, 4.15, 0.06, 1.90, -2.00, -1.10)
    m.box_bounds(furniture, 0.40, 2.40, 1.60, 1.66, -2.10, -1.65)
    for sx in (0.40, 2.30):
        m.box_bounds(furniture, sx, sx + 0.10, 0.06, 1.66, -2.05, -1.70)
    m.box_bounds(furniture, 1.00, 2.20, 0.42, 0.48, 1.50, 1.85)
    m.collider((3.80, 0.98, -1.55), (0.35, 0.98, 0.45), "duty locker")
    m.collider((1.40, 0.86, -1.875), (1.00, 0.86, 0.23), "lobby shelf")
    # ceiling lamp boxes (halos added in zone)
    for lx in (-2.55, 1.75):
        m.box_bounds(lamps, lx - 0.25, lx + 0.25, 3.28, 3.34,
                     -0.09, 0.09)
    # window sill/counter canopy over south window
    m.box_bounds(trim, -3.8, 3.8, 2.55, 2.68, Z1 + 0.15, Z1 + 0.9)

    # barrier post at x=-5.6, z=3.2 (front-left), boom 5 m along +X
    bx, bz = -5.6, 3.2
    m.box_bounds(barrier_metal, bx - 0.16, bx + 0.16, 0.0, 1.25, bz - 0.16,
                 bz + 0.16)
    m.box_bounds(barrier_metal, bx - 0.22, bx + 0.22, 0.0, 0.12, bz - 0.22,
                 bz + 0.22)
    m.box_bounds(barrier_red, bx - 0.08, bx + 0.08, 1.25, 1.5, bz - 0.08,
                 bz + 0.08)
    # boom: red/white striped segments from x=-5.5 to -0.5 at y=1.1
    for i in range(10):
        xa = bx + 0.1 + i * 0.5
        xb = xa + 0.5
        part = barrier_red if i % 2 == 0 else barrier_white
        m.box_bounds(part, xa, xb, 1.04, 1.18, bz - 0.05, bz + 0.05)
    m.collider((bx, 0.62, bz), (0.22, 0.62, 0.22), "barrier post")
    # concrete bollard / tumba
    m.box_bounds(bollard, -6.3, -5.6, 0.0, 0.85, 1.6, 2.3)
    m.box_bounds(bollard, 5.4, 6.0, 0.0, 0.85, 3.2, 3.8)
    m.collider((-5.95, 0.42, 1.95), (0.35, 0.42, 0.35), "bollard 1")
    m.collider((5.7, 0.42, 3.5), (0.3, 0.42, 0.3), "bollard 2")

    # T-019 signs: on the clear wall band above the canopy trim (y 2.72..3.30)
    # and on the west/east walls above the door/window, flush to outer faces
    # (WT/2 = 0.15; face+0.06 -> Z1+0.21 / X0-0.21 / X1+0.21); no red plates.
    m.sign(signs_dark, signs_lit, "КПП", (0.0, 3.0, Z1 + 0.21), 2.2, 0.50,
           yaw=0)
    m.sign(signs_dark, signs_lit, "ПРОХОДНАЯ", (-2.6, 3.0, Z1 + 0.21),
           1.9, 0.40, yaw=0)
    m.sign(signs_dark, signs_yellow, "БЮРО ПРОПУСКОВ", (2.6, 3.0, Z1 + 0.21),
           2.2, 0.40, yaw=0)
    m.sign(signs_dark, signs_yellow, "ПОСТОРОННИМ ВХОД ВОСПРЕЩЁН",
           (X0 - 0.21, 2.72, 0.0), 2.4, 0.45, yaw=-90)
    m.sign(signs_dark, signs_white, "РЕЖИМ РАБОТЫ: 7:00-19:00",
           (X1 + 0.21, 2.72, 0.0), 2.6, 0.38, yaw=90)
    m.sign(signs_dark, signs_white, "ВХОД", (X0 - 0.21, 2.25, 0.0),
           1.0, 0.28, yaw=-90)

    m.origin_note = ("building centred x -4.5..4.5, z -2.5..2.5; barrier post "
                     "at (-5.6, 3.2), boom along +X")
    m.placement = {
        "building": {"x": [X0, X1], "z": [Z0, Z1], "h": H},
        "barrier": {"post": [bx, 0.0, bz], "boom_length_m": 5.0,
                    "boom_y_m": 1.1, "open_dir": "+X"},
        "door_west": [X0, 0.0, 0.0],
        "bollards": [[-5.95, 0.0, 1.95], [5.7, 0.0, 3.5]],
        "duty_room": {"partition_x": -0.8, "doorway_z": [0.3, 1.3],
                      "desk": [-2.72, 0.0, -1.85],
                      "cabinet": [-3.925, 0.0, 0.3],
                      "lamps": [[-2.55, 3.31, 0.0], [1.75, 3.31, 0.0]]},
    }
    m.notes = ("Barrier boom is non-colliding (thin); building, post, bollards "
               "and interior furniture have box colliders. T-023: duty room "
               "west (desk, chair, cabinet, bench) separated by a partition "
               "x=-0.8 with a 1.0x2.05 doorway from the east lobby (locker, "
               "shelf, bench); window band decorative.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
