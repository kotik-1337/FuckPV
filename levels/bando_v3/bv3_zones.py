# SPDX-License-Identifier: MIT
"""bv3_zones.py - bando_v3 «Завод „Восход“» zone layout (T-012).

All placements are explicit and deterministic.  Geometry added through
``Scene.g`` (GeoTuilder buckets -> art meshes), hero models are either merged
into zone buckets or referenced as PROP parts, colliders are axis-aligned
boxes collected in ``Scene.colliders`` and overlap-resolved in build_level.py.
"""
from __future__ import annotations

import math

import bv3_art_base as B
from bv3_layout import (Scene, h01, street_lamp, heat_main_x, heat_main_z,
                        scatter_weeds)

# --------------------------------------------------------------------------
# Ground layout source list (material_key, cx, cz, w, d, y).  build_level.py
# flattens it into a non-overlapping planar partition of the fence interior
# (single y=0 layer, mtgen "terrain" flat pieces with world UV0 and shared
# per-key lightmap materials): overlapping slabs would z-fight in the 16-bit
# depth buffer of the reference renderer at distance (>~11 m for a 4 cm gap).
# base_* entries define the four background quadrants; later entries win
# where they overlap (the list is kept overlap-free below).
# (name, material_key, cx, cz, w, d, y)
GROUND_SLABS = [
    # base coat: 2x2 chunks 210 x 170 m (one planar LM chart per page)
    ("base_nw", "ground_dirt_grass", -105.0, -85.0, 210.0, 170.0, 0.0),
    ("base_ne", "ground_dirt", 105.0, -85.0, 210.0, 170.0, 0.0),
    ("base_sw", "ground_dirt_grass", -105.0, 85.0, 210.0, 170.0, 0.0),
    ("base_se", "ground_grass_dry", 105.0, 85.0, 210.0, 170.0, 0.0),
    # roads
    ("road_alley", "ground_asphalt_old", 0.0, 114.0, 16.0, 108.0, 0.04),
    ("road_bend", "ground_asphalt", 16.0, 56.0, 48.0, 8.0, 0.04),
    ("road_gate", "ground_asphalt_patch", 40.0, 46.0, 12.0, 12.0, 0.04),
    ("road_west", "ground_asphalt", -106.5, 130.0, 197.0, 8.0, 0.04),
    ("road_east", "ground_asphalt", 152.5, 4.0, 105.0, 8.0, 0.04),
    ("road_fuel", "ground_asphalt_old", 164.0, -57.5, 8.0, 115.0, 0.04),
    ("road_north", "ground_asphalt_old", 40.0, -72.0, 8.0, 80.0, 0.04),
    ("road_auto", "ground_asphalt_old", -124.0, 90.0, 8.0, 72.0, 0.04),
    ("pad_auto", "ground_concrete", -130.0, 49.0, 24.0, 10.0, 0.04),
    ("pad_garage", "ground_concrete", -148.0, 79.8, 40.0, 6.0, 0.04),
    ("pad_settle", "ground_asphalt_patch", -160.0, 142.0, 20.0, 16.0, 0.04),
    ("pad_fuel", "ground_gravel", 145.0, -72.0, 26.0, 40.0, 0.04),
    ("pad_rail", "ground_gravel", 176.0, -60.0, 8.0, 96.0, 0.04),
    ("pad_cex10", "ground_concrete", 110.0, 19.0, 16.0, 18.0, 0.04),
    ("pad_z10", "ground_concrete", 145.0, 31.0, 54.0, 38.0, 0.04),
    ("pad_boiler", "ground_concrete", -102.0, -103.0, 36.0, 10.0, 0.04),
    ("pad_tower", "ground_concrete", -165.0, -45.0, 22.0, 18.0, 0.04),
    ("pad_coal", "ground_gravel", -10.0, -124.0, 80.0, 24.0, 0.04),
    ("pad_se", "ground_asphalt_old", 60.0, 118.0, 60.0, 28.0, 0.04),
    ("pad_z11w", "ground_gravel", -60.0, 70.0, 44.0, 28.0, 0.04),
    # T-012 iteration-1 additions: fill empty yards / connect zones
    ("pad_boiler_dirt", "ground_dirt", -102.0, -90.0, 36.0, 16.0, 0.04),
    ("pad_z11_dirt", "ground_dirt", -62.0, 26.0, 76.0, 40.0, 0.04),
    ("track_east", "ground_dirt", 69.0, 94.0, 122.0, 8.0, 0.04),
    ("pad_garages_n", "ground_dirt", -151.0, 93.0, 38.0, 8.0, 0.04),
    ("pad_garages_s", "ground_dirt", -151.0, 66.0, 38.0, 8.0, 0.04),
    ("pad_z13_gravel", "ground_gravel", 19.0, -86.0, 30.0, 48.0, 0.04),
    # T-012 PO-feedback additions: fill empty fields/lots (material combos
    # reuse 6 new (key,size) ids to stay inside the V-25 draw-call budget)
    ("dirt_nw", "ground_dirt", -116.0, -40.0, 60.0, 40.0, 0.04),
    ("dirt_garage_w", "ground_dirt", -30.0, -60.0, 60.0, 40.0, 0.04),
    ("dirt_ne", "ground_dirt", 120.0, -146.0, 60.0, 40.0, 0.04),
    ("dirt_far_w", "ground_dirt", -176.0, -78.0, 60.0, 40.0, 0.04),
    ("dirt_se", "ground_dirt", 150.0, 136.0, 60.0, 40.0, 0.04),
    ("dirt_north", "ground_dirt", 86.0, -104.0, 60.0, 40.0, 0.04),
    ("dirt_center", "ground_dirt", -50.0, 106.0, 60.0, 40.0, 0.04),
    ("dirt_east", "ground_dirt", 80.0, 64.0, 60.0, 40.0, 0.04),
    ("dirt_farn", "ground_dirt", 60.0, -145.0, 60.0, 40.0, 0.04),
    ("gr_nw", "ground_gravel", -160.0, -114.0, 50.0, 30.0, 0.04),
    ("gr_west", "ground_gravel", -170.0, 20.0, 50.0, 30.0, 0.04),
    ("gr_cexn", "ground_gravel", 100.0, -50.0, 50.0, 30.0, 0.04),
    ("gr_fuelw", "ground_gravel", 134.0, -18.0, 50.0, 30.0, 0.04),
    ("gr_towerw", "ground_gravel", -182.0, -20.0, 50.0, 30.0, 0.04),
    ("gr_north", "ground_gravel", 0.0, -152.0, 50.0, 30.0, 0.04),
    ("gr_nww", "ground_gravel", -80.0, -150.0, 50.0, 30.0, 0.04),
    ("ap_sw", "ground_asphalt_patch", -22.0, 144.0, 28.0, 16.0, 0.04),
    ("ap_se2", "ground_asphalt_patch", 24.0, 140.0, 28.0, 16.0, 0.04),
    ("ap_sw2", "ground_asphalt_patch", -102.0, 158.0, 28.0, 16.0, 0.04),
    ("ap_north", "ground_asphalt_patch", 20.0, -52.0, 28.0, 16.0, 0.04),
    ("ap_fuel", "ground_asphalt_patch", 146.0, -100.0, 28.0, 16.0, 0.04),
    ("ap_east", "ground_asphalt_patch", 106.0, 124.0, 28.0, 16.0, 0.04),
    ("grd_se", "ground_grass_dry", 74.0, 152.0, 70.0, 30.0, 0.04),
    ("cn_z10s", "ground_concrete", 170.0, 62.0, 30.0, 14.0, 0.04),
    ("cn_boilern", "ground_concrete", -68.0, -88.0, 30.0, 14.0, 0.04),
    ("aold_z11n", "ground_asphalt_old", 30.0, 76.0, 40.0, 12.0, 0.04),
    ("aold_east", "ground_asphalt_old", 130.0, 72.0, 40.0, 12.0, 0.04),
]


