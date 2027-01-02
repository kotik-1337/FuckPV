"""Build bv3_watertower - Rozhnovsky VBR-50 water tower h=21.5 m + booth.

Tank D3.2 x 5.0 m (y 15.5..20.5), conical roof, shaft D1.4 m, concrete base
4x4x0.6, ladder with landing y=14, supply pipe to a 4x3x2.8 m water booth
placed at local x=+6.5.  Signs "ВОДА", "ВОДОНАПОРНАЯ БАШНЯ",
"НЕ ВЛЕЗАЙ — УБЬЁТ!".
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_watertower"
H = 21.5


def build():
    m = C.Model(ASSET_ID, "Rozhnovsky VBR-50 water tower 21.5 m with water booth",
                ["mat_concrete", "mat_concrete_dark", "mat_metal",
                 "mat_metal_dark", "mat_water_tank", "mat_roof_rust",
                 "mat_rust", "mat_wood_dark", "mat_glass_dark",
                 "mat_sign_dark", "mat_sign_white", "mat_sign_yellow"])
    conc = m.part("base", "mat_concrete")
    shaft = m.part("shaft", "mat_metal")
    tank = m.part("tank", "mat_water_tank")
    tank_dark = m.part("tank_bands", "mat_metal_dark")
    roof = m.part("roof", "mat_roof_rust")
    metal = m.part("metal", "mat_metal")
    rust = m.part("pipes", "mat_rust")
    booth_wall = m.part("booth_walls", "mat_wood_dark")
    booth_roof = m.part("booth_roof", "mat_roof_rust")
    glass = m.part("booth_windows", "mat_glass_dark")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    # concrete base 4x4x0.6 + plinth
    m.box_bounds(conc, -2.0, 2.0, 0.0, 0.6, -2.0, 2.0)
    m.box_bounds(conc, -1.3, 1.3, 0.6, 1.0, -1.3, 1.3)
    m.collider((0.0, 0.5, 0.0), (2.0, 0.5, 2.0), "tower base")
    # shaft D1.4 from y=1.0 to 15.5 (8-seg cylinder)
    m.cylinder(shaft, (0, 1.0, 0), (0, 15.5, 0), 0.70, 0.70, seg=12,
               caps=False, tile=2.0)
    m.collider((0.0, 8.25, 0.0), (0.75, 7.25, 0.75), "tower shaft")
    # stiffener rings
    for ry in (4.0, 8.0, 12.0, 15.3):
        m.cylinder(tank_dark, (0, ry, 0), (0, ry + 0.18, 0), 0.78, 0.78,
                   seg=12, caps=True)
    # tank D3.2 x 5.0 (y 15.5..20.5)
    m.cylinder(tank, (0, 15.5, 0), (0, 20.5, 0), 1.6, 1.6, seg=16,
               caps=True, tile=3.0)
    for by in (16.0, 18.0, 20.2):
        m.cylinder(tank_dark, (0, by, 0), (0, by + 0.16, 0), 1.64, 1.64,
                   seg=16, caps=False)
    m.collider((0.0, 18.0, 0.0), (1.65, 2.65, 1.65), "tank")
    m.collider((0.0, 21.0, 0.0), (0.45, 0.3, 0.45), "tank roof")
    # conical roof y 20.5..21.5 + finial
    m.cylinder(roof, (0, 20.5, 0), (0, 21.5, 0), 1.78, 0.14, seg=16,
               caps=True, tile=3.0)
    m.cylinder(metal, (0, 21.4, 0), (0, 21.75, 0), 0.07, seg=5)
    # hatch + ladder on -X side (canonical -X).  T-021: ladder sits against
    # the shaft with standoff brackets instead of floating 1.1 m away; the
    # top flight stands off the tank wall with brackets.
    m.box_bounds(tank_dark, -0.9, -0.2, 20.35, 20.65, -0.5, 0.5)
    m.ladder(metal, -0.86, 0.0, 1.0, 15.4, width=0.55, facing="x")
    for by in (2.2, 5.0, 7.8, 10.6, 13.4):
        m.box_bounds(metal, -0.90, -0.60, by - 0.05, by + 0.05,
                     -0.305, 0.305)
    # top tank ladder rails
    m.box_bounds(metal, -1.68, -1.60, 15.4, 20.5, -0.28, -0.22)
    m.box_bounds(metal, -1.68, -1.60, 15.4, 20.5, 0.22, 0.28)
    yy = 15.7
    while yy < 20.4:
        m.box_bounds(metal, -1.70, -1.58, yy, yy + 0.05, -0.25, 0.25)
        yy += 0.45
    for by in (15.8, 17.1, 18.4, 19.7):
        m.box_bounds(metal, -1.60, -1.58, by - 0.05, by + 0.05,
                     -0.305, 0.305)
    # landing platform y=14 around shaft (with support brackets)
    m.cylinder(metal, (0, 13.9, 0), (0, 14.02, 0), 1.15, 1.15, seg=10,
               caps=True)
    for k in range(8):
        a = 2.0 * math.pi * k / 8
        px, pz = 1.08 * math.cos(a), 1.08 * math.sin(a)
        m.cylinder(metal, (px, 14.02, pz), (px, 15.0, pz), 0.03, seg=4,
                   caps=False)
        if k % 2 == 0:
            m.beam(metal, (0.70 * math.cos(a), 12.9, 0.70 * math.sin(a)),
                   (1.04 * math.cos(a), 13.9, 1.04 * math.sin(a)), 0.07)
    m.cylinder(metal, (0, 14.98, 0), (0, 15.05, 0), 1.12, 1.12, seg=10,
               caps=False)
    # platform ring + ladder colliders (T-021)
    m.collider((0.0, 13.96, 0.95), (1.15, 0.08, 0.20), "landing platform n")
    m.collider((0.0, 13.96, -0.95), (1.15, 0.08, 0.20), "landing platform s")
    m.collider((0.95, 13.96, 0.0), (0.20, 0.08, 0.75), "landing platform e")
    m.collider((-0.95, 13.96, 0.0), (0.20, 0.08, 0.75), "landing platform w")
    m.collider((-0.86, 8.2, 0.0), (0.10, 7.2, 0.30), "ladder shaft")
    m.collider((-1.70, 17.95, 0.0), (0.07, 2.55, 0.30), "ladder tank")
    # supply pipe from tower base to booth at x=+6.5, z=0
    m.cylinder(rust, (0.4, 1.0, 0.9), (6.4, 1.0, 0.9), 0.16, seg=8)
    m.cylinder(rust, (0.4, 0.2, 0.9), (0.4, 1.0, 0.9), 0.16, seg=8)
    m.collider((3.4, 0.8, 0.9), (3.0, 0.5, 0.35), "supply pipe (approx)")

    # water booth 4x3x2.8 at x 4.5..8.5, z -1.5..1.5
    bx0, bx1, bz0, bz1 = 4.5, 8.5, -1.5, 1.5
    m.wall_z(booth_wall, bz1, bx0, bx1, 0.0, 2.6, 0.22,
             holes=[(5.4, 6.6, 0.0, 2.05)])
    m.wall_z(booth_wall, bz0, bx0, bx1, 0.0, 2.6, 0.22)
    m.wall_x(booth_wall, bx0, bz0, bz1, 0.0, 2.6, 0.22)
    m.wall_x(booth_wall, bx1, bz0, bz1, 0.0, 2.6, 0.22)
    m.box_bounds(booth_roof, bx0 - 0.2, bx1 + 0.2, 2.6, 2.8, bz0 - 0.2,
                 bz1 + 0.2)
    m.box_bounds(glass, 6.9, 7.8, 1.2, 2.0, bz1 + 0.10, bz1 + 0.17)
    m.colliders_box(bx0, bx1, 0.0, 2.8, bz0, bz1, "water booth")
    m.collider((6.5, 2.7, 0.0), (2.2, 0.1, 1.7), "booth roof")
    m.collider((6.0, 1.05, bz1), (0.6, 1.05, 0.15), "booth door")

    # T-021: all signs are attached to real surfaces - booth south wall
    # (outer face z=1.61), booth west wall (x=4.39) and the tower base front
    # (outer face z=2.0).  The old floating tank plate (and the two plates
    # hovering in front of the shaft) are gone.
    m.sign(signs_dark, signs_white, "ВОДОНАПОРНАЯ БАШНЯ",
           (6.5, 2.33, 1.64), 3.4, 0.40, yaw=0, thickness=0.04,
           text_offset=0.02)
    m.sign(signs_dark, signs_yellow, "НЕ ВЛЕЗАЙ — УБЬЁТ!",
           (0.0, 0.31, 2.03), 2.4, 0.44, yaw=0, thickness=0.05,
           text_offset=0.02)
    m.sign(signs_dark, signs_white, "ВОДА", (4.38, 1.60, 0.0),
           1.0, 0.5, yaw=-90, thickness=0.05, text_offset=0.02)

    m.origin_note = "tower centre at x=z=0, base y=0; booth offset x 4.5..8.5"
    m.placement = {
        "height_m": H,
        "tank_y": [15.5, 20.5], "tank_diameter_m": 3.2,
        "shaft_diameter_m": 1.4,
        "booth": {"x": [4.5, 8.5], "z": [-1.5, 1.5], "h": 2.8},
        "power_loop_radius_min_m": 6.0,
    }
    m.notes = "Booth included as part of the model; colliders cover tower and booth."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
