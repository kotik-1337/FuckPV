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
# Building footprints cut out of the ground partition (world-space
# x0, z0, x1, z1).  Their own model floors (enlarged to the outer wall
# faces) cover the hole, so the interior floor and the flat terrain never
# overlap coplanar (PO T-016 item 2: permanent texture flicker in CEX No.1).
GROUND_HOLES = [
    (-20.25, -32.25, 100.25, 40.25),     # CEX No.1
    (-119.25, -126.25, -84.75, -107.75),  # boiler house
]

# (name, material_key, cx, cz, w, d, y)
GROUND_SLABS = [
    # One uniform overgrown field base across the whole fence interior (the
    # former 2x2 quadrant material checkerboard was visible from the air).
    ("base_nw", "ground_dirt_grass", -105.0, -85.0, 210.0, 170.0, 0.0),
    ("base_ne", "ground_dirt_grass", 105.0, -85.0, 210.0, 170.0, 0.0),
    ("base_sw", "ground_dirt_grass", -105.0, 85.0, 210.0, 170.0, 0.0),
    ("base_se", "ground_dirt_grass", 105.0, 85.0, 210.0, 170.0, 0.0),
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
    ("pad_z13_gravel", "ground_gravel", 19.0, -86.0, 30.0, 48.0, 0.04),
]


def _decal_hash(x, z, salt=0):
    h = (int(round(x * 37.0 + salt * 11.0)) * 73856093
         ^ int(round(z * 53.0 + salt * 17.0)) * 19349663)
    h &= 0x7FFFFFFF
    h ^= h >> 13
    h = (h * 1274126177) & 0x7FFFFFFF
    return h


def ground_decal(sc: Scene, mat, x, z, w, d, y=0.06, cell=0,
                 rot_deg=0.0, cols=2, rows=2):
    """Flat ground decal quad (2x2 atlas cell, random orientation)."""
    try:
        import bv3_ground as _G
        _G.note_flat(x, z, 0.5 * math.hypot(w, d) + 1.2)
    except Exception:
        pass
    col = int(cell) % cols
    row = (int(cell) // cols) % rows
    u0, u1 = col / float(cols), (col + 1) / float(cols)
    v0, v1 = row / float(rows), (row + 1) / float(rows)
    hw, hd = w * 0.5, d * 0.5
    a = math.radians(float(rot_deg))
    ca, sa = math.cos(a), math.sin(a)

    def pt(lx, lz):
        return (x + lx * ca - lz * sa, y, z + lx * sa + lz * ca)

    p0 = pt(-hw, hd)
    p1 = pt(hw, hd)
    p2 = pt(hw, -hd)
    p3 = pt(-hw, -hd)
    g = sc.g
    g.tri("fx_decal", mat, p0, p1, p2, (u0, v1), (u1, v1), (u1, v0))
    g.tri("fx_decal", mat, p0, p2, p3, (u0, v1), (u1, v0), (u0, v0))


def _sign_backing(sc: Scene, x, y, z, w, h, facing):
    """Dark metal plate 1 cm behind a decal (support + opaque back side).

    Alpha-tested decals are drawn without face culling, so every free-standing
    or wall-mounted plate gets an opaque dark backing box: from behind one
    sees the metal back, never mirrored text.
    """
    bw, bh, bt = w + 0.10, h + 0.10, 0.05
    nx = 1.0 if facing == "+x" else (-1.0 if facing == "-x" else 0.0)
    nz = 1.0 if facing == "+z" else (-1.0 if facing == "-z" else 0.0)
    ox, oz = x - nx * 0.035, z - nz * 0.035
    if nx != 0.0:
        sc.g.box("fx_sign_back", "mat_sign_dark", ox, y, oz, bt, bh, bw)
    else:
        sc.g.box("fx_sign_back", "mat_sign_dark", ox, y, oz, bw, bh, bt)


def sign_at(sc: Scene, idx, x, y, z, w, h, facing, posters=False,
            backing=True):
    if posters:
        sc.g.decal("decal_posters", x, y, z, w, h, facing, idx, 4, 4)
    else:
        sc.g.decal("decal_signs", x, y, z, w, h, facing, idx, 4, 8)
    if backing:
        _sign_backing(sc, x, y, z, w, h, facing)


def hero_sign_at(sc: Scene, x, y, z, w, h, facing, backing=True):
    """Hero «ЦЕХ №1» facade strip (bv3_sign_cex1_hero, full UV 0..1)."""
    sc.g.quad_face("fx_decal", "decal_sign_hero", x, y, z, w, h, facing,
                   uv_rect=(0.0, 0.0, 1.0, 1.0), tile=1.0)
    if backing:
        _sign_backing(sc, x, y, z, w, h, facing)


def puddle(sc: Scene, x, z, w, d, y=0.065):
    # T-020: organic 2x2 atlas variant, random heading, no giant ovals
    w = min(float(w), 3.8)
    d = min(float(d), 2.6)
    h = _decal_hash(x, z, 3)
    ground_decal(sc, "decal_puddle", x, z, w, d, y=y,
                 cell=h % 4, rot_deg=float((h >> 5) % 360))


def crack_decal(sc: Scene, x, z, w, d, y=0.065):
    w = min(float(w), 3.6)
    d = min(float(d), 2.4)
    h = _decal_hash(x, z, 9)
    ground_decal(sc, "decal_crack", x, z, w, d, y=y,
                 cell=h % 4, rot_deg=float((h >> 4) % 360))


# --------------------------------------------------------------------------
# Perimeter fence (procedural sections on bv3_fence_wood texture) and steppe
# --------------------------------------------------------------------------

FENCE_TEX_U = 8.0   # T-020 review: 1024x512 texture spans 8 m x 6 m
FENCE_TEX_V = 6.0


def _fence_quad_x(g, mat, x0, x1, z, h, u0):
    u1 = u0 + (x1 - x0) / FENCE_TEX_U
    y0, y1 = 0.05, 0.05 + h
    v0, v1 = 0.0, (y1 - y0) / FENCE_TEX_V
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
    u1 = u0 + (z1 - z0) / FENCE_TEX_U
    y0, y1 = 0.05, 0.05 + h
    v0, v1 = 0.0, (y1 - y0) / FENCE_TEX_V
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
    # T-020 review: continuous world-space U (8 m texture, 32 boards) with a
    # per-side phase offset and two subtle board variants picked per section
    # so the fence no longer repeats one stamp every 4 m.
    u_phase = h01(int(round(fixed)) * 7 + idx0 + 3, 211) * FENCE_TEX_U
    u0 = (a + u_phase) / FENCE_TEX_U
    k = idx0
    for i in range(n):
        s0 = a + i * sec
        s1 = s0 + sec
        h = 5.55 + 0.35 * h01(k, 71)
        mat = "mat_wood_fence_b" if h01(k, 73) < 0.30 else "mat_wood_fence"
        if orient == "x":
            _fence_quad_x(g, mat, s0, s1, fixed, h, u0)
        else:
            _fence_quad_z(g, mat, s0, s1, fixed, h, u0)
        u0 += sec / FENCE_TEX_U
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
    # collider: split into <= 80 m boxes
    m = max(1, int(math.ceil(length / 80.0)))
    seg = length / m
    for j in range(m):
        c0 = a + j * seg
        c1 = c0 + seg
        cm = (c0 + c1) * 0.5
        cid = "%s_%d_%d" % (tags, int(round(cm)), int(round(fixed)))
        if orient == "x":
            sc.collider(cid, cm, 3.05, fixed, seg * 0.5, 3.05, 0.10,
                        surface="wood", prio=3)
        else:
            sc.collider(cid, fixed, 3.05, cm, 0.10, 3.05, seg * 0.5,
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
                   skip_groups=("signs_white", "signs_yellow",
                                "sign_panels"), surface="wood", prio=3,
                   prefix="gate_n")
    sc.merge_model("z12", "bv3_fence_gate", (210.0, 0.0, -40.0), yaw=-90.0,
                   skip_groups=("signs_white", "signs_yellow",
                                "sign_panels"), surface="wood", prio=3,
                   prefix="gate_e")
    # atlas plates flush on the fence inner faces above the service gates
    # (north fence inner face z=-169.97; east fence inner face x=209.97);
    # sign_at adds the opaque dark backing plate.
    sign_at(sc, 12, -20.0, 5.0, -169.905, 2.6, 1.2, "+z")
    sign_at(sc, 6, 209.905, 5.0, -40.0, 2.6, 1.2, "-x")


# --------------------------------------------------------------------------
# Z01 - entrance, checkpoint, arch, stele
# --------------------------------------------------------------------------

def build_z01(sc: Scene):
    g = sc.g
    sc.merge_model("z01", "bv3_gate_arch", (0.0, 0.0, 168.5), yaw=0.0,
                   surface="brick", prefix="arch")
    sc.merge_model("z01", "bv3_checkpoint", (14.0, 0.0, 156.0), yaw=0.0,
                   surface="concrete", prefix="kp")
    sc.merge_model("z01", "bv3_stele", (-11.0, 0.0, 155.0), yaw=0.0,
                   surface="concrete", prefix="stele")
    sc.merge_model("z01", "bv3_board", (-16.0, 0.0, 163.0), yaw=0.0,
                   skip_groups=("signs_white", "signs_yellow"),
                   surface="wood", prefix="board")
    # poster sheets flush on the notice-board face (papers front z=163.04);
    # the opaque board blocks the back side, no extra backing plate needed.
    sign_at(sc, 0, -16.35, 1.45, 163.06, 0.46, 0.46, "+z", posters=True,
            backing=False)
    sign_at(sc, 3, -15.82, 1.45, 163.06, 0.46, 0.46, "+z", posters=True,
            backing=False)
    # checkpoint signs: the model carries its own Russian plates (КПП,
    # ПРОХОДНАЯ, БЮРО ПРОПУСКОВ, ПОСТОРОННИМ ВХОД ВОСПРЕЩЁН, РЕЖИМ РАБОТЫ,
    # ВХОД); no overlapping atlas decals on top of them.
    # atlas plates on the fence inside face near the arch
    sign_at(sc, 11, 30.0, 2.6, 169.905, 2.0, 1.0, "-z")         # МЕДПУНКТ (green)
    sign_at(sc, 12, -34.0, 2.9, 169.905, 2.4, 1.2, "-z")        # РЕЖИМНЫЙ ОБЪЕКТ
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
                yaw=6.0, mat_override="mat_concrete_barrier", surface="concrete")
    sc.cc0_prop("z01_barrel_a", "ph_barrel", (17.5, 0.0, 161.0), yaw=12.0)
    sc.cc0_prop("z01_tyre_a", "ph_old_tyre", (-12.5, 0.0, 164.5), yaw=80.0)
    g.box("z01", "mat_concrete", -17.5, 0.25, 148.0, 1.2, 0.5, 0.8)
    g.box("z01", "mat_concrete", -17.2, 0.75, 148.1, 0.9, 0.5, 0.7)
    scatter_weeds(sc, [(-24.0, 140.0, 24.0, 168.0)], 18, 101,
                  exclude=[(-8.0, 140.0, 8.0, 168.0),
                           (-18.0, 152.0, 20.0, 168.0)])
    # puddles / cracks on the entrance road (T-020: few, organic, smaller)
    puddle(sc, 3.5, 152.0, 3.4, 2.2)
    puddle(sc, -4.0, 140.0, 2.8, 2.0)
    puddle(sc, 1.5, 120.0, 3.6, 2.2, y=0.10)
    crack_decal(sc, 4.8, 135.0, 3.4, 2.3, y=0.10)
    # T-023: street distribution cabinet (ShR11) by the checkpoint
    sc.merge_model("z01", "bv3_shr_cabinet", (8.2, 0.0, 151.5), yaw=0.0,
                   surface="metal", prefix="shr")
    sign_at(sc, 10, 8.2, 1.10, 151.742, 0.50, 0.25, "+z")  # ВЫСОКОЕ НАПРЯЖЕНИЕ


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
    # Soviet mesh signs on the model (СТОЛОВАЯ, ЗАВОДОУПРАВЛЕНИЕ, ДИРЕКЦИЯ,
    # ПРОФКОМ, ДОСКА ПОЧЁТА, ВЫХОД, ПРИЁМ ГРАЖДАН) are the single source:
    # the old duplicate atlas decals are removed.  Three paper notices sit on
    # the clear wall band below the ground-floor windows (face z=124.25).
    sign_at(sc, 0, -74.4, 1.42, 124.315, 0.45, 0.45, "+z", posters=True)
    sign_at(sc, 4, -73.8, 1.42, 124.315, 0.45, 0.45, "+z", posters=True)
    sign_at(sc, 8, -61.8, 1.42, 124.315, 0.45, 0.45, "+z", posters=True)
    puddle(sc, -64.0, 131.5, 3.0, 2.0)
    crack_decal(sc, -80.0, 130.0, 3.0, 2.0)
    # weeds between the alley and the administrative yard
    scatter_weeds(sc, [(-88.0, 126.0, -26.0, 136.0)], 34, 201,
                  exclude=[(-82.0, 108.0, -26.0, 129.5),
                           (-84.0, 124.0, -34.0, 130.0),
                           (-10.0, 60.0, 10.0, 160.0),
                           (-210.0, 126.0, -8.0, 134.0)])
    g.mound("z02", "mat_dirt", -90.0, 138.0, 2.8, 0.7, sides=8, yaw=15.0)
    # T-023: two roof ventilator deflectors on the admin flat roof (y=14.95)
    for (vx, vz) in ((-73.0, 114.0), (-51.0, 116.0)):
        g.box("z02", "mat_rust", vx, 15.45, vz, 0.72, 1.00, 0.72, tile=2.0)
        g.box("z02", "mat_rust", vx, 16.02, vz, 0.94, 0.14, 0.94, tile=2.0)