def ground_decal(sc: Scene, mat, x, z, w, d, y=0.06):
    sc.g.quad_face("fx_decal", mat, x, y, z, w, d, "+y",
                   uv_rect=(0.0, 0.0, 1.0, 1.0), tile=1.0)


def sign_at(sc: Scene, idx, x, y, z, w, h, facing, posters=False):
    if posters:
        sc.g.decal("decal_posters", x, y, z, w, h, facing, idx, 4, 4)
    else:
        sc.g.decal("decal_signs", x, y, z, w, h, facing, idx, 4, 8)


def puddle(sc: Scene, x, z, w, d, y=0.065):
    ground_decal(sc, "decal_puddle", x, z, w, d, y=y)


def crack_decal(sc: Scene, x, z, w, d, y=0.065):
    ground_decal(sc, "decal_crack", x, z, w, d, y=y)


# --------------------------------------------------------------------------
# Perimeter fence (procedural sections on bv3_fence_wood texture) and steppe
# --------------------------------------------------------------------------

def _fence_quad_x(g, mat, x0, x1, z, h, u0):
    u1 = u0 + (x1 - x0) / 4.0
    y0, y1 = 0.05, 0.05 + h
    v0, v1 = 0.0, (y1 - y0) / 6.0
    # south (+z) face
    g.tri("z12", mat, (x0, y0, z + 0.03), (x1, y0, z + 0.03),
          (x1, y1, z + 0.03), (u0, v1), (u1, v1), (u1, v0))
    g.tri("z12", mat, (x0, y0, z + 0.03), (x1, y1, z + 0.03),
          (x0, y1, z + 0.03), (u0, v1), (u1, v0), (u0, v0))
    # north (-z) face
    g.tri("z12", mat, (x1, y0, z - 0.03), (x0, y0, z - 0.03),
          (x0, y1, z - 0.03), (u1, v1), (u0, v1), (u0, v0))
    g.tri("z12", mat, (x1, y0, z - 0.03), (x0, y1, z - 0.03),
          (x1, y1, z - 0.03), (u1, v1), (u0, v0), (u1, v0))


def _fence_quad_z(g, mat, z0, z1, x, h, u0):
    u1 = u0 + (z1 - z0) / 4.0
    y0, y1 = 0.05, 0.05 + h
    v0, v1 = 0.0, (y1 - y0) / 6.0
    # east (+x) face
    g.tri("z12", mat, (x + 0.03, y0, z1), (x + 0.03, y0, z0),
          (x + 0.03, y1, z0), (u0, v1), (u1, v1), (u1, v0))
    g.tri("z12", mat, (x + 0.03, y0, z1), (x + 0.03, y1, z0),
          (x + 0.03, y1, z1), (u0, v1), (u1, v0), (u0, v0))
    # west (-x) face
    g.tri("z12", mat, (x - 0.03, y0, z0), (x - 0.03, y0, z1),
          (x - 0.03, y1, z1), (u0, v1), (u1, v1), (u1, v0))
    g.tri("z12", mat, (x - 0.03, y0, z0), (x - 0.03, y1, z1),
          (x - 0.03, y1, z0), (u0, v1), (u1, v0), (u0, v0))


def _fence_segment(sc: Scene, orient, fixed, a, b, tags, idx0):
    g = sc.g
    length = b - a
    if length < 0.5:
        return
    n = max(1, int(math.ceil(length / 4.0)))
    sec = length / n
    u0 = 0.0
    k = idx0
    for i in range(n):
        s0 = a + i * sec
        s1 = s0 + sec
        h = 5.55 + 0.35 * h01(k, 71)
        if k % 7 == 6:
            mat = "mat_wood_grey"
        elif k % 2 == 0:
            mat = "mat_wood_fence"
        else:
            mat = "mat_wood_fence_b"
        if orient == "x":
            _fence_quad_x(g, mat, s0, s1, fixed, h, u0)
        else:
            _fence_quad_z(g, mat, s0, s1, fixed, h, u0)
        u0 += sec / 4.0
        # posts every 3rd section boundary (every 12 m) + first; sides only
        if i == 0 or k % 3 == 0:
            px, pz = (s0, fixed) if orient == "x" else (fixed, s0)
            g.box("z12", "mat_wood_dark", px, 3.1, pz, 0.25, 6.2, 0.25,
                  faces="+x,-x,+z,-z")
        k += 1
    # closing post at the segment end
    px, pz = (b, fixed) if orient == "x" else (fixed, b)
    g.box("z12", "mat_wood_dark", px, 3.1, pz, 0.25, 6.2, 0.25,
          faces="+x,-x,+z,-z")
    # collider: split into <= 40 m boxes
    m = max(1, int(math.ceil(length / 40.0)))
    seg = length / m
    for j in range(m):
        c0 = a + j * seg
        c1 = c0 + seg
        cm = (c0 + c1) * 0.5
        cid = "%s_%d_%d" % (tags, int(round(cm)), int(round(fixed)))
        if orient == "x":
            sc.collider(cid, cm, 3.05, fixed, seg * 0.5, 3.05, 0.25,
                        surface="wood", prio=3)
        else:
            sc.collider(cid, fixed, 3.05, cm, 0.25, 3.05, seg * 0.5,
                        surface="wood", prio=3)


def build_fence(sc: Scene):
    # south z=170, gap for the entrance arch
    _fence_segment(sc, "x", 170.0, -210.0, -7.6, "fence_s_w", 0)
    _fence_segment(sc, "x", 170.0, 7.6, 210.0, "fence_s_e", 53)
    # north z=-170, gap for the service gate at x=-20
    _fence_segment(sc, "x", -170.0, -210.0, -24.6, "fence_n_w", 0)
    _fence_segment(sc, "x", -170.0, -15.4, 210.0, "fence_n_e", 49)
    # east x=210, gap for the fuel depot gate at z=-40
    _fence_segment(sc, "z", 210.0, -170.0, -44.6, "fence_e_n", 0)
    _fence_segment(sc, "z", 210.0, -35.4, 170.0, "fence_e_s", 34)
    # west x=-310 -> -210
    _fence_segment(sc, "z", -210.0, -170.0, 170.0, "fence_w", 0)
    # fence gate models at north (-20,-170) and east (210,-40)
    sc.merge_model("z12", "bv3_fence_gate", (-20.0, 0.0, -170.0), yaw=180.0,
                   skip_groups=("signs_red", "signs_white", "signs_yellow",
                                "sign_panels"), surface="wood", prio=3,
                   prefix="gate_n")
    sc.merge_model("z12", "bv3_fence_gate", (210.0, 0.0, -40.0), yaw=-90.0,
                   skip_groups=("signs_red", "signs_white", "signs_yellow",
                                "sign_panels"), surface="wood", prio=3,
                   prefix="gate_e")
    # atlas plates above the two service gates
    sc.g.box("z12", "mat_sign_dark", -20.0, 5.0, -169.55, 3.4, 1.3, 0.12)
    sign_at(sc, 12, -20.0, 5.0, -169.47, 2.6, 1.3, "+z")
    sc.g.box("z12", "mat_sign_dark", 209.55, 5.0, -40.0, 0.12, 1.3, 3.4)
    sign_at(sc, 6, 209.47, 5.0, -40.0, 2.6, 1.3, "-x")


# --------------------------------------------------------------------------
# Z01 - entrance, checkpoint, arch, stele
# --------------------------------------------------------------------------