# --------------------------------------------------------------------------
# Z03 - ЦЕХ №1 (hero building at (40, 0, 4))
# --------------------------------------------------------------------------

def build_z03(sc: Scene):
    g = sc.g
    # T-017: the model floor slab (top at y=0) is skipped - the terrain
    # concrete floor rect covers it without coplanar overlap.
    sc.merge_model("z03", "bv3_cex1", (40.0, 0.0, 4.0), yaw=0.0,
                   skip_groups=("floor",),
                   surface="concrete", prefix="cex")
    # Roof colliders follow the real 3-bay gabled roof (eaves y=14 at
    # z=+-36 local, ridge y=21 at z=+-2, ridge monitors up to y=23.7) instead
    # of one flat slab at 21.9 that left the drone hovering up to 8 m above
    # the eaves (PO T-016 item 3).  Middle bay has two real 12x4 roof
    # openings at local x [-26,-14] and [24,36], local z [-2,2].
    cxa, cza = 40.0, 4.0            # CEX1 world placement
    bays = (-24.0, 0.0, 24.0)       # local bay ridge z
    hole_centers = (-20.0, 30.0)    # local x (world 20 / 70)
    hole_half = 6.0
    for bi, zc in enumerate(bays):
        zw = cza + zc
        # T-021: roof halves stay over the full bay length (the real 12x4
        # openings are only the ridge-monitor strip |dz|<=2); before this
        # both slopes were missing over the holes (12x24 hole).
        roof_segs = [(-60.0, 60.0)]
        if bi == 1:
            cap_segs = [(-60.0, -26.0), (-14.0, 24.0), (36.0, 60.0)]
        else:
            cap_segs = [(-60.0, 60.0)]
        for si, (la, lb) in enumerate(roof_segs):
            xa, xb = cxa + la, cxa + lb
            cx = (xa + xb) * 0.5
            hx = (xb - xa) * 0.5
            # two roof halves: 12 thin steps in z from ridge edge (|dz|=2,
            # y=21) down to the eave (|dz|=12, y=14).  T-017: 4 coarse steps
            # let horizontal boxes stick up to 1.5 m above/below the sloped
            # roof; 12 steps keep the box within ~0.4 m of the visible slope
            # (slab ry=0.16).
            nsteps = 12
            for side in (-1.0, 1.0):
                for k in range(nsteps):
                    d0 = 2.0 + k * 10.0 / nsteps
                    d1 = 2.0 + (k + 1) * 10.0 / nsteps
                    z0 = zw + side * d0
                    z1 = zw + side * d1
                    y0 = 21.0 - (d0 - 2.0) * 0.7
                    y1 = 21.0 - (d1 - 2.0) * 0.7
                    sc.collider("cex_roof_%d_%d_%s_%d" % (
                        bi, si, "s" if side > 0 else "n", k),
                        cx, (y0 + y1) * 0.5, (z0 + z1) * 0.5,
                        hx, abs(y1 - y0) * 0.5 + 0.05,
                        abs(z1 - z0) * 0.5, surface="concrete", prio=2)
        # ridge monitor cap (glazed sides are thin and kept visual); on the
        # middle bay it is missing over the two 12x4 openings
        for si, (la, lb) in enumerate(cap_segs):
            xa, xb = cxa + la, cxa + lb
            cx = (xa + xb) * 0.5
            hx = (xb - xa) * 0.5
            sc.collider("cex_mon_cap_%d_%d" % (bi, si),
                        cx, 23.59, zw, hx + 0.1, 0.11, 2.25,
                        surface="metal", prio=2)
        # stepped gable-end infill above y=14 at local x = -60 / +60
        for xg in (-20.0, 100.0):
            for k, (dz, top) in enumerate(((-9.0, 16.8), (0.0, 21.3),
                                           (9.0, 16.8))):
                sc.collider("cex_gable_%d_%d_%d" % (
                    bi, 0 if xg < 40.0 else 1, k),
                    xg, (14.0 + top) * 0.5, zw + dz, 0.3,
                    (top - 14.0) * 0.5, 1.8, surface="concrete", prio=2)
    # T-017: mezzanine/gallery stair colliders follow each flight as thin
    # stepped boxes instead of one 10 m solid box per flight (which was an
    # invisible wall in the open air beside the steps).
    def _stair_boxes(prefix, lx, z0, z1, y0, y1, width_half=0.7,
                     seg=0.5, margin=0.05):
        length = abs(z1 - z0)
        n = max(2, int(math.ceil(length / seg)))
        for k in range(n):
            za = z0 + (z1 - z0) * k / n
            zb = z0 + (z1 - z0) * (k + 1) / n
            ya = y0 + (y1 - y0) * k / n
            yb = y0 + (y1 - y0) * (k + 1) / n
            sc.collider("%s_%02d" % (prefix, k),
                        cxa + lx, (ya + yb) * 0.5, cza + (za + zb) * 0.5,
                        width_half, abs(yb - ya) * 0.5 + margin,
                        abs(zb - za) * 0.5, surface="metal", prio=3)
    # mezzanine flights (local z -28 y=7 -> -18 y=0)
    _stair_boxes("cex_stair_a", -36.0, -28.0, -18.0, 7.0, 0.0)
    _stair_boxes("cex_stair_b", 24.0, -28.0, -18.0, 7.0, 0.0)
    # south gallery flight (local z 24 y=0 -> 33.25 y=4)
    _stair_boxes("cex_gstair", 48.0, 24.0, 33.25, 0.0, 4.0)
    # crane trolleys + hook blocks and mezzanine/gallery railings (visible
    # obstacles inside the hall that had no collision; T-016 world audit)
    for ci, (lbx, ltz, hook_y) in enumerate(((-28.0, 3.0, 6.4),
                                             (24.0, -4.0, 7.0))):
        bx, tz = cxa + lbx, cza + ltz
        sc.collider("cex_crane_trolley_%d" % ci, bx, 11.25, tz,
                    0.95, 0.42, 1.25, surface="metal", prio=3)
        sc.collider("cex_crane_hook_%d" % ci, bx, hook_y + 0.4, tz,
                    0.48, 0.42, 0.38, surface="metal", prio=3)
    sc.collider("cex_mezz_rail", cxa, 7.65, cza - 28.0,
                59.4, 0.52, 0.12, surface="metal", prio=3)
    sc.collider("cex_gallery_rail", cxa, 4.5, cza + 33.2,
                59.4, 0.52, 0.12, surface="metal", prio=3)
    # T-019: exactly one hero «ЦЕХ №1» strip per facade (bv3_sign_cex1_hero,
    # Russo One, 1024x256) on the outer wall faces (40.25 / -32.25 / 100.25 /
    # -20.25) centred between columns, above the window band; all duplicate
    # atlas cell-0 plates and the old 8x4 m stretched cell are gone.  Interior
    # signs come from the rebuilt CEX model (one per place).
    hero_sign_at(sc, 46.0, 12.4, 40.315, 10.0, 2.6, "+z")
    hero_sign_at(sc, 46.0, 12.4, -32.315, 10.0, 2.6, "-z")
    hero_sign_at(sc, 100.315, 12.4, 4.0, 10.0, 2.6, "+x")
    hero_sign_at(sc, -20.315, 12.4, 4.0, 10.0, 2.6, "-x")
    # exterior warning plates (clear of gates and the y 8.2..10.8 glazing)
    sign_at(sc, 24, 16.0, 3.6, 40.315, 2.4, 1.2, "+z")           # ОПАСНАЯ ЗОНА
    sign_at(sc, 7, 66.0, 3.6, 40.315, 2.4, 1.2, "+z")            # ПОСТОРОННИМ
    sign_at(sc, 8, 28.0, 3.4, -32.315, 2.2, 1.1, "-z")           # НЕ ВЛЕЗАЙ
    sign_at(sc, 26, 82.0, 3.4, -32.315, 2.0, 1.0, "-z")          # НЕ КУРИТЬ
    sign_at(sc, 8, 100.315, 3.4, 30.0, 2.2, 1.1, "+x")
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

    # ------------------------------------------------------------------
    # T-022: CEX No.1 interior fill (research 19/20, 7 programmatic zones)
    # Coordinates are world-space: local = world - (40, 4); bay 1 z -32..-8
    # (open floor south of the mezzanine rooms z -24..-8), bay 2 z -8..16
    # (central flight corridor z 0..7 kept free, roof openings at x 14..26
    # and 64..76, z 2..6 kept clear), bay 3 z 16..40.
    # ------------------------------------------------------------------
    # A. Machine park (bay 1, 2 rows; lathes/mill shifted clear of the
    # x=4 mezzanine stair so its landing aisle stays open; 1-2 tight box
    # colliders per machine come from the asset.json of each hero model)
    for (aid, mx, mz, ryaw, prefix) in (
            ("bv3_lathe_1k62", -2.5, -19.0, 0.0, "z03_lathe1"),
            ("bv3_mill_6r82", 10.0, -19.2, 0.0, "z03_mill"),
            ("bv3_lathe_16k20", 15.6, -19.0, 0.0, "z03_lathe2"),
            ("bv3_drill_2n135", 11.2, -12.4, 0.0, "z03_drill"),
            ("bv3_grinder_3b722", 21.0, -12.6, 0.0, "z03_grinder"),
            ("bv3_lathe_16k20f3", 54.0, -18.0, 0.0, "z03_cnc")):
        sc.merge_model("z03", aid, (mx, 0.0, mz), yaw=ryaw,
                       surface="metal", prefix=prefix)
    # B. Robot cell (bay 3): press KD2120 + MP-9S manipulator + control post
    sc.merge_model("z03", "bv3_press_kd2120", (68.0, 0.0, 25.0), yaw=0.0,
                   scale=1.7, surface="metal", prefix="z03_press")
    sc.merge_model("z03", "bv3_robot_mp9s", (70.2, 0.0, 26.2), yaw=115.0,
                   scale=1.8, surface="metal", prefix="z03_robot")
    g.box("z03", "mat_metal_dark", 71.4, 0.52, 26.9, 0.42, 1.04, 0.30)
    g.box("z03", "mat_paint_yellow", 71.4, 1.10, 26.9, 0.48, 0.10, 0.36)
    g.box("z03", "mat_metal", 71.4, 0.92, 27.06, 0.30, 0.16, 0.02)
    # B. Assembly section (bay 2 south half, clear of corridor z 0..7)
    g.box("z03", "mat_metal", 38.0, 0.355, 11.3, 8.0, 0.71, 2.9)
    g.box("z03", "mat_paint_green", 38.0, 0.78, 11.3, 8.1, 0.14, 3.0)
    g.box("z03", "mat_wood_dark", 38.0, 0.90, 11.3, 7.9, 0.10, 2.8)
    for cx in (35.0, 37.5, 40.0, 42.0):
        g.box("z03", "mat_metal_dark", cx, 1.02, 11.9, 0.28, 0.16, 0.22)
    g.box("z03", "mat_metal", 36.8, 1.02, 10.5, 1.8, 0.12, 0.12)
    g.box("z03", "mat_metal", 39.6, 1.02, 12.0, 1.8, 0.12, 0.12)
    sc.collider("z03_jig", 38.0, 0.475, 11.3, 4.05, 0.475, 1.5,
                surface="metal", prio=1)
    # steel sheet and beam stacks east of the jig (low, no colliders)
    for sx_ in (47.6, 49.4):
        g.box("z03", "mat_wood_dark", sx_, 0.05, 11.4, 0.12, 0.10, 1.3)
    for k in range(4):
        g.box("z03", "mat_metal", 48.5, 0.125 + k * 0.05, 11.4,
              2.4, 0.05, 1.25)
    g.box("z03", "mat_metal_dark", 51.0, 0.08, 12.75, 2.8, 0.16, 0.16)
    g.box("z03", "mat_metal_dark", 51.0, 0.08, 13.25, 2.8, 0.16, 0.16)
    g.box("z03", "mat_metal_dark", 51.0, 0.24, 13.0, 2.8, 0.16, 0.16)
    # welding post + oxygen rack + separate propane cylinders (bay 2)
    sc.merge_model("z03", "bv3_welding_post", (26.5, 0.0, 11.4), yaw=0.0,
                   surface="metal", prefix="z03_weld")
    sc.merge_model("z03", "bv3_gas_cylinders", (23.4, 0.0, 12.6),
                   yaw=0.0, surface="metal", prefix="z03_oxyrack")
    for (px_, pz_) in ((21.6, 12.1), (21.9, 12.9)):
        g.cyl("z03", "mat_rust", px_, pz_, 0.0, 0.96, 0.15, 0.15,
              sides=8, caps=True, tile=1.0)
        g.box("z03", "mat_metal_dark", px_, 1.01, pz_, 0.08, 0.10, 0.08)
    # overhead monorail crane beam (hung from trusses x=28/40/52) + telfer
    for (yy_, sy_, sz_) in ((8.24, 0.06, 0.30), (8.10, 0.26, 0.08),
                            (7.96, 0.06, 0.24)):
        g.box("z03", "mat_paint_yellow", 40.0, yy_, 8.3, 24.4, sy_, sz_)
    for hx in (28.0, 40.0, 52.0):
        g.box("z03", "mat_metal_dark", hx, 10.80, 8.3, 0.07, 4.96, 0.07)
    sc.merge_model("z03", "bv3_telfer", (39.4, 8.05, 8.3), yaw=0.0,
                   surface="metal", prefix="z03_telfer")
    # C. Storage racks (bay 1 NE, bay 3 SE, R2, mezzanine)
    rack_pos = (
        # T-022 review: racks grouped into tall dense warehouse rows (scale 1.5)
        ("z03_rack_a", 73.10, 0.0, -21.0, 0.0, 1.50),
        ("z03_rack_b", 76.72, 0.0, -21.0, 0.0, 1.50),
        ("z03_rack_c", 80.34, 0.0, -21.0, 0.0, 1.50),
        ("z03_rack_d", 83.96, 0.0, -21.0, 0.0, 1.50),
        ("z03_rack_f", 73.00, 0.0, 33.6, 0.0, 1.50),
        ("z03_rack_h", 21.0, 0.0, -30.9, 0.0, 1.50),
        ("z03_rack_j", 10.0, 7.0, -30.8, 0.0, 1.50),
        ("z03_rack_k", 57.5, 7.0, -30.8, 0.0, 1.50),
    )
    for (rid, rx, ry, rz, ryaw, rscale) in rack_pos:
        sc.custom_prop(rid, "bv3_rack", (rx, ry, rz), yaw=ryaw,
                       scale=rscale, surface="metal", prio=2)
    # E. Low debris under the two collapsed roof openings (no colliders,
    # height < 0.8 m) + main heap placed in the T-022 review block below
    sc.merge_model("z03", "bv3_rubble_heap", (17.5, 0.0, 3.0),
                   yaw=0.0, scale=0.62, colliders=False)
    sc.merge_model("z03", "bv3_rubble_heap", (73.0, 0.0, 4.8),
                   yaw=0.0, scale=0.55, colliders=False)
    # D. Repair rooms under the mezzanine (R1/R2/R3) + open repair bay
    sc.merge_model("z03", "bv3_techpanel", (58.0, 0.0, -31.15), yaw=0.0,
                   surface="metal", prefix="z03_techpanel")
    # G. operator cabin on the south gallery (y=4, against south wall)
    sc.merge_model("z03", "bv3_operator_cabin", (10.0, 4.0, 39.02),
                   yaw=0.0, surface="metal", prefix="z03_cabin")
    # workbenches (wooden top + trestles + lower shelf)
    benches = ((12.0, -10.2), (35.5, -13.0), (47.0, -11.0),
               (-15.8, -30.9), (-9.5, 24.8),
               # T-022 review: extra workbenches across all three bays
               (-6.5, -12.8), (7.0, -12.8), (27.0, -12.8),
               (40.5, -12.5), (55.0, -12.2), (71.0, -12.8),
               (81.0, -12.5), (23.5, 20.0), (43.0, 24.5),
               (60.0, 26.0), (83.0, 22.0))
    for (wx, wz) in benches:
        g.box("z03", "mat_wood_dark", wx, 0.82, wz, 1.8, 0.08, 0.68,
              tile=1.0)
        for ex in (-0.82, 0.82):
            g.box("z03", "mat_metal_dark", wx + ex, 0.39, wz,
                  0.08, 0.78, 0.60)
        g.box("z03", "mat_wood_dark", wx, 0.22, wz, 1.54, 0.05, 0.48,
              tile=1.0)
    # bench vises on selected workbenches
    for (vx, vz) in ((12.55, -10.2), (-15.25, -30.9),
                     (7.55, -12.8), (27.55, -12.8),
                     (60.55, 26.0), (-5.95, -12.8)):
        g.box("z03", "mat_metal_dark", vx, 0.93, vz, 0.26, 0.14, 0.18)
        g.box("z03", "mat_metal", vx - 0.06, 0.99, vz, 0.10, 0.10, 0.22)
        g.box("z03", "mat_metal", vx + 0.08, 0.99, vz, 0.04, 0.08, 0.18)
    # compressor in the open repair bay
    g.box("z03", "mat_paint_green", -14.8, 0.32, 24.4, 0.80, 0.42, 0.50)
    g.cyl_x("z03", "mat_metal", -14.8, 0.30, 24.72, 0.80, 0.20, sides=8,
            caps=True, tile=1.0)
    g.box("z03", "mat_metal_dark", -14.8, 0.72, 24.4, 0.45, 0.36, 0.36)
    # R3 locker row (5 cabinets), bench, shower cabin
    for i in range(5):
        g.box("z03", "mat_paint_green", 67.0 + i * 0.52, 0.90, -31.50,
              0.48, 1.80, 0.35)
    g.box("z03", "mat_wood_dark", 75.0, 0.45, -30.8, 1.5, 0.06, 0.42,
          tile=1.0)
    for bx in (74.3, 75.7):
        g.box("z03", "mat_metal_dark", bx, 0.21, -30.8, 0.07, 0.42, 0.36)
    sx_, sz_ = 96.0, -30.8
    g.box("z03", "mat_concrete_dark", sx_, 0.04, sz_, 0.90, 0.08, 0.90)
    g.box("z03", "mat_metal_light", sx_, 1.09, sz_ - 0.44, 0.90, 2.10, 0.04)
    g.box("z03", "mat_metal_light", sx_ - 0.44, 1.09, sz_, 0.04, 2.10, 0.90)
    g.box("z03", "mat_metal_light", sx_ + 0.44, 1.09, sz_, 0.04, 2.10, 0.90)
    g.box("z03", "mat_metal_dark", sx_, 2.16, sz_, 0.96, 0.06, 0.96)
    g.box("z03", "mat_metal_dark", sx_, 0.45, sz_ + 0.45, 0.84, 0.66, 0.03)
    g.box("z03", "mat_glass_dark", sx_, 1.39, sz_ + 0.45, 0.84, 1.14, 0.03)
    # small cold lamps inside R2 (above tech panel) and R3 (lockers/shower)
    for (lx, ly, lz, hw, hl) in ((58.0, 2.42, -31.60, 0.90, 0.85),
                                 (73.0, 2.42, -31.60, 0.90, 0.85),
                                 (96.0, 2.95, -31.60, 0.90, 0.85)):
        g.box("z03", "mat_metal_dark", lx, ly + 0.07, lz, 0.96, 0.12, 0.12)
        g.box("z03", "mat_cold_lamp", lx, ly, lz + 0.03, 0.80, 0.05, 0.08)
        g.halo("mat_glow_cold", lx, ly - 0.02, lz + 0.42, hw, hl)
    # F. mezzanine CNC operator post (y=7, north wall side)
    g.box("z03", "mat_wood_dark", 67.5, 7.74, -30.8, 1.9, 0.06, 0.7,
          tile=1.0)
    for dx in (66.7, 68.3):
        g.box("z03", "mat_metal_dark", dx, 7.36, -30.8, 0.06, 0.72, 0.6)
    g.box("z03", "mat_metal", 67.5, 7.16, -30.8, 1.7, 0.04, 0.5)
    g.box("z03", "mat_metal_dark", 66.8, 7.96, -30.62, 0.5, 0.30, 0.40)
    g.box("z03", "mat_paint_green", 69.9, 7.50, -30.5, 0.62, 1.0, 0.50)
    g.box("z03", "mat_metal_dark", 69.9, 7.72, -30.23, 0.50, 0.36, 0.04)
    g.box("z03", "mat_glass_dark", 69.9, 7.74, -30.20, 0.42, 0.26, 0.02)
    g.box("z03", "mat_metal", 69.9, 7.36, -30.21, 0.46, 0.08, 0.10)
    # G. Small decor: pallet stack + crate, barrel, tyre (kept to 5 PROP
    # entries so V-25 estimated draw calls stay under 250)
    sc.cc0_prop("z03_pal_0", "g3d_pallet", (43.6, 0.0, 12.6), yaw=8.0,
                colliders=False)
    sc.cc0_prop("z03_pal_1", "g3d_pallet", (43.6, 0.14, 12.6), yaw=13.0,
                colliders=False)
    sc.cc0_prop("z03_cratef_0", "ph_wooden_crate", (43.6, 0.29, 12.6),
                yaw=-7.0, scale=1.35, colliders=False)
    sc.cc0_prop("z03_barrelf_0", "ph_barrel", (74.6, 0.0, -22.4),
                yaw=12.0, colliders=False)
    sc.cc0_prop("z03_tyre_0", "ph_old_tyre", (-4.4, 0.0, 22.4),
                yaw=20.0, colliders=False)
    # ==================================================================
    # T-022 review pass: dense workshop fill (bays 1-3, rooms, mezzanine,
    # gallery). Uses existing hero models/materials only.
    # ==================================================================
    for (aid, mx, mz, yaw, scale, mmap, prefix) in (
        ("bv3_lathe_16k20f3", 44.5, -19.2, 0.0, 1.0, {"mat_paint_green": "mat_corr_teal_faded"}, "z03_cnc2"),
        ("bv3_lathe_16k20", 30.0, -4.8, 0.0, 1.0, {"mat_paint_blue": "mat_paint_green"}, "z03_lathe4"),
        ("bv3_lathe_1k62", 47.5, -4.8, 0.0, 1.0, {"mat_paint_green": "mat_paint_blue"}, "z03_lathe6"),
        ("bv3_drill_2n135", -2.0, 18.5, 0.0, 1.0, {"mat_paint_green": "mat_rust"}, "z03_drill2"),
    ):
        sc.merge_model("z03", aid, (mx, 0.0, mz), yaw=yaw, scale=scale,
                       mat_map=mmap, surface="metal", prefix=prefix)
    # extra welding post in bay 3 (existing one in bay 2)
    sc.merge_model("z03", "bv3_welding_post", (84.0, 0.0, 14.0), yaw=90.0,
                   mat_map={"mat_paint_green": "mat_paint_blue"},
                   surface="metal", prefix="z03_weld3")
    # extra steel racks (merged, no extra PROP entries)
    extra_racks = (
        ("z03_rack_m", 87.58, 0.0, -21.0, 0.0, 1.50),
        ("z03_rack_n", 76.62, 0.0, 33.6, 0.0, 1.50),
        ("z03_rack_p", 80.24, 0.0, 33.6, 0.0, 1.50),
        ("z03_rack_q", 83.86, 0.0, 33.6, 0.0, 1.50),
    )
    for (rid, rx, ry, rz, ryaw, rscale) in extra_racks:
        sc.merge_model("z03", "bv3_rack", (rx, ry, rz), yaw=ryaw,
                       scale=rscale, surface="metal", prefix=rid, prio=2)

    _RACK_TOPS = (0.235, 0.915, 1.575, 2.215)
    _CRATE_MATS = ("mat_wood_grey", "mat_rust_light", "mat_corr_rust",
                   "mat_paint_blue", "mat_paint_green", "mat_wood_dark",
                   "mat_corr_teal_faded")

    def _rack_xy(rx, rz, ryaw, lx, lz):
        if abs(ryaw) > 45.0:
            return rx + lz, rz - lx
        return rx + lx, rz + lz

    def _fill_rack(rx, ry, rz, ryaw, style, rscale=1.0):
        for si, ty0 in enumerate(_RACK_TOPS):
            if (si + style) % 4 == 3:
                continue
            ty = ty0 * rscale
            mode = (si + style) % 4
            if mode == 0:
                for k, lx0 in enumerate((-0.55, 0.55)):
                    if (k == 1 and (style + si) % 3 != 0) or (style + si + k) % 5 == 3:
                        continue
                    lx = lx0 * rscale
                    wx, wz = _rack_xy(rx, rz, ryaw, lx, 0.0)
                    cw = (0.74 + 0.06 * ((style + k) % 2)) * rscale
                    ch = (0.24 if si == 3 else 0.42 + 0.05 * ((style + si + k) % 2)) * rscale
                    g.box("z03", _CRATE_MATS[(style + si + k) % len(_CRATE_MATS)],
                          wx, ry + ty + ch * 0.5, wz, cw, ch, 0.56 * rscale, tile=1.0)
            elif mode == 1:
                wx, wz = _rack_xy(rx, rz, ryaw, 0.0, 0.0)
                ch = (0.26 if si == 3 else 0.44 + 0.05 * (style % 2)) * rscale
                g.box("z03", _CRATE_MATS[style % len(_CRATE_MATS)],
                      wx, ry + ty + ch * 0.5, wz, 1.55 * rscale, ch, 0.56 * rscale, tile=1.0)
            elif mode == 2:
                for k, lz0 in enumerate((-0.19, 0.0, 0.19)):
                    lz = lz0 * rscale
                    wx, wz = _rack_xy(rx, rz, ryaw, 0.0, lz)
                    if abs(ryaw) > 45.0:
                        g.cyl_z("z03", "mat_metal_dark", wx, ry + ty + 0.10 * rscale, wz, 1.8 * rscale, 0.09 * rscale, sides=6, caps=True, tile=1.0)
                    else:
                        g.cyl_x("z03", "mat_metal_dark", wx, ry + ty + 0.10 * rscale, wz, 1.8 * rscale, 0.09 * rscale, sides=6, caps=True, tile=1.0)
            else:
                lx = (0.15 if style % 2 else -0.15) * rscale
                wx, wz = _rack_xy(rx, rz, ryaw, lx, 0.0)
                ch = (0.24 if si == 3 else 0.38 + 0.05 * (style % 2)) * rscale
                g.box("z03", _CRATE_MATS[(style + 1) % len(_CRATE_MATS)],
                      wx, ry + ty + ch * 0.5, wz, 0.90 * rscale, ch, 0.54 * rscale, tile=1.0)

    for i, (rid, rx, ry, rz, ryaw, rscale) in enumerate(rack_pos + extra_racks):
        _fill_rack(rx, ry, rz, ryaw, i % 4, rscale)

    _stack_seq = [0]

    def _stack_collider(cx, cz, base, hx, hz, h, surf="wood"):
        _stack_seq[0] += 1
        sc.collider("z03_stack_%03d" % _stack_seq[0],
                    cx, base + h * 0.5, cz, hx, h * 0.5, hz,
                    surface=surf, prio=1)

    def _pallet(cx, cz, base=0.0, sx=1.90, sz=1.90):
        g.box("z03", "mat_wood_grey", cx, base + 0.08, cz, sx, 0.16, sz, tile=1.0)

    def _pallet_crates(cx, cz, base=0.0, kind=0, collider=True):
        """Tall palletised load (1.9 x 1.9 m base, 1.9-2.8 m high)."""
        _pallet(cx, cz, base)
        y0 = base + 0.16
        mi = int(round(cx * 3.0 + cz * 5.0)) % len(_CRATE_MATS)
        if kind == 0:
            for k, ox in enumerate((-0.47, 0.47)):
                mk = _CRATE_MATS[(mi + k) % len(_CRATE_MATS)]
                g.box("z03", mk, cx + ox, y0 + 0.85, cz, 0.88, 1.70, 1.62, tile=1.0)
            if collider:
                _stack_collider(cx, cz, base, 0.94, 0.94, 1.86)
        elif kind == 1:
            mk0 = _CRATE_MATS[mi]
            mk1 = _CRATE_MATS[(mi + 2) % len(_CRATE_MATS)]
            g.box("z03", mk0, cx, y0 + 0.825, cz, 1.62, 1.65, 1.62, tile=1.0)
            g.box("z03", mk1, cx - 0.10, y0 + 2.025, cz + 0.12,
                  0.96, 0.75, 1.02, tile=1.0)
            if collider:
                _stack_collider(cx, cz, base, 0.94, 0.94, 2.56)
        elif kind == 2:
            for ox, mk in ((-0.47, "mat_wood_grey"), (0.47, "mat_corr_rust")):
                g.box("z03", mk, cx + ox, y0 + 0.75, cz, 0.88, 1.50, 1.62, tile=1.0)
            g.box("z03", "mat_paint_blue", cx, y0 + 1.925, cz,
                  1.36, 0.85, 1.32, tile=1.0)
            if collider:
                _stack_collider(cx, cz, base, 0.94, 0.94, 2.51)
        else:
            specs = ((1.45, 1.10, "mat_wood_grey"),
                     (1.38, 1.10, "mat_rust_light"),
                     (1.25, 0.90, "mat_paint_green"))
            yy = y0
            for k, (sx, sy, mk) in enumerate(specs):
                g.box("z03", mk, cx + (0.05 if k == 1 else 0.0),
                      yy + sy * 0.5, cz, sx, sy, sx - 0.06, tile=1.0)
                yy += sy
            if collider:
                _stack_collider(cx, cz, base, 0.79, 0.75, yy - base)

    def _bulk_stack(cx, cz, sx=4.6, sz=2.0, h=2.0, base=0.0,
                    mats=("mat_wood_grey", "mat_rust_light")):
        """Large low-cost staging/storage block (4.6 x 2.0 x 2.0 m)."""
        g.box("z03", "mat_wood_dark", cx, base + 0.08, cz,
              sx + 0.10, 0.16, sz + 0.10, tile=1.0)
        y = base + 0.16
        h1, h2 = h * 0.56, h * 0.44
        g.box("z03", mats[0], cx, y + h1 * 0.5, cz, sx, h1, sz, tile=1.0)
        g.box("z03", mats[1], cx + 0.06, y + h1 + h2 * 0.5, cz - 0.05,
              sx * 0.92, h2, sz * 0.92, tile=1.0)
        g.box("z03", "mat_metal_dark", cx - sx * 0.25, y + h1 + 0.02,
              cz + sz * 0.5 + 0.01, 0.10, h2 * 0.85, 0.04, tile=1.0)
        _stack_seq[0] += 1
        sc.collider("z03_stack_%03d" % _stack_seq[0],
                    cx, base + h * 0.5, cz, sx * 0.5, h * 0.5, sz * 0.5,
                    surface="wood", prio=1)

    _tarp_seq = [0]

    def _tarp_stack(cx, cz, w=3.2, d=2.0, h=1.7, base=0.0, rot90=False):
        """Tarp-covered parts stack: wooden pallet + two canvas volumes."""
        if rot90:
            w, d = d, w
        g.box("z03", "mat_wood_dark", cx, base + 0.08, cz,
              w * 0.95, 0.16, d * 0.95, tile=1.0)
        rem = h - 0.16
        h1, h2 = rem * 0.68, rem * 0.32
        g.box("z03", "mat_canvas", cx, base + 0.16 + h1 * 0.5, cz,
              w, h1, d, tile=1.5)
        g.box("z03", "mat_canvas", cx + 0.04, base + 0.16 + h1 + h2 * 0.5,
              cz - 0.03, w * 0.78, h2, d * 0.78, tile=1.5)
        g.box("z03", "mat_metal_dark", cx, base + 0.16 + h1 + h2 * 0.5,
              cz, 0.07, h2 + 0.10, d * 0.80, tile=1.0)
        _tarp_seq[0] += 1
        sc.collider("z03_tarp_%02d" % _tarp_seq[0],
                    cx, base + h * 0.5, cz, w * 0.5, h * 0.5, d * 0.5,
                    surface="wood", prio=1)

    def _crate_tower(cx, cz, layers=2, base=0.0, mat="mat_wood_grey"):
        for ly in range(layers):
            g.box("z03", mat if ly % 2 == 0 else "mat_rust_light",
                  cx, base + 0.375 + ly * 0.75, cz,
                  0.95, 0.75, 0.90, tile=1.0)

    def _sheet_stack(cx, cz, sx=2.8, sz=1.15, layers=4, mat="mat_metal", yaw90=False):
        if yaw90:
            for off in (-0.30 * sx, 0.30 * sx):
                g.box("z03", "mat_wood_dark", cx, 0.065, cz + off, sz + 0.05, 0.13, 0.14, tile=1.0)
            for k in range(layers):
                g.box("z03", mat, cx, 0.155 + k * 0.056, cz, sz, 0.052, sx, tile=1.0)
        else:
            for off in (-0.30 * sx, 0.30 * sx):
                g.box("z03", "mat_wood_dark", cx + off, 0.065, cz, 0.14, 0.13, sz + 0.05, tile=1.0)
            for k in range(layers):
                g.box("z03", mat, cx, 0.155 + k * 0.056, cz, sx, 0.052, sz, tile=1.0)

    def _beam_stack(cx, cz, length=3.0, yaw90=False):
        if yaw90:
            for off in (-0.30 * length, 0.30 * length):
                g.box("z03", "mat_wood_dark", cx, 0.05, cz + off, 0.90, 0.10, 0.14, tile=1.0)
            for dy, ox in ((0.18, -0.22), (0.18, 0.22), (0.34, 0.0), (0.50, 0.0)):
                g.box("z03", "mat_metal_dark", cx + ox, dy, cz, 0.16, 0.16, length, tile=1.0)
        else:
            for off in (-0.30 * length, 0.30 * length):
                g.box("z03", "mat_wood_dark", cx + off, 0.05, cz, 0.14, 0.10, 0.90, tile=1.0)
            for dy, oz in ((0.18, -0.22), (0.18, 0.22), (0.34, 0.0), (0.50, 0.0)):
                g.box("z03", "mat_metal_dark", cx, dy, cz + oz, length, 0.16, 0.16, tile=1.0)

    def _pipe_stack(cx, cz, length=2.8, radius=0.09, base=0.0, mat="mat_metal_dark", yaw90=False):
        if yaw90:
            for off in (-0.30 * length, 0.30 * length):
                g.box("z03", "mat_wood_dark", cx, base + 0.05, cz + off, 0.66, 0.10, 0.16, tile=1.0)
        else:
            for off in (-0.30 * length, 0.30 * length):
                g.box("z03", "mat_wood_dark", cx + off, base + 0.05, cz, 0.16, 0.10, 0.66, tile=1.0)
        for off, y in ((-0.11, radius), (0.11, radius), (0.0, radius * 2.9)):
            if yaw90:
                g.cyl_z("z03", mat, cx + off, base + 0.10 + y, cz, length, radius, sides=6, caps=True, tile=1.0)
            else:
                g.cyl_x("z03", mat, cx, base + 0.10 + y, cz + off, length, radius, sides=6, caps=True, tile=1.0)

    def _barrel(cx, cz, base=0.0, mat="mat_rust"):
        g.cyl("z03", mat, cx, cz, base + 0.02, base + 0.84, 0.24, 0.24, sides=8, caps=True, tile=1.0)

    def _spool(cx, cz, base=0.0, yaw90=False, size=0.50):
        L = 0.30
        for sgn in (-1.0, 1.0):
            if yaw90:
                g.cyl_z("z03", "mat_wood_dark", cx, base + size, cz + sgn * (L * 0.5), 0.10, size, sides=6, caps=True, tile=1.0)
            else:
                g.cyl_x("z03", "mat_wood_dark", cx + sgn * (L * 0.5), base + size, cz, 0.10, size, sides=6, caps=True, tile=1.0)
        if yaw90:
            g.cyl_z("z03", "mat_metal_dark", cx, base + size, cz, L, size * 0.45, sides=6, caps=True, tile=1.0)
        else:
            g.cyl_x("z03", "mat_metal_dark", cx, base + size, cz, L, size * 0.45, sides=6, caps=True, tile=1.0)

    def _cart(cx, cz, base=0.0):
        g.box("z03", "mat_metal_dark", cx, base + 0.30, cz, 0.96, 0.50, 0.50, tile=1.0)
        g.box("z03", "mat_paint_green", cx, base + 0.58, cz, 0.88, 0.06, 0.46, tile=1.0)
        g.box("z03", "mat_wood_dark", cx - 0.16, base + 0.72, cz, 0.42, 0.22, 0.30, tile=1.0)

    def _cabinet(cx, cz, base=0.0, w=1.05, h=1.42, d=0.55, mat="mat_paint_green", facing="+z"):
        if facing in ("+z", "-z"):
            sx, sz = w, d
        else:
            sx, sz = d, w
        g.box("z03", mat, cx, base + h * 0.5, cz, sx, h, sz, tile=1.0)

    def _compressor(cx, cz, base=0.0):
        g.box("z03", "mat_paint_green", cx, base + 0.32, cz, 0.80, 0.42, 0.50, tile=1.0)
        g.cyl_x("z03", "mat_metal", cx, base + 0.30, cz + 0.32, 0.80, 0.20, sides=8, caps=True, tile=1.0)
        g.box("z03", "mat_metal_dark", cx, base + 0.72, cz, 0.45, 0.36, 0.36, tile=1.0)

    def _tube_lamp(cx, cy, cz, length=1.3, halo_w=1.2, halo_h=0.95):
        g.box("z03", "mat_metal_dark", cx, cy + 0.08, cz, length, 0.10, 0.16, tile=1.0)
        g.box("z03", "mat_cold_lamp", cx, cy, cz, length - 0.16, 0.05, 0.10, tile=1.0)
        g.halo("mat_glow_cold", cx, cy - 0.03, cz + 0.18, halo_w, halo_h)

    def _extinguisher(cx, cz, base=0.0):
        g.cyl("z03", "mat_paint_red", cx, cz, base + 0.04, base + 0.50, 0.09, 0.09, sides=8, caps=True, tile=1.0)
        g.box("z03", "mat_metal_dark", cx, base + 0.55, cz, 0.07, 0.07, 0.07, tile=1.0)

    # ---- floor storage and material staging ----
    # Large low-cost staging/storage blocks cover much more floor than
    # individual pallets while keeping the triangle count near the base level.
    for (bx, bz, bsx, bsz, bh, bm) in (
        (-15.5, -10.8, 4.8, 2.2, 2.1, ("mat_wood_grey", "mat_rust_light")),
        (10.0, -22.0, 5.2, 1.9, 2.3, ("mat_wood_grey", "mat_paint_blue")),
        (40.0, -22.2, 4.4, 2.0, 2.2, ("mat_rust_light", "mat_wood_grey")),
        (95.0, -15.5, 4.0, 6.0, 1.9, ("mat_metal_light", "mat_corr_rust")),
        (-12.0, -5.9, 4.0, 1.8, 2.0, ("mat_wood_grey", "mat_corr_rust")),
        (20.0, -5.8, 4.6, 1.8, 2.0, ("mat_rust_light", "mat_wood_grey")),
        (38.0, -5.8, 4.0, 1.8, 2.0, ("mat_wood_grey", "mat_paint_blue")),
        (94.0, -5.0, 3.8, 1.8, 2.0, ("mat_paint_green", "mat_wood_grey")),
        (-4.0, 14.0, 5.0, 2.0, 2.1, ("mat_wood_grey", "mat_rust_light")),
        (26.0, 14.2, 4.0, 1.8, 1.9, ("mat_corr_rust", "mat_wood_grey")),
        (44.0, 14.4, 4.0, 1.8, 2.0, ("mat_wood_grey", "mat_rust_light")),
        (70.0, 13.8, 5.2, 1.8, 2.0, ("mat_paint_blue", "mat_wood_grey")),
        (6.0, 34.0, 4.6, 1.8, 2.2, ("mat_wood_grey", "mat_rust_light")),
        (24.0, 23.0, 4.5, 2.0, 2.0, ("mat_rust_light", "mat_paint_green")),
        (46.0, 27.5, 5.0, 2.0, 2.1, ("mat_wood_grey", "mat_corr_rust")),
        (77.0, 29.0, 5.0, 1.8, 1.9, ("mat_metal_light", "mat_rust_light")),
        (93.0, 22.0, 4.4, 1.9, 2.0, ("mat_wood_grey", "mat_rust_light")),
    ):
        _bulk_stack(bx, bz, bsx, bsz, bh, 0.0, bm)

    for (px, pz, pk) in (
        (17.0, -10.4, 0),
        (78.2, -18.0, 2),
        (-6.8, -6.2, 0), (-4.7, -6.2, 1),
        (10.4, -6.2, 2),
        (-14.6, 13.8, 0), (-12.5, 13.8, 1),
        (77.5, 19.0, 0), (79.6, 19.0, 1),
        (91.5, 26.5, 2),
    ):
        _pallet_crates(px, pz, 0.0, pk)
    _crate_tower(67.5, -22.5, 2, 0.0, "mat_wood_grey")
    _crate_tower(94.5, -21.0, 2, 0.0, "mat_wood_grey")
    _crate_tower(58.5, -5.0, 2, 0.0, "mat_wood_grey")
    _sheet_stack(-17.8, -15.2, 2.8, 1.15, 4, "mat_metal")
    _sheet_stack(33.5, 35.6, 2.8, 1.10, 4, "mat_metal")
    _beam_stack(84.5, -12.0, 3.0)
    _beam_stack(38.0, 36.1, 2.8)
    _pipe_stack(68.0, -17.5, 2.8, 0.09, 0.0, "mat_metal_dark")
    _pipe_stack(94.5, 9.2, 3.0, 0.09, 0.0, "mat_rust", yaw90=True)
    _pipe_stack(-17.5, 21.0, 3.0, 0.09, 0.0, "mat_metal_dark", yaw90=True)

    # ---- large rubble / debris piles (colliders where visible) ----
    # main pile west of the gallery + bay 2 west + bay 3 south-east
    sc.merge_model("z03", "bv3_rubble_heap", (-15.0, 0.0, 31.5),
                   yaw=0.0, scale=2.0, surface="concrete", prefix="z03_rubble")
    sc.merge_model("z03", "bv3_rubble_heap", (-14.0, 0.0, -2.5),
                   yaw=110.0, scale=1.25, surface="concrete", prefix="z03_rubble_ww")
    sc.merge_model("z03", "bv3_rubble_heap", (96.0, 0.0, 35.4),
                   yaw=160.0, scale=1.25, surface="concrete", prefix="z03_rubble_se2")
    # low debris under the roof openings: the two existing low heaps plus
    # scattered brick/concrete chunks keep the flight path free
    # (no extra 192-tri heaps here; the openings stay below 0.8 m)
    for (bx, bz, sx, sy, sz, mk) in (
        (19.6, 3.0, 0.44, 0.22, 0.36, "mat_concrete_dark"),
        (22.2, 4.8, 0.38, 0.20, 0.32, "mat_brick_soot"),
        (67.8, 2.8, 0.42, 0.22, 0.34, "mat_concrete_dark"),
        (71.2, 5.2, 0.36, 0.20, 0.30, "mat_brick"),
    ):
        g.box("z03", mk, bx, sy * 0.5, bz, sx, sy, sz, tile=1.0)
    # scattered debris chunks around the main piles
    for (bx, bz, sx, sy, sz, mk) in (
        (-17.5, 29.8, 0.55, 0.34, 0.42, "mat_brick_soot"),
        (-12.5, 34.0, 0.48, 0.28, 0.40, "mat_concrete_dark"),
        (-11.2, 30.0, 0.62, 0.36, 0.46, "mat_brick"),
        (-13.0, 28.5, 0.38, 0.22, 0.34, "mat_concrete"),
        (96.2, -14.5, 0.52, 0.30, 0.40, "mat_brick"),
        (97.6, -11.3, 0.46, 0.26, 0.36, "mat_concrete_dark"),
        (95.0, -13.7, 0.40, 0.22, 0.33, "mat_brick_soot"),
        (-15.8, -0.8, 0.48, 0.26, 0.38, "mat_concrete_dark"),
        (-11.8, -3.3, 0.55, 0.30, 0.40, "mat_brick_soot"),
        (96.6, 34.0, 0.56, 0.30, 0.42, "mat_concrete"),
        (95.0, 36.6, 0.48, 0.28, 0.36, "mat_brick"),
        (15.8, 2.2, 0.34, 0.18, 0.30, "mat_concrete_dark"),
        (24.6, 4.9, 0.30, 0.18, 0.26, "mat_brick_soot"),
        (65.2, 3.1, 0.32, 0.18, 0.28, "mat_concrete_dark"),
        (74.8, 4.6, 0.30, 0.18, 0.26, "mat_brick_soot"),
    ):
        g.box("z03", mk, bx, sy * 0.5, bz, sx, sy, sz, tile=1.0)
    # thin rebar strips lying on piles (flat, no colliders)
    g.box("z03", "mat_rust", -18.0, 0.14, 30.2, 1.15, 0.035, 0.05, tile=1.0)
    g.box("z03", "mat_rust", -10.2, 0.12, 32.4, 0.95, 0.035, 0.05, tile=1.0)
    g.box("z03", "mat_rust", 96.3, 0.15, -14.0, 0.90, 0.035, 0.05, tile=1.0)
    g.box("z03", "mat_rust", 95.7, 0.14, 34.8, 1.05, 0.035, 0.05, tile=1.0)

    # ---- large accents: horizontal vessel + tall staging stack ----
    g.box("z03", "mat_metal_dark", 32.6, 0.20, 21.5, 0.30, 0.40, 1.55, tile=1.0)
    g.box("z03", "mat_metal_dark", 35.4, 0.20, 21.5, 0.30, 0.40, 1.55, tile=1.0)
    g.cyl_x("z03", "mat_metal", 34.0, 1.12, 21.5, 4.4, 0.72, sides=10, caps=True, tile=2.0)
    for bx in (32.4, 34.0, 35.6):
        g.cyl_x("z03", "mat_metal_dark", bx, 1.12, 21.5, 0.18, 0.76, sides=10, caps=True, tile=2.0)
    sc.collider("z03_vessel", 34.0, 0.92, 21.5, 2.30, 0.92, 0.80,
                surface="metal", prio=1)

    _crate_tower(57.0, 34.0, 4, 0.0, "mat_wood_grey")
    sc.collider("z03_staging", 57.0, 1.50, 34.0, 0.475, 1.50, 0.45,
                surface="wood", prio=1)
    # bright tarp-covered parts/staging piles
    _tarp_stack(-14.5, -21.8, 3.2, 1.8, 2.2)
    _tarp_stack(65.0, -10.8, 3.2, 2.0, 2.3)
    _tarp_stack(14.5, 12.2, 3.4, 2.0, 2.4)
    _tarp_stack(0.5, -5.5, 2.6, 1.8, 2.2)
    _tarp_stack(-7.0, 19.5, 3.0, 2.0, 2.4)
    _tarp_stack(52.0, 29.5, 3.5, 2.4, 2.6)
    _tarp_stack(79.0, 25.5, 3.0, 2.0, 2.4)
    _tarp_stack(36.0, 31.5, 3.2, 2.0, 2.5)

    # ---- extra equipment / tool cabinets / compressors / barrels ----
    _cabinet(-9.0, -23.45, 0.0, 1.0, 1.42, 0.55, "mat_paint_green", "+z")
    _cabinet(7.0, -23.45, 0.0, 1.0, 1.42, 0.55, "mat_paint_green", "+z")
    _cabinet(33.0, -23.45, 0.0, 1.0, 1.42, 0.55, "mat_paint_blue", "+z")
    _cabinet(59.0, -23.45, 0.0, 1.0, 1.42, 0.55, "mat_paint_green", "+z")
    _cabinet(69.0, -23.45, 0.0, 1.0, 1.42, 0.55, "mat_paint_green", "+z")
    _compressor(-17.2, 12.8)
    _compressor(96.5, 12.5)
    _compressor(27.5, 25.4)
    for (bx, bz, mk) in (
        (13.0, -22.0, "mat_rust"),
        (53.8, 14.2, "mat_rust"), (56.1, 13.7, "mat_metal_dark"),
        (-10.5, -6.6, "mat_metal_dark"),
        (91.5, 22.5, "mat_rust"),
    ):
        _barrel(bx, bz, 0.0, mk)

    # ---- R1 / R2 / R3: electrical technical fill ----
    for (lx, lz, yaw90, w, h) in (
        (-19.0, -31.50, 0, 0.9, 1.80), (-18.0, -31.50, 0, 0.9, 1.80),
    ):
        _cabinet(lx, lz, 0.0, w, h, 0.45, "mat_paint_green", "+z")
    # R1 switchgear row (cabinets)
    r1_x = (2.0, 3.0, 4.0, 5.0, 6.0, 7.0)
    for i, cx in enumerate(r1_x):
        _cabinet(cx, -31.50, 0.0, 0.90, 1.85, 0.45, "mat_paint_green" if i % 2 == 0 else "mat_metal_dark", "+z")
    sc.collider("z03_r1_switchgear", 4.5, 0.925, -31.50, 2.95, 0.925, 0.26,
                surface="metal", prio=2)
    # R1 transformer
    g.box("z03", "mat_concrete_dark", -6.0, 0.06, -30.5, 1.9, 0.12, 1.1, tile=1.0)
    g.box("z03", "mat_paint_green", -6.0, 0.77, -30.5, 1.7, 1.30, 0.95, tile=1.0)
    for sx in (-0.45, 0.0, 0.45):
        g.box("z03", "mat_rust", -6.0 + sx, 1.50, -30.5, 0.16, 0.18, 0.16, tile=1.0)
    g.box("z03", "mat_metal_dark", -6.0, 1.40, -30.5, 1.55, 0.14, 0.82, tile=1.0)
    sc.collider("z03_r1_transformer", -6.0, 0.86, -30.5, 0.95, 0.86, 0.58,
                surface="metal", prio=2)
    # R2 switchboard row
    for i, cx in enumerate((25.0, 26.0, 27.0, 28.0, 29.0)):
        _cabinet(cx, -31.50, 0.0, 0.90, 1.85, 0.45, "mat_paint_green" if i % 2 == 0 else "mat_metal_dark", "+z")
    sc.collider("z03_r2_board", 27.0, 0.925, -31.50, 2.35, 0.925, 0.26,
                surface="metal", prio=2)
    # R2 transformer
    g.box("z03", "mat_concrete_dark", 45.0, 0.06, -30.4, 1.9, 0.12, 1.1, tile=1.0)
    g.box("z03", "mat_paint_green", 45.0, 0.77, -30.4, 1.7, 1.30, 0.95, tile=1.0)
    for sx in (-0.45, 0.0, 0.45):
        g.box("z03", "mat_rust", 45.0 + sx, 1.50, -30.4, 0.16, 0.18, 0.16, tile=1.0)
    g.box("z03", "mat_metal_dark", 45.0, 1.40, -30.4, 1.55, 0.14, 0.82, tile=1.0)
    sc.collider("z03_r2_transformer", 45.0, 0.86, -30.4, 0.95, 0.86, 0.58,
                surface="metal", prio=2)
    # R2 documentation desk
    g.box("z03", "mat_wood_dark", 36.8, 0.78, -30.6, 1.6, 0.07, 0.62, tile=1.0)
    for wx in (36.1, 37.5):
        g.box("z03", "mat_metal_dark", wx, 0.38, -30.6, 0.07, 0.76, 0.56)
    g.box("z03", "mat_plain_white", 36.5, 0.835, -30.55, 0.50, 0.025, 0.36, tile=1.0)
    g.box("z03", "mat_plain_white", 37.0, 0.835, -30.65, 0.42, 0.025, 0.30, tile=1.0)
    g.box("z03", "mat_paint_blue", 36.95, 0.90, -30.42, 0.24, 0.10, 0.28, tile=1.0)
    # R2 extra cabinets near partition
    _cabinet(61.5, -31.50, 0.0, 0.85, 1.85, 0.45, "mat_paint_green", "+z")
    _cabinet(62.5, -31.50, 0.0, 0.85, 1.85, 0.45, "mat_metal_dark", "+z")
    # R3 electrical row
    for i, cx in enumerate((77.5, 78.5, 79.5, 80.5)):
        _cabinet(cx, -31.50, 0.0, 0.90, 1.85, 0.45, "mat_paint_green" if i % 2 == 0 else "mat_metal_dark", "+z")
    sc.collider("z03_r3_board", 79.0, 0.925, -31.50, 2.05, 0.925, 0.26,
                surface="metal", prio=2)
    # R3 extra lockers
    for i, lx in enumerate((69.9, 70.42, 70.94, 71.46)):
        g.box("z03", "mat_paint_green", lx, 0.90, -31.50, 0.46, 1.80, 0.35, tile=1.0)
    # R3 washbasin
    g.box("z03", "mat_wood_dark", 88.0, 0.40, -24.45, 1.20, 0.80, 0.45, tile=1.0)
    g.box("z03", "mat_plain_white", 88.0, 0.84, -24.45, 1.00, 0.10, 0.42, tile=1.0)
    g.box("z03", "mat_metal_light", 88.0, 1.55, -24.16, 0.80, 0.45, 0.03, tile=1.0)
    g.box("z03", "mat_metal_dark", 88.35, 1.02, -24.55, 0.06, 0.22, 0.05, tile=1.0)
    # R3 WC cubicle against front wall (open entrance faces the room)
    g.box("z03", "mat_wood_grey", 93.75, 1.00, -25.15, 0.05, 2.00, 1.70, tile=1.0)
    g.box("z03", "mat_wood_grey", 95.05, 1.00, -25.15, 0.05, 2.00, 1.70, tile=1.0)
    g.box("z03", "mat_wood_grey", 94.40, 2.00, -25.98, 1.35, 0.08, 0.06, tile=1.0)
    g.box("z03", "mat_plain_white", 94.40, 0.44, -25.20, 0.42, 0.38, 0.62, tile=1.0)
    g.box("z03", "mat_plain_white", 94.40, 0.76, -24.40, 0.48, 0.72, 0.18, tile=1.0)
    sc.collider("z03_r3_wc", 94.40, 1.00, -25.15, 0.70, 1.00, 0.85,
                surface="metal", prio=2)
    # T-022 review: denser side-wall equipment + stored parts in R1/R2/R3
    for i, lz in enumerate((-30.3, -29.2, -28.1, -27.0)):
        _cabinet(-19.48, lz, 0.0, 0.95, 1.85, 0.45,
                 "mat_paint_green" if i % 2 == 0 else "mat_paint_blue", "+x")
    sc.collider("z03_r1_westcab", -19.48, 0.925, -28.65, 0.26, 0.925, 2.15,
                surface="metal", prio=2)
    for i, lz in enumerate((-30.6, -29.5, -28.4)):
        _cabinet(15.64, lz, 0.0, 0.95, 1.85, 0.45,
                 "mat_paint_green" if i % 2 == 0 else "mat_metal_dark", "-x")
    sc.collider("z03_r1_eastcab", 15.64, 0.925, -29.50, 0.26, 0.925, 1.58,
                surface="metal", prio=2)
    _pallet_crates(11.6, -30.3, 0.0, 1)
    _pallet_crates(13.7, -30.3, 0.0, 2)

    for i, lz in enumerate((-30.3, -29.2, -28.1)):
        _cabinet(16.38, lz, 0.0, 0.95, 1.85, 0.45,
                 "mat_paint_green" if i % 2 == 0 else "mat_paint_blue", "+x")
    sc.collider("z03_r2_westcab", 16.38, 0.925, -29.20, 0.26, 0.925, 1.58,
                surface="metal", prio=2)
    for i, lz in enumerate((-29.9, -28.8, -27.7)):
        _cabinet(63.62, lz, 0.0, 0.95, 1.85, 0.45,
                 "mat_paint_green" if i % 2 == 0 else "mat_metal_dark", "-x")
    sc.collider("z03_r2_eastcab", 63.62, 0.925, -28.80, 0.26, 0.925, 1.58,
                surface="metal", prio=2)
    _pallet_crates(53.8, -27.2, 0.0, 1)
    _pallet_crates(55.9, -27.2, 0.0, 0)

    for i, lz in enumerate((-30.1, -29.0, -27.9)):
        _cabinet(64.38, lz, 0.0, 0.95, 1.85, 0.45,
                 "mat_paint_green" if i % 2 == 0 else "mat_paint_blue", "+x")
    sc.collider("z03_r3_westcab", 64.38, 0.925, -29.0, 0.26, 0.925, 1.58,
                surface="metal", prio=2)
    for i, lz in enumerate((-29.0, -27.9, -26.8)):
        _cabinet(99.50, lz, 0.0, 0.95, 1.85, 0.45,
                 "mat_paint_green" if i % 2 == 0 else "mat_metal_dark", "-x")
    sc.collider("z03_r3_eastcab", 99.50, 0.925, -27.9, 0.26, 0.925, 1.58,
                surface="metal", prio=2)
    _pallet_crates(85.8, -30.6, 0.0, 1)

    # side-wall cable trays in the rooms
    for (wx, wz0, wz1) in ((-19.52, -31.2, -24.6), (15.70, -31.2, -24.6),
                           (16.24, -31.2, -24.6), (63.72, -31.2, -24.6),
                           (64.32, -31.2, -24.6), (99.42, -31.2, -24.6)):
        zc = (wz0 + wz1) * 0.5
        ln = abs(wz1 - wz0)
        g.box("z03", "mat_metal_dark", wx, 3.30, zc, 0.06, 0.08, ln, tile=1.0)
    # R3 wall cabinets/lockers etc already placed above; add fire extinguishers
    _extinguisher(-3.3, -24.45)
    _extinguisher(38.2, -24.45)
    _extinguisher(83.5, -24.45)
    _extinguisher(7.8, -31.20)
    # poster boards (documentation)
    def _poster(idx, x, y, z, facing, w=0.9, h=1.2):
        sign_at(sc, idx, x, y, z, w, h, facing, posters=True)
    _poster(1, -6.5, 1.65, -24.19, "-z")
    _poster(4, 43.5, 1.7, -24.19, "-z")
    _poster(11, 45.2, 1.7, -24.19, "-z")
    _poster(7, 85.5, 1.7, -24.19, "-z")
    # wall cable trays + conduits in R1/R2/R3
    for (tx, tl) in ((-2.0, 33.5), (40.0, 46.5), (82.0, 34.5)):
        g.box("z03", "mat_metal_dark", tx, 3.35, -31.58, tl, 0.07, 0.38, tile=1.0)
        g.cyl_x("z03", "mat_metal_light", tx, 3.58, -31.62, tl, 0.05, sides=6, caps=True, tile=1.0)
    for dx in (-15.0, -2.0, 8.0, 27.0, 45.0, 58.0, 79.0, 86.0, 92.0):
        g.box("z03", "mat_metal_dark", dx, 2.35, -31.58, 0.05, 1.95, 0.05, tile=1.0)

    # ---- mezzanine / gallery fill ----
    _pallet_crates(-16.5, -30.85, 7.0, 1)
    _pallet_crates(-4.5, -30.85, 7.0, 0)
    _pallet_crates(15.0, -30.9, 7.0, 1)
    _pallet_crates(33.5, -30.9, 7.0, 0)
    _pallet_crates(49.5, -30.9, 7.0, 2)
    _pallet_crates(75.5, -30.9, 7.0, 1)
    _cabinet(-9.5, -31.43, 7.0, 0.95, 1.42, 0.55, "mat_paint_green", "+z")
    _cabinet(29.0, -31.43, 7.0, 0.95, 1.42, 0.55, "mat_paint_green", "+z")
    _cabinet(46.0, -31.43, 7.0, 0.95, 1.42, 0.55, "mat_paint_green", "+z")
    _cabinet(88.0, -31.43, 7.0, 0.95, 1.42, 0.55, "mat_paint_green", "+z")
    _barrel(22.0, -31.0, 7.0, "mat_rust")
    _barrel(63.0, -31.0, 7.0, "mat_metal_dark")
    _pallet_crates(27.0, 38.95, 4.0, 0)
    _pallet_crates(37.0, 38.95, 4.0, 2)
    _pallet_crates(61.0, 38.95, 4.0, 0)
    _pallet_crates(79.0, 38.95, 4.0, 2)
    _cabinet(32.5, 39.44, 4.0, 0.95, 1.30, 0.55, "mat_paint_green", "-z")
    _cabinet(45.5, 39.44, 4.0, 0.95, 1.30, 0.55, "mat_paint_green", "-z")
    _cabinet(67.5, 39.44, 4.0, 0.95, 1.30, 0.55, "mat_paint_green", "-z")
    _cabinet(84.0, 39.44, 4.0, 0.95, 1.30, 0.55, "mat_paint_green", "-z")

    # ---- additional ceiling halo points in the hall ----
    for (hx, hz) in ((-14.0, -12.0), (22.0, -14.0), (33.0, 22.0),
                     (60.0, -14.0), (26.0, 7.0), (84.0, 11.0)):
        g.halo("mat_glow_cold", hx, 10.2, hz, 1.4, 1.4)

    # extra puddles and cracks (break up the large concrete floor)
    for (px, pz, pw, pd) in (
        (8.0, -14.0, 2.0, 1.4), (32.0, 24.0, 2.1, 1.5),
        (86.0, -10.0, 2.2, 1.5), (60.0, 30.0, 2.2, 1.5),
        (-12.0, 12.0, 2.0, 1.4), (44.0, 30.0, 2.0, 1.4),
        (-16.0, -6.0, 2.0, 1.4), (23.0, -4.5, 1.8, 1.2),
        (54.0, -10.0, 2.0, 1.4), (72.0, -3.5, 1.9, 1.3),
        (72.0, 13.5, 2.0, 1.4), (35.0, 28.0, 2.0, 1.4),
        (18.0, 15.0, 1.9, 1.3), (92.0, 17.0, 2.0, 1.4),
        (2.0, 34.0, 2.0, 1.4), (64.0, 16.0, 1.8, 1.2),
    ):
        puddle(sc, px, pz, pw, pd, y=0.045)
    for (cx, cz, cw, cd) in (
        (24.0, -16.0, 2.0, 1.4), (64.0, -10.0, 2.1, 1.4),
        (84.0, 20.0, 2.0, 1.4), (20.0, 18.0, 2.0, 1.4),
        (55.0, 24.0, 2.0, 1.4), (-5.0, -10.0, 2.0, 1.4),
        (4.0, -5.0, 1.9, 1.3), (40.0, 22.0, 2.0, 1.4),
        (68.0, 19.0, 2.0, 1.4), (90.0, -4.0, 1.9, 1.3),
        (-10.0, 16.0, 2.0, 1.4), (58.0, -5.0, 2.0, 1.4),
    ):
        crack_decal(sc, cx, cz, cw, cd, y=0.045)

    # faded floor markings: corridor lane dashes + robot cell border
    g.box("z03", "mat_rust_light", 40.0, 0.025, 0.45, 118.0, 0.012, 0.12, tile=1.0)
    g.box("z03", "mat_rust_light", 40.0, 0.025, 6.55, 118.0, 0.012, 0.12, tile=1.0)
    g.box("z03", "mat_paint_yellow", 69.6, 0.020, 22.0, 9.6, 0.012, 0.14, tile=1.0)
    g.box("z03", "mat_paint_yellow", 69.6, 0.020, 29.6, 9.6, 0.012, 0.14, tile=1.0)
    g.box("z03", "mat_paint_yellow", 64.9, 0.020, 25.8, 0.14, 0.012, 7.6, tile=1.0)
    g.box("z03", "mat_paint_yellow", 74.3, 0.020, 25.8, 0.14, 0.012, 7.6, tile=1.0)
    # floor cable along the room front wall
    g.box("z03", "mat_metal_dark", 40.0, 0.030, -23.65, 60.0, 0.02, 0.14, tile=1.0)

    # signs (updated placement/size for readability)
    sign_at(sc, 29, 87.2, 4.0, -23.82, 4.2, 2.1, "+z")   # СКЛАД №2
    sign_at(sc, 9, 58.0, 12.3, -31.68, 5.6, 2.5, "+z")   # ОПАСНО ДЛЯ ЖИЗНИ
    sign_at(sc, 24, 70.0, 2.0, 39.68, 4.8, 2.4, "-z")    # ОПАСНАЯ ЗОНА
    sign_at(sc, 8, -19.68, 3.2, 24.5, 4.8, 2.4, "+x")    # НЕ ВЛЕЗАЙ — УБЬЁТ!
    # high-voltage markers over electrical cabinets
    sign_at(sc, 10, 4.5, 2.95, -31.68, 1.6, 0.85, "+z")  # ВЫСОКОЕ НАПРЯЖЕНИЕ
    sign_at(sc, 10, 27.0, 2.95, -31.68, 1.6, 0.85, "+z") # ВЫСОКОЕ НАПРЯЖЕНИЕ

    # tiny procedural wall lamps on mezzanine / gallery + halos
    for (wx, wy, wz, sgn) in ((6.0, 9.8, -31.65, 1.0),
                              (70.0, 9.8, -31.65, 1.0),
                              (-8.0, 9.8, -31.65, 1.0),
                              (28.0, 9.8, -31.65, 1.0),
                              (46.0, 9.8, -31.65, 1.0),
                              (86.0, 9.8, -31.65, 1.0),
                              (20.0, 6.5, 39.68, -1.0),
                              (70.0, 6.5, 39.68, -1.0),
                              (-8.0, 6.5, 39.68, -1.0),
                              (52.0, 6.5, 39.68, -1.0),
                              (84.0, 6.5, 39.68, -1.0)):
        g.box("z03", "mat_metal_dark", wx, wy, wz, 1.15, 0.14, 0.14)
        g.box("z03", "mat_cold_lamp", wx, wy - 0.09, wz + sgn * 0.02,
              0.96, 0.05, 0.10)
        g.halo("mat_glow_cold", wx, wy - 0.10, wz + sgn * 0.30, 0.78, 0.66)
    # ceiling TUBE lamps inside R1/R2/R3
    for (lx, lz) in ((-13.0, -28.0), (0.0, -28.0),
                     (23.0, -28.0), (35.0, -28.0),
                     (78.0, -28.0)):
        _tube_lamp(lx, 6.42, lz)

    # extra cold lamps at y 8.0-8.6: procedural shade + lens + suspension
    # rod + halo (merged into z03 buckets; no PROP entries, no red glow)
    lamp_specs = ((4.0, 8.0, -16.5), (28.0, 8.3, -13.5), (52.0, 8.2, -16.0),
                  (40.0, 8.6, 11.2), (64.0, 8.3, 25.5), (4.0, 8.4, 24.5))
    for (lx, ly, lz) in lamp_specs:
        g.cyl("z03", "mat_metal", lx, lz, ly + 0.10, ly + 0.78,
              0.46, 0.14, sides=8, caps=True, tile=2.0)
        g.box("z03", "mat_cold_lamp", lx, ly + 0.06, lz, 0.30, 0.12, 0.30)
        top_ = ly + 0.78
        g.box("z03", "mat_metal_dark", lx, (13.4 + top_) * 0.5, lz,
              0.05, 13.4 - top_, 0.05)
        g.halo("mat_glow_cold", lx, ly + 0.04, lz, 1.15, 1.15)
    # ground decals inside the hall (offset 0.045 above the terrain floor)
    puddle(sc, 20.0, 4.0, 2.2, 1.5, y=0.045)
    puddle(sc, 70.0, 4.0, 2.4, 1.6, y=0.045)
    crack_decal(sc, 45.5, -11.5, 2.2, 1.5, y=0.045)
    crack_decal(sc, 6.0, 27.0, 2.0, 1.4, y=0.045)
    # interior cold halos near the truss lamps (kept high, away from signs)
    for (hx, hz) in ((0.0, -10.0), (0.0, 20.0), (40.0, -16.0),
                     (40.0, 22.0), (72.0, 0.0), (92.0, 26.0),
                     (20.0, 12.0), (62.0, 14.0)):
        g.halo("mat_glow_cold", hx, 10.2, hz, 1.5, 1.5)
    for (hx, hz) in ((-21.4, 4.0), (101.4, 4.0)):
        g.halo("mat_glow_warm", hx, 6.45, hz, 1.5, 1.5)
    # puddles along the gates
    puddle(sc, 40.0, 47.0, 3.4, 2.3, y=0.10)
    puddle(sc, 106.0, 4.0, 3.0, 2.2, y=0.10)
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
                   skip_groups=("floor",),
                   surface="brick", prefix="boiler")
    sc.merge_model("z04", "bv3_chimney", (-120.0, 0.0, -134.0), yaw=0.0,
                   surface="brick", prefix="chimney")
    # roof colliders around the 8x6 breach at local x[-4,4] z[-3,3]
    # (boiler centre (-102,0,-117): X0/X1 = +-17, Z0/Z1 = +-9; roof slabs
    # overhang by 0.3 m -> exact mesh extents so no corner sticks out)
    rboxes = [
        (-102.0, -123.15, 34.6, 6.3),   # z[-9.3,-3]
        (-102.0, -110.85, 34.6, 6.3),   # z[3,9.3]
        (-112.65, -117.0, 13.3, 6.0),   # x[-17.3,-4] z[-3,3]
        (-91.35, -117.0, 13.3, 6.0),    # x[4,17.3] z[-3,3]
    ]
    for i, (cx, cz, w, d) in enumerate(rboxes):
        sc.collider("boiler_roof_%d" % i, cx, 11.1, cz, w * 0.5, 0.24,
                    d * 0.5, surface="concrete", prio=2)
    # T-023: the interior stair (x=14, z -0.6..6.25) and south-wall service
    # gallery now carry their own colliders in bv3_boiler asset.json (the old
    # external-stair boxes at z -115.67..-122.33 no longer matched geometry
    # and were removed to avoid an invisible wall).
    # T-023: four RSP-05-400 bell lamps inside the boiler house + cold halos
    for i, (lx, lz) in enumerate(((-113.0, -115.5), (-91.0, -115.5),
                                  (-113.0, -111.5), (-91.0, -111.5))):
        sc.merge_model("z04", "bv3_rsp_lamp", (lx, 10.94, lz), yaw=0.0,
                       colliders=False, prefix="rsp_%d" % i)
        g.halo("mat_glow_cold", lx, 10.44, lz, 1.5, 1.5)
    # T-023: ShR cabinet on the boiler south-east corner
    sc.merge_model("z04", "bv3_shr_cabinet", (-86.8, 0.0, -105.5), yaw=0.0,
                   surface="metal", prefix="shr")
    sign_at(sc, 10, -86.8, 1.10, -105.258, 0.50, 0.25, "+z")
    # (chimney beacon is unlit: no red halo; overcast dusk, PO T-016)
    # coal heaps and rubble
    for i, (mx, mz, r, h) in enumerate(((-88.0, -128.0, 5.0, 1.6),
                                        (-82.0, -122.0, 3.4, 1.1),
                                        (-90.5, -134.0, 4.0, 1.25))):
        g.mound("z04", "mat_coal", mx, mz, r, h, sides=9, yaw=13.0 * i)
    sc.merge_model("z04", "bv3_brick_pile", (-78.0, 0.0, -100.0), yaw=20.0,
                   surface="brick", prefix="brick_a")
    sc.merge_model("z04", "bv3_trash_pile", (-110.0, 0.0, -99.5), yaw=40.0,
                   surface="dirt", prefix="trash")
    sc.merge_model("z04", "bv3_scrap_metal", (-127.0, 0.0, -112.0), yaw=25.0,
                   surface="metal", prefix="scrap")
    sc.cc0_prop("z04_barrel", "ph_barrel", (-88.0, 0.0, -102.0), yaw=0.0)
    # T-019: the boiler model carries its own wall-attached mesh signs
    # (КОТЕЛЬНАЯ on the south facade, interior warning plates); the old
    # atlas decals were embedded INSIDE the wall (z=-108.28) and read
    # mirrored from inside — removed, no duplicates.  The floating chimney
    # plate is removed too (the chimney has no usable wall face).
    puddle(sc, -86.0, -119.0, 2.6, 1.9)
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
                   surface="metal", prefix="tower")
    sc.merge_model("z05", "bv3_concrete_rings", (-158.0, 0.0, -36.0),
                   yaw=30.0, surface="concrete", prefix="rings")
    # plates flush on the water booth south wall (face z=-43.5 + 0.065),
    # clear of the 1.2 m door opening (world x -162.6..-161.4); the old
    # decals floated 0.25..0.6 m in front of the tower base.
    # T-021: signs come from the rebuilt bv3_watertower model (attached to
    # the booth wall and tower base; the floating tank plate is gone).
    sc.cc0_prop("z05_barrel", "ph_barrel", (-154.4, 0.0, -52.0), yaw=0.0)
    sc.cc0_prop("z05_tyre", "ph_old_tyre", (-161.0, 0.0, -38.5), yaw=70.0)
    g.box("z05", "mat_concrete", -159.5, 0.25, -40.0, 1.3, 0.5, 0.8)
    g.box("z05", "mat_concrete", -159.6, 0.7, -40.1, 0.9, 0.4, 0.6)
    puddle(sc, -163.0, -34.0, 2.8, 1.9)
    scatter_weeds(sc, [(-195.0, -88.0, -140.0, -18.0)], 30, 501,
                  exclude=[(-178.0, -56.0, -152.0, -32.0)])