def build_z01(sc: Scene):
    g = sc.g
    sc.merge_model("z01", "bv3_gate_arch", (0.0, 0.0, 168.5), yaw=0.0,
                   skip_groups=("signs_yellow",), surface="brick",
                   prefix="arch")
    sc.merge_model("z01", "bv3_checkpoint", (14.0, 0.0, 156.0), yaw=0.0,
                   surface="concrete", prefix="kp")
    sc.merge_model("z01", "bv3_stele", (-11.0, 0.0, 155.0), yaw=0.0,
                   skip_groups=("signs_yellow",), surface="concrete",
                   prefix="stele")
    sc.merge_model("z01", "bv3_board", (-16.0, 0.0, 163.0), yaw=12.0,
                   skip_groups=("signs_white", "signs_yellow"),
                   surface="wood", prefix="board")
    # poster sheet on the notice board
    sign_at(sc, 0, -16.35, 1.45, 162.78, 0.52, 0.52, "+z", posters=True)
    sign_at(sc, 3, -15.82, 1.45, 162.66, 0.52, 0.52, "+z", posters=True)
    # checkpoint signs: the model carries its own Russian plates (КПП,
    # ПРОХОДНАЯ, БЮРО ПРОПУСКОВ, ПОСТОРОННИМ ВХОД ВОСПРЕЩЁН, РЕЖИМ РАБОТЫ,
    # ВХОД); no overlapping atlas decals on top of them.
    # atlas plates on the fence inside face near the arch
    sign_at(sc, 11, 30.0, 2.6, 169.72, 2.0, 1.0, "-z")          # ШТРАФ
    sign_at(sc, 12, -34.0, 2.9, 169.72, 2.4, 1.2, "-z")         # РЕЖИМНЫЙ
    sign_at(sc, 7, 48.0, 2.4, 169.72, 2.4, 1.2, "-z")
    # The arch model already carries «ЗАВОД „ВОСХОД“» on both faces
    # (build_bv3_gate_arch.py); a one-sided atlas decal here duplicated the
    # inner sign and showed mirrored text from outside (spawn camera).
    # bollards along the road near the arch
    for i, bx in enumerate((-10.5, 10.5)):
        for j, bz in enumerate((152.0, 160.0, 166.0)):
            if abs(bx - 14.0) < 1.2 and bz > 152:
                continue
            g.box("z01", "mat_concrete", bx, 0.42, bz, 0.38, 0.84, 0.38)
            sc.collider("bollard_%d_%d" % (i, j), bx, 0.42, bz,
                        0.19, 0.42, 0.19, surface="concrete", prio=4)
    # props
    sc.cc0_prop("z01_barrier_a", "g3d_concrete_barrier", (-14.0, 0.0, 166.5),
                yaw=6.0, mat_override="mat_concrete", surface="concrete")
    sc.cc0_prop("z01_barrel_a", "ph_barrel", (17.5, 0.0, 161.0), yaw=12.0)
    sc.cc0_prop("z01_tyre_a", "ph_old_tyre", (-12.5, 0.0, 164.5), yaw=80.0)
    g.box("z01", "mat_concrete", -17.5, 0.25, 148.0, 1.2, 0.5, 0.8)
    g.box("z01", "mat_concrete", -17.2, 0.75, 148.1, 0.9, 0.5, 0.7)
    scatter_weeds(sc, [(-24.0, 140.0, 24.0, 168.0)], 18, 101,
                  exclude=[(-8.0, 140.0, 8.0, 168.0),
                           (-18.0, 152.0, 20.0, 168.0)])
    # puddles / cracks on the entrance road
    puddle(sc, 3.5, 152.0, 5.5, 3.8)
    puddle(sc, -4.0, 140.0, 4.0, 3.0)
    puddle(sc, 1.5, 120.0, 6.0, 3.6, y=0.10)
    crack_decal(sc, 4.8, 135.0, 4.5, 3.2, y=0.10)
    crack_decal(sc, -3.0, 146.0, 3.8, 2.8, y=0.10)


# --------------------------------------------------------------------------
# Z02 - factory management + canteen
# --------------------------------------------------------------------------

def build_z02(sc: Scene):
    g = sc.g
    sc.merge_model("z02", "bv3_admin", (-62.0, 0.0, 117.0), yaw=0.0,
                   surface="brick", prefix="admin")
    sc.cc0_prop("z02_fire_escape", "g3d_fire_escape", (-50.5, 0.0, 124.45),
                yaw=0.0, surface="metal")
    sc.merge_model("z02", "bv3_bench", (-74.0, 0.0, 126.2), yaw=0.0,
                   surface="concrete", prefix="bench_a")
    sc.merge_model("z02", "bv3_bench", (-60.5, 0.0, 126.2), yaw=0.0,
                   surface="concrete", prefix="bench_b")
    sc.merge_model("z02", "bv3_dry_tree", (-92.0, 0.0, 131.0), yaw=20.0,
                   surface="wood", prefix="tree_a")
    sc.merge_model("z02", "bv3_dry_tree", (-28.0, 0.0, 133.0), yaw=200.0,
                   surface="wood", prefix="tree_b")
    # canteen sign and entrance posters on the south facade z=124.2 / annex
    sign_at(sc, 4, -36.0, 3.1, 128.78, 2.4, 1.2, "+z")           # СТОЛОВАЯ
    sign_at(sc, 2, -56.0, 2.2, 124.32, 2.6, 1.3, "+z")           # ЗАВОДОУПРАВЛЕНИЕ
    sign_at(sc, 0, -49.6, 1.75, 124.32, 0.5, 0.5, "+z", posters=True)
    sign_at(sc, 4, -48.9, 1.75, 124.32, 0.5, 0.5, "+z", posters=True)
    sign_at(sc, 8, -70.6, 1.75, 124.32, 0.5, 0.5, "+z", posters=True)
    puddle(sc, -64.0, 131.5, 4.5, 3.0)
    puddle(sc, -46.0, 127.0, 3.2, 2.4)
    crack_decal(sc, -80.0, 130.0, 4.0, 2.6)
    # weeds between the alley and the administrative yard
    scatter_weeds(sc, [(-88.0, 126.0, -26.0, 136.0)], 34, 201,
                  exclude=[(-82.0, 108.0, -26.0, 129.5),
                           (-84.0, 124.0, -34.0, 130.0),
                           (-10.0, 60.0, 10.0, 160.0),
                           (-210.0, 126.0, -8.0, 134.0)])
    g.mound("z02", "mat_dirt", -90.0, 138.0, 2.8, 0.7, sides=8, yaw=15.0)


# --------------------------------------------------------------------------
# Z03 - ЦЕХ №1 (hero building at (40, 0, 4))
# --------------------------------------------------------------------------

def build_z03(sc: Scene):
    g = sc.g
    sc.merge_model("z03", "bv3_cex1", (40.0, 0.0, 4.0), yaw=0.0,
                   skip_groups=("signs_yellow",),
                   surface="concrete", prefix="cex")
    # roof colliders with two 12x4 openings at world (20,4) and (70,4)
    # (local (-20,0) and (30,0) -> world x 20 / 70, z 4)
    rx0, rx1 = -20.3, 100.3
    rz0, rz1 = -32.3, 40.3
    roof_boxes = [
        ("roof_n", (rx0 + rx1) * 0.5, (rz0 + 2.0) * 0.5, rx1 - rx0,
         2.0 - rz0),
        ("roof_s", (rx0 + rx1) * 0.5, (6.0 + rz1) * 0.5, rx1 - rx0,
         rz1 - 6.0),
        ("roof_w", (rx0 + 14.0) * 0.5, 4.0, 14.0 - rx0, 4.0),
        ("roof_m", (26.0 + 64.0) * 0.5, 4.0, 64.0 - 26.0, 4.0),
        ("roof_e", (76.0 + rx1) * 0.5, 4.0, rx1 - 76.0, 4.0),
    ]
    for (bid, cx, cz, w, d) in roof_boxes:
        sc.collider("cex_" + bid, cx, 21.9, cz, w * 0.5, 0.55, d * 0.5,
                    surface="concrete", prio=2)
    # exterior facade signs (atlas; model's own signs are kept elsewhere)
    sign_at(sc, 0, 40.0, 12.0, 40.42, 8.0, 4.0, "+z")            # ЦЕХ №1
    sign_at(sc, 24, 16.0, 3.6, 40.42, 2.4, 1.2, "+z")            # ОПАСНАЯ ЗОНА
    sign_at(sc, 7, 66.0, 3.6, 40.42, 2.4, 1.2, "+z")             # ПОСТОРОННИМ
    sign_at(sc, 0, 40.0, 11.0, -32.42, 7.0, 3.5, "-z")           # ЦЕХ №1
    sign_at(sc, 8, 24.0, 3.4, -32.42, 2.2, 1.1, "-z")
    sign_at(sc, 26, 52.0, 3.0, -32.42, 2.0, 1.0, "-z")
    sign_at(sc, 0, 100.42, 11.0, 16.0, 7.0, 3.5, "+x")           # ЦЕХ №1
    sign_at(sc, 8, 100.42, 3.4, 30.0, 2.2, 1.1, "+x")
    sign_at(sc, 0, -20.42, 8.3, 16.0, 6.8, 3.4, "-x")            # ЦЕХ №1 (west)
    # interior wall signs (readable from inside the nave)
    sign_at(sc, 0, 40.0, 9.2, 39.72, 6.0, 3.0, "-z")             # ЦЕХ №1
    sign_at(sc, 8, 10.0, 6.3, 39.72, 2.2, 1.1, "-z")
    sign_at(sc, 9, 70.0, 6.3, 39.72, 2.2, 1.1, "-z")
    sign_at(sc, 10, -19.6, 7.0, 14.0, 2.4, 1.2, "+x")            # ВЫСОКОЕ
    sign_at(sc, 26, 99.62, 6.8, 20.0, 2.2, 1.1, "-x")            # НЕ КУРИТЬ
    sign_at(sc, 24, 10.0, 6.5, -31.72, 2.4, 1.2, "+z")           # ОПАСНАЯ ЗОНА
    sign_at(sc, 25, 24.0, 5.6, 39.72, 2.0, 1.0, "-z")
    sign_at(sc, 23, 56.0, 5.6, 39.72, 2.2, 1.1, "-z")
    sign_at(sc, 10, 99.62, 4.2, 34.0, 2.0, 1.0, "-x")
    sign_at(sc, 20, -19.6, 4.4, 24.0, 1.2, 0.6, "+x")
    sign_at(sc, 9, 10.0, 4.6, -31.72, 2.0, 1.0, "+z")
    sign_at(sc, 24, 70.0, 4.6, -31.72, 2.0, 1.0, "+z")
    # interior clutter (merged, low tris; clear of gates and roof openings)
    for i, (cx, cy, cz, yaw) in enumerate((
            (-8.0, 0.0, 18.0, 15.0), (-8.2, 0.56, 18.4, 40.0))):
        sc.cc0_prop("z03_crate_%d" % i, "ph_wooden_crate", (cx, cy, cz),
                    yaw=yaw, scale=1.55, surface="wood", colliders=False)
    for i, (bx, bz) in enumerate(((28.5, 27.5), (29.3, 28.2))):
        sc.cc0_prop("z03_barrel_%d" % i, "ph_barrel", (bx, 0.0, bz),
                    yaw=17.0 * i, surface="metal")
    sc.cc0_prop("z03_bstack", "g3d_barrel_stack", (82.0, 0.0, -24.0),
                yaw=25.0, surface="metal")
    # interior cold halos near the truss lamps (kept high, away from signs)
    for (hx, hz) in ((0.0, -10.0), (0.0, 20.0), (40.0, -16.0),
                     (40.0, 22.0), (72.0, 0.0), (92.0, 26.0),
                     (20.0, 12.0), (62.0, 14.0)):
        g.halo("mat_glow_cold", hx, 10.2, hz, 1.5, 1.5)
    for (hx, hz) in ((-21.4, 4.0), (101.4, 4.0)):
        g.halo("mat_glow_warm", hx, 6.45, hz, 1.5, 1.5)
    # puddles along the gates
    puddle(sc, 40.0, 47.0, 5.0, 4.0, y=0.10)
    puddle(sc, 106.0, 4.0, 4.5, 3.5, y=0.10)
    puddle(sc, -24.0, 4.0, 4.0, 3.2)
    puddle(sc, 40.0, -36.0, 4.5, 3.5, y=0.10)
    scatter_weeds(sc, [(2.0, 42.0, 96.0, 58.0)], 22, 301,
                  exclude=[(34.0, 40.0, 46.0, 52.0),
                           (-8.0, 52.0, 40.0, 60.0)])
    scatter_weeds(sc, [(-18.0, -42.0, 34.0, -34.0)], 12, 302)


# --------------------------------------------------------------------------
# Z04 - boiler house and 45 m chimney
# --------------------------------------------------------------------------