# --------------------------------------------------------------------------
# Z06 - GSK garages + motor pool
# --------------------------------------------------------------------------

def build_z06(sc: Scene):
    g = sc.g
    sc.merge_model("z06", "bv3_autopark", (-130.0, 0.0, 38.0), yaw=0.0,
                   surface="brick", prefix="autopark")
    # garage-row plates flush on the gate walls: south row gate face z=76.91,
    # north row gate face z=82.69 (no duplicates: the model signs are skipped)
    sign_at(sc, 5, -148.2, 2.52, 76.975, 1.7, 0.34, "+z")         # ГАРАЖИ
    sign_at(sc, 31, -162.6, 2.52, 82.625, 1.5, 0.34, "-z")        # БОКС №1
    # two rows of 7 garage boxes, 6 open for fly-in (T-023: +i=0 row A,
    # +i=3 row B, with workbench/tyre/canister/crate clutter inside)
    xs = (-166.2, -162.6, -159.0, -155.4, -151.8, -148.2, -144.6)
    for i, gx in enumerate(xs):
        open_a = i in (0, 2, 5)
        sc.merge_model("z06", "bv3_garages_open" if open_a else "bv3_garages",
                       (gx, 0.0, 85.9), yaw=180.0,
                       skip_groups=("signs_white", "signs_yellow",
                                    "sign_panels"),
                       surface="brick", prefix="gar_a_%d" % i)
        open_b = i in (1, 3, 4)
        sc.merge_model("z06", "bv3_garages_open" if open_b else "bv3_garages",
                       (gx, 0.0, 73.7), yaw=0.0,
                       skip_groups=("signs_white", "signs_yellow",
                                    "sign_panels"),
                       surface="brick", prefix="gar_b_%d" % i)
    # T-023: ZIL-130 truck in autopark bay 2 (autopark centre (-130,38),
    # bay 2 local centre (0, -1.0)) and MTZ-80 tractor in the yard
    sc.merge_model("z06", "bv3_zil130", (-130.0, 0.0, 37.0), yaw=0.0,
                   surface="metal", prefix="zil")
    sc.merge_model("z06", "bv3_mtz80", (-147.0, 0.0, 52.0), yaw=15.0,
                   surface="metal", prefix="mtz")
    sc.merge_model("z06", "bv3_toilet", (-170.5, 0.0, 58.0), yaw=0.0,
                   surface="brick", prefix="toilet")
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
                yaw=88.0, mat_override="mat_concrete_barrier", surface="concrete")
    sc.cc0_prop("z06_tyre_a", "ph_old_tyre", (-154.0, 0.0, 79.8), yaw=90.0)
    sc.cc0_prop("z06_pallet_a", "g3d_pallet", (-139.0, 0.0, 80.0), yaw=5.0)
    sc.cc0_prop("z06_pallet_b", "g3d_pallet", (-139.1, 0.14, 80.1), yaw=8.0)
    sc.cc0_prop("z06_crate", "ph_wooden_crate", (-157.0, 0.0, 73.7),
                yaw=20.0, scale=2.2)
    # T-023: KTPN-250 kiosk at the motor pool, ShR cabinet, PO-2 fence pair
    sc.merge_model("z06", "bv3_ktp", (-112.0, 0.0, 58.0), yaw=0.0,
                   surface="concrete", prefix="ktp")
    sign_at(sc, 10, -112.0, 1.65, 59.085, 1.30, 0.65, "+z")
    sc.merge_model("z06", "bv3_shr_cabinet", (-115.2, 0.0, 45.0), yaw=0.0,
                   surface="metal", prefix="shr")
    sign_at(sc, 10, -115.2, 1.10, 45.242, 0.50, 0.25, "+z")
    for i, pz in enumerate((67.0, 69.5)):
        sc.merge_model("z06", "bv3_po2_section", (-112.0, 0.0, pz),
                       yaw=90.0, surface="concrete", prefix="po2_%d" % i)
    # T-023: cold halos of the three autopark bay lamps (model boxes)
    for hx in (-138.4, -130.0, -121.6):
        g.halo("mat_glow_cold", hx, 5.48, 38.0, 1.6, 1.4)
    # lamps along the access road
    street_lamp(sc, -130.0, 86.0, yaw=0.0, prefix="lp_z06a")
    street_lamp(sc, -130.0, 56.0, yaw=180.0, prefix="lp_z06b")
    puddle(sc, -124.0, 78.0, 2.8, 2.0, y=0.09)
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
    # T-017: entrance_canopies kept visible so the porch/canopy colliders
    # match real geometry (they were skipped while still carrying colliders).
    p5_skip = ("signs_white", "signs_yellow", "sign_panels")
    for tag, pos, yw in (("a", (-185.0, 0.0, 112.0), 0.0),
                         ("b", (-150.0, 0.0, 112.0), 0.0),
                         ("c", (-180.0, 0.0, 158.0), 180.0)):
        sc.custom_prop("p5_%s" % tag, "bv3_panel5", pos, yaw=yw,
                       skip_groups=p5_skip, surface="concrete", prio=2)
    sc.merge_model("z07", "bv3_panel9", (-125.0, 0.0, 150.0), yaw=180.0,
                   surface="concrete", prefix="p9")
    # house / entrance plates on the panel5 walls (outer face z=117.75 /
    # 152.25, face + 0.065); the panel9 model carries its own mesh plates
    # (ДОМ 2, ПОДЪЕЗД 1, УЛ. ЗАВОДСКАЯ), so no duplicate atlas decal there.
    sign_at(sc, 21, -193.5, 2.85, 117.815, 0.90, 0.42, "+z")     # ДОМ 1
    sign_at(sc, 20, -196.0, 2.05, 117.815, 0.80, 0.28, "+z")     # ПОДЪЕЗД 1
    sign_at(sc, 22, -148.0, 3.70, 117.815, 1.80, 0.42, "+z")     # УЛ. ЗАВОДСКАЯ
    sign_at(sc, 21, -178.5, 2.85, 152.185, 0.90, 0.42, "-z")     # ДОМ 1
    # posters flush on the wall band below ground-floor windows (y 1.42)
    for i, (px, py, pz, fc, cell) in enumerate((
            (-193.4, 1.42, 117.815, "+z", 0),
            (-193.0, 1.42, 117.815, "+z", 4),
            (-148.85, 1.42, 117.815, "+z", 1),
            (-148.3, 1.42, 117.815, "+z", 9),
            (-178.5, 1.42, 152.185, "-z", 2),
            (-123.8, 1.60, 143.935, "-z", 5))):
        sign_at(sc, cell, px, py, pz, 0.44, 0.44, fc, posters=True)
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
                   surface="brick", prefix="toilet")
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
    puddle(sc, -150.0, 141.0, 2.8, 2.0)
    # T-023: TV antennas on panel-5 A roof and panel-9 roof (thin masts)
    for (ax, ay, az) in ((-184.0, 15.05, 111.0), (-124.0, 26.85, 149.0)):
        g.box("z07", "mat_metal_dark", ax, ay + 1.25, az, 0.06, 2.5, 0.06,
              tile=1.0)
        g.box("z07", "mat_metal_dark", ax + 0.45, ay + 2.20, az,
              1.10, 0.05, 0.05, tile=1.0)
        g.box("z07", "mat_metal_dark", ax + 0.30, ay + 1.75, az,
              0.80, 0.05, 0.05, tile=1.0)
    scatter_weeds(sc, [(-208.0, 95.0, -102.0, 168.0)], 58, 701,
                  exclude=[(-201.0, 104.0, -169.0, 119.0),
                           (-166.0, 104.0, -134.0, 119.0),
                           (-196.0, 150.0, -164.0, 165.0),
                           (-135.0, 143.0, -115.0, 158.0),
                           (-210.0, 126.0, -8.0, 134.0),
                           (-170.0, 134.0, -150.0, 150.0)])