def build_z04(sc: Scene):
    g = sc.g
    sc.merge_model("z04", "bv3_boiler", (-102.0, 0.0, -117.0), yaw=0.0,
                   skip_groups=("signs_red", "signs_yellow"),
                   surface="brick", prefix="boiler")
    sc.merge_model("z04", "bv3_chimney", (-120.0, 0.0, -134.0), yaw=0.0,
                   surface="brick", prefix="chimney")
    # roof colliders around the 8x6 breach at local x[-4,4] z[-3,3]
    rboxes = [
        (-102.0, -123.0, 17.0, 6.0),   # z[-9,-3]
        (-102.0, -111.0, 17.0, 6.0),   # z[3,9]
        (-112.5, -117.0, 5.0, 6.0),    # x[-17,-4] z[-3,3]
        (-91.5, -117.0, 5.0, 6.0),     # x[4,17] z[-3,3]
    ]
    for i, (cx, cz, w, d) in enumerate(rboxes):
        sc.collider("boiler_roof_%d" % i, cx, 11.05, cz, w * 0.5, 0.25,
                    d * 0.5, surface="concrete", prio=2)
    # chimney red beacon halo
    g.halo("mat_glow_red", -120.0, 47.55, -134.0, 1.7, 1.7)
    # coal heaps and rubble
    for i, (mx, mz, r, h) in enumerate(((-88.0, -128.0, 5.0, 1.6),
                                        (-82.0, -122.0, 3.4, 1.1),
                                        (-90.5, -134.0, 4.0, 1.25))):
        g.mound("z04", "mat_coal", mx, mz, r, h, sides=9, yaw=13.0 * i)
    sc.merge_model("z04", "bv3_brick_pile", (-78.0, 0.0, -100.0), yaw=20.0,
                   surface="brick", prefix="brick_a")
    sc.merge_model("z04", "bv3_brick_pile", (-120.0, 0.0, -100.5), yaw=-15.0,
                   surface="brick", prefix="brick_b")
    sc.merge_model("z04", "bv3_concrete_rings", (-79.0, 0.0, -112.0), yaw=10.0,
                   surface="concrete", prefix="rings")
    sc.merge_model("z04", "bv3_trash_pile", (-110.0, 0.0, -99.5), yaw=40.0,
                   surface="dirt", prefix="trash")
    sc.merge_model("z04", "bv3_scrap_metal", (-127.0, 0.0, -112.0), yaw=25.0,
                   surface="metal", prefix="scrap")
    sc.cc0_prop("z04_barrel", "ph_barrel", (-88.0, 0.0, -102.0), yaw=0.0)
    # signs on the boiler south wall (z=-108.25 faces +z)
    sign_at(sc, 3, -102.0, 7.1, -108.28, 3.4, 1.7, "+z")         # КОТЕЛЬНАЯ
    sign_at(sc, 27, -113.4, 3.2, -108.28, 2.2, 1.1, "+z")        # ПАР — ОПАСНО
    sign_at(sc, 25, -89.6, 3.2, -108.28, 2.2, 1.1, "+z")         # ОГНЕОПАСНО
    # chimney base sign
    sign_at(sc, 8, -120.0, 1.7, -131.4, 1.8, 0.9, "+z")
    puddle(sc, -102.0, -99.0, 4.0, 2.8, y=0.10)
    puddle(sc, -86.0, -119.0, 3.5, 2.6)
    scatter_weeds(
        sc, [(-138.0, -145.0, -68.0, -92.0)], 34, 401,
        exclude=[(-122.0, -128.0, -82.0, -106.0),
                 (-102.0, -108.5, -126.0, -99.0),
                 (-140.0, -145.0, -100.0, -100.0)])
    g.mound("z04", "mat_dirt", -130.0, -101.0, 3.2, 0.9, sides=8, yaw=20.0)
    g.box("z04", "mat_concrete", -76.0, 0.22, -104.0, 1.4, 0.44, 0.9)
    g.box("z04", "mat_concrete", -76.1, 0.66, -104.1, 1.0, 0.44, 0.7)


# --------------------------------------------------------------------------
# Z05 - Rozhnovsky water tower
# --------------------------------------------------------------------------

def build_z05(sc: Scene):
    g = sc.g
    sc.merge_model("z05", "bv3_watertower", (-168.0, 0.0, -45.0), yaw=0.0,
                   skip_groups=("signs_red", "signs_yellow", "signs_white"),
                   surface="metal", prefix="tower")
    sc.merge_model("z05", "bv3_concrete_rings", (-158.0, 0.0, -36.0),
                   yaw=30.0, surface="concrete", prefix="rings")
    # atlas plates on the booth and tower base
    sign_at(sc, 13, -161.5, 2.15, -43.28, 2.2, 1.1, "+z")        # БАШНЯ
    sign_at(sc, 28, -168.0, 0.6, -42.92, 1.2, 0.6, "+z")         # ВОДА
    sign_at(sc, 8, -168.0, 1.9, -42.92, 1.4, 0.7, "+z")
    sc.cc0_prop("z05_barrel", "ph_barrel", (-154.4, 0.0, -52.0), yaw=0.0)
    sc.cc0_prop("z05_tyre", "ph_old_tyre", (-161.0, 0.0, -38.5), yaw=70.0)
    g.box("z05", "mat_concrete", -159.5, 0.25, -40.0, 1.3, 0.5, 0.8)
    g.box("z05", "mat_concrete", -159.6, 0.7, -40.1, 0.9, 0.4, 0.6)
    puddle(sc, -163.0, -34.0, 4.2, 3.0)
    scatter_weeds(sc, [(-195.0, -88.0, -140.0, -18.0)], 30, 501,
                  exclude=[(-178.0, -56.0, -152.0, -32.0)])


# --------------------------------------------------------------------------
# Z06 - GSK garages + motor pool
# --------------------------------------------------------------------------

def build_z06(sc: Scene):
    g = sc.g
    sc.merge_model("z06", "bv3_autopark", (-130.0, 0.0, 38.0), yaw=0.0,
                   skip_groups=("signs_red", "signs_white", "signs_yellow"),
                   surface="brick", prefix="autopark")
    sign_at(sc, 19, -130.0, 4.9, 44.32, 3.0, 1.5, "+z")          # АВТОПАРК
    sign_at(sc, 5, -148.2, 2.45, 76.86, 1.9, 0.95, "+z")         # ГАРАЖИ
    sign_at(sc, 31, -162.6, 1.25, 82.74, 1.2, 0.6, "-z")         # БОКС №1
    # two rows of 7 garage boxes, 4 open for fly-in
    xs = (-166.2, -162.6, -159.0, -155.4, -151.8, -148.2, -144.6)
    for i, gx in enumerate(xs):
        open_a = i in (2, 5)
        sc.merge_model("z06", "bv3_garages_open" if open_a else "bv3_garages",
                       (gx, 0.0, 85.9), yaw=180.0,
                       skip_groups=("signs_red", "signs_white", "signs_yellow",
                                    "sign_panels"),
                       surface="brick", prefix="gar_a_%d" % i)
        open_b = i in (1, 4)
        sc.merge_model("z06", "bv3_garages_open" if open_b else "bv3_garages",
                       (gx, 0.0, 73.7), yaw=0.0,
                       skip_groups=("signs_red", "signs_white", "signs_yellow",
                                    "sign_panels"),
                       surface="brick", prefix="gar_b_%d" % i)
    sc.merge_model("z06", "bv3_toilet", (-170.5, 0.0, 58.0), yaw=0.0,
                   skip_groups=("signs_white",), surface="brick",
                   prefix="toilet")
    sc.merge_model("z06", "bv3_dry_tree", (-176.0, 0.0, 47.0), yaw=70.0,
                   surface="wood", prefix="tree")
    # props
    sc.cc0_prop("z06_car", "g3d_rusty_car", (-132.0, 0.0, 62.0), yaw=25.0,
                surface="metal")
    sc.cc0_prop("z06_dumpster_a", "g3d_dumpster", (-160.0, 0.0, 70.0),
                yaw=0.0, surface="metal")
    sc.cc0_prop("z06_bstack_a", "g3d_barrel_stack", (-147.0, 0.0, 88.0),
                yaw=30.0, surface="metal")
    sc.cc0_prop("z06_barrier", "g3d_concrete_barrier", (-124.0, 0.0, 45.0),
                yaw=88.0, mat_override="mat_concrete", surface="concrete")
    sc.cc0_prop("z06_tyre_a", "ph_old_tyre", (-154.0, 0.0, 79.8), yaw=90.0)
    sc.cc0_prop("z06_pallet_a", "g3d_pallet", (-139.0, 0.0, 80.0), yaw=5.0)
    sc.cc0_prop("z06_pallet_b", "g3d_pallet", (-139.1, 0.14, 80.1), yaw=8.0)
    sc.cc0_prop("z06_crate", "ph_wooden_crate", (-157.0, 0.0, 73.7),
                yaw=20.0, scale=2.2)
    # lamps along the access road
    street_lamp(sc, -130.0, 86.0, yaw=0.0, prefix="lp_z06a")
    street_lamp(sc, -130.0, 56.0, yaw=180.0, prefix="lp_z06b")
    puddle(sc, -124.0, 78.0, 4.0, 3.0, y=0.09)
    puddle(sc, -148.0, 79.8, 5.0, 2.4, y=0.09)
    scatter_weeds(sc, [(-178.0, 45.0, -88.0, 95.0)], 42, 601,
                  exclude=[(-172.0, 70.0, -138.0, 92.0),
                           (-144.0, 31.0, -116.0, 60.0),
                           (-130.0, 45.0, -118.0, 128.0),
                           (-170.0, 70.0, -138.0, 84.0)])
    g.box("z06", "mat_concrete", -136.0, 0.22, 52.0, 2.4, 0.44, 1.2)
    g.box("z06", "mat_concrete", -136.1, 0.66, 52.1, 2.0, 0.44, 0.9)
    g.cyl("z06", "mat_concrete_dark", -92.0, 58.0, 0.0, 0.9, 0.55, 0.55,
          sides=10, caps=True)


# --------------------------------------------------------------------------
# Z07 - workers' settlement
# --------------------------------------------------------------------------

def build_z07(sc: Scene):
    g = sc.g
    p5_skip = ("signs_white", "signs_red", "signs_yellow",
               "balcony_rails", "roof_metal", "entrance_canopies",
               "sign_panels", "doors", "panel_seams")
    for tag, pos, yw in (("a", (-185.0, 0.0, 112.0), 0.0),
                         ("b", (-150.0, 0.0, 112.0), 0.0),
                         ("c", (-180.0, 0.0, 158.0), 180.0)):
        sc.custom_prop("p5_%s" % tag, "bv3_panel5", pos, yaw=yw,
                       skip_groups=p5_skip, surface="concrete", prio=2)
    sc.merge_model("z07", "bv3_panel9", (-125.0, 0.0, 150.0), yaw=180.0,
                   skip_groups=("signs_white", "signs_yellow"),
                   surface="concrete", prefix="p9")
    # house / entrance plates and posters
    sign_at(sc, 21, -185.0, 2.45, 118.14, 1.2, 0.6, "+z")        # ДОМ 1
    sign_at(sc, 20, -190.5, 2.3, 118.14, 1.0, 0.5, "+z")         # ПОДЪЕЗД 1
    sign_at(sc, 22, -150.0, 2.75, 118.14, 1.8, 0.9, "+z")        # УЛ. ЗАВОДСКАЯ
    sign_at(sc, 21, -180.0, 2.45, 151.86, 1.2, 0.6, "-z")        # ДОМ 1
    sign_at(sc, 21, -125.0, 2.45, 143.72, 1.2, 0.6, "-z")
    for i, (px, py, pz, fc, cell) in enumerate((
            (-194.6, 1.65, 118.16, "+z", 0),
            (-193.9, 1.6, 118.16, "+z", 4),
            (-175.4, 1.65, 118.16, "+z", 8),
            (-141.4, 1.65, 118.16, "+z", 1),
            (-140.7, 1.6, 118.16, "+z", 9),
            (-174.4, 1.6, 151.84, "-z", 2),
            (-121.0, 1.7, 143.7, "-z", 5))):
        sign_at(sc, cell, px, py, pz, 0.48, 0.48, fc, posters=True)
    # courtyard: benches, trees, playground, greenhouse, toilet
    sc.merge_model("z07", "bv3_bench", (-166.0, 0.0, 137.5), yaw=0.0,
                   surface="concrete", prefix="bench_a")
    sc.merge_model("z07", "bv3_bench", (-152.0, 0.0, 143.0), yaw=90.0,
                   surface="concrete", prefix="bench_b")
    sc.merge_model("z07", "bv3_bench", (-178.0, 0.0, 138.0), yaw=180.0,
                   surface="concrete", prefix="bench_c")
    for i, (tx, tz, ty) in enumerate(((-176.0, 144.0, 20.0),
                                      (-145.0, 145.0, 140.0),
                                      (-203.0, 132.0, 70.0),
                                      (-110.0, 132.0, 220.0))):
        sc.merge_model("z07", "bv3_dry_tree", (tx, 0.0, tz), yaw=ty,
                       surface="wood", prefix="tree_%d" % i)
    sc.merge_model("z07", "bv3_greenhouse", (-190.0, 0.0, 146.0), yaw=8.0,
                   surface="wood", prefix="greenhouse")
    sc.merge_model("z07", "bv3_toilet", (-139.0, 0.0, 156.0), yaw=0.0,
                   skip_groups=("signs_white",), surface="brick",
                   prefix="toilet")
    # sandbox + swings (procedural)
    g.box("z07", "mat_wood_dark", -161.0, 0.14, 139.5, 3.2, 0.28, 0.22)
    g.box("z07", "mat_wood_dark", -161.0, 0.14, 142.7, 3.2, 0.28, 0.22)
    g.box("z07", "mat_wood_dark", -162.5, 0.14, 141.1, 0.22, 0.28, 3.2)
    g.box("z07", "mat_wood_dark", -159.5, 0.14, 141.1, 0.22, 0.28, 3.2)
    g.box("z07", "mat_grass_dry", -161.0, 0.1, 141.1, 2.9, 0.16, 2.9,
          tile=2.0)
    for sx in (-158.0, -155.0):
        g.box("z07", "mat_metal_dark", sx, 1.2, 146.5, 0.14, 2.4, 0.14)
    g.box("z07", "mat_metal_dark", -156.5, 2.42, 146.5, 3.2, 0.14, 0.16)
    for sx in (-157.4, -155.6):
        g.box("z07", "mat_flat_cable" if False else "mat_metal_dark",
              sx, 1.9, 146.5, 0.04, 1.0, 0.04)
        g.box("z07", "mat_wood_dark", sx, 1.35, 146.5, 0.6, 0.07, 0.28)
    sc.collider("z07_sandbox", -161.0, 0.25, 141.1, 1.65, 0.25, 1.65,
                surface="dirt", prio=4)
    sc.collider("z07_swings", -156.5, 1.25, 146.5, 1.7, 1.25, 0.2,
                surface="metal", prio=4)
    # dumpsters, tyres, crates
    sc.cc0_prop("z07_dump_b", "g3d_dumpster", (-136.0, 0.0, 138.0),
                yaw=15.0, surface="metal")
    sc.cc0_prop("z07_tyre_a", "ph_old_tyre", (-171.0, 0.0, 147.0), yaw=90.0)
    sc.cc0_prop("z07_crate", "ph_wooden_crate", (-133.0, 0.0, 151.0),
                yaw=10.0, scale=2.0)
    g.mound("z07", "mat_dirt", -108.0, 138.0, 3.0, 0.8, sides=8, yaw=30.0)
    g.box("z07", "mat_wood_dark", -166.0, 0.4, 150.0, 1.6, 0.8, 0.5)
    # lamps
    street_lamp(sc, -172.0, 135.4, yaw=0.0, prefix="lp_z07a")
    street_lamp(sc, -146.0, 124.6, yaw=90.0, prefix="lp_z07b")
    street_lamp(sc, -112.0, 140.0, yaw=180.0, prefix="lp_z07c")
    puddle(sc, -176.0, 130.0, 5.0, 3.2, y=0.09)
    puddle(sc, -150.0, 141.0, 4.0, 3.0)
    puddle(sc, -190.0, 140.0, 4.4, 3.2)
    scatter_weeds(sc, [(-208.0, 95.0, -102.0, 168.0)], 58, 701,
                  exclude=[(-201.0, 104.0, -169.0, 119.0),
                           (-166.0, 104.0, -134.0, 119.0),
                           (-196.0, 150.0, -164.0, 165.0),
                           (-135.0, 143.0, -115.0, 158.0),
                           (-210.0, 126.0, -8.0, 134.0),
                           (-170.0, 134.0, -150.0, 150.0)])
