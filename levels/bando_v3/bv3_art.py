# SPDX-License-Identifier: MIT
"""bv3_art.py - bando_v3 world art aggregator (T-011 base + T-012 zones).

Deterministic perimeter steppe terrain ring between the fence rectangle
x +-210 / z +-170 and world bounds x +-240 / z +-200 (hills 0..8 m, flat 0
at the fence line), split into 4 side buckets with material ``steppe``
(texture bv3_steppe), plus all zone geometry/props/colliders built by
``bv3_zones.build_all`` through ``bv3_layout.Scene``.

Canonical world frame: Y up, -Z north, +X east, metres; origin at level centre.
"""
from __future__ import annotations

import math

import bv3_art_base as B
from bv3_art_base import (GeoBuilder, MAT_SPECS, material, mesh_ref, tile_of,
                          yaw_quat)

# Zone AABB / anchor reference from bando_v3_design.md
BOUNDS = {"min": [-240.0, -8.0, -200.0], "max": [240.0, 292.0, 200.0]}
FENCE_RECT = {"x": [-210.0, 210.0], "z": [-170.0, 170.0]}
ZONES = {
    "Z01": {"name": "Вход/КПП/арка", "x": [-25, 25], "z": [140, 170], "y": [0, 8]},
    "Z02": {"name": "Заводоуправление/ДК", "x": [-95, -25], "z": [95, 140], "y": [0, 18]},
    "Z03": {"name": "ЦЕХ №1", "x": [-20, 100], "z": [-35, 40], "y": [0, 24]},
    "Z04": {"name": "Котельная и труба", "x": [-140, -65], "z": [-145, -90], "y": [0, 46]},
    "Z05": {"name": "Водонапорная башня", "x": [-190, -145], "z": [-70, -20], "y": [0, 24]},
    "Z06": {"name": "ГСК Заря + автопарк", "x": [-175, -85], "z": [-35, 90], "y": [0, 8]},
    "Z07": {"name": "Рабочий посёлок", "x": [-210, -100], "z": [90, 170], "y": [0, 30]},
    "Z08": {"name": "Руины и завалы", "x": [105, 190], "z": [55, 150], "y": [0, 14]},
    "Z09": {"name": "Склад ГСМ и ж/д тупик", "x": [120, 210], "z": [-115, -20], "y": [0, 12]},
    "Z10": {"name": "Складская площадка", "x": [100, 190], "z": [-20, 55], "y": [0, 12]},
    "Z11": {"name": "Пустырь/аллея/эстакада", "x": [-100, 120], "z": [-35, 140], "y": [0, 22]},
    "Z12": {"name": "Периметр/забор/степь", "x": [-240, 240], "z": [-200, 200], "y": [0, 20]},
    "Z13": {"name": "Северный двор", "x": [-65, 120], "z": [-145, -35], "y": [0, 22]},
}

STEP = 8.0
# T-016 review: 12 m was a wallpaper tile on the 580 m field.  T-020 review:
# 56 m still repeated on the hills; the outer steppe now maps one 1024 px
# texture per 84 m with warped UVs plus strong multi-scale per-vertex ca
# patches (see steppe_ca / _steppe_uv).
TILE = 84.0

_SCENE = None


def _smoothstep(e0: float, e1: float, x: float) -> float:
    if e1 <= e0:
        return 0.0 if x < e1 else 1.0
    t = max(0.0, min(1.0, (x - e0) / (e1 - e0)))
    return t * t * (3.0 - 2.0 * t)


# Gentle low humps / ridges placed 40..90 m behind the fence on every side
# (T-016 review: E/S/W/N must read as rolling terrain in the extra frames,
# not a flat plain).  (cx, cz, radius_m, height_m).
_STEPPE_HUMPS = (
    # T-017: much higher, varied ridges on every side just behind the fence
    # (visible above the 6 m fence from ground level inside and from above).
    # south (+Z)
    (-170.0, 212.0, 40.0, 15.0), (-115.0, 236.0, 52.0, 24.0),
    (-55.0, 214.0, 44.0, 18.0), (10.0, 240.0, 56.0, 26.0),
    (75.0, 218.0, 46.0, 19.0), (135.0, 246.0, 58.0, 27.0),
    (195.0, 216.0, 44.0, 18.0),
    # north (-Z)
    (-190.0, -214.0, 42.0, 16.0), (-128.0, -242.0, 54.0, 25.0),
    (-62.0, -216.0, 40.0, 16.0), (0.0, -244.0, 56.0, 27.0),
    (66.0, -220.0, 44.0, 18.0), (132.0, -248.0, 56.0, 26.0),
    (196.0, -218.0, 44.0, 17.0),
    # east (+X)
    (218.0, -150.0, 40.0, 16.0), (250.0, -112.0, 50.0, 24.0),
    (232.0, -52.0, 40.0, 15.0), (262.0, -8.0, 54.0, 26.0),
    (222.0, 42.0, 38.0, 14.0), (256.0, 92.0, 50.0, 23.0),
    (230.0, 142.0, 42.0, 17.0), (262.0, 176.0, 48.0, 22.0),
    # west (-X)
    (-218.0, -150.0, 40.0, 16.0), (-250.0, -108.0, 50.0, 24.0),
    (-232.0, -50.0, 40.0, 15.0), (-262.0, -4.0, 54.0, 26.0),
    (-222.0, 48.0, 38.0, 14.0), (-256.0, 96.0, 50.0, 23.0),
    (-230.0, 146.0, 42.0, 17.0), (-262.0, 178.0, 48.0, 22.0),
    # corners
    (-266.0, -226.0, 56.0, 25.0), (268.0, -228.0, 58.0, 26.0),
    (-270.0, 228.0, 56.0, 25.0), (272.0, 232.0, 60.0, 27.0),
)


def steppe_height(x: float, z: float) -> float:
    """Deterministic outer steppe relief; 0 on the fence rectangle.

    T-017: pronounced ridges 14-27 m high 30-110 m behind the fence on all
    sides, a high rolling back (16-34 m) towards the fog horizon and a
    gentle ramp from y=0 at the fence line.
    """
    dx = max(0.0, abs(x) - FENCE_RECT["x"][1])
    dz = max(0.0, abs(z) - FENCE_RECT["z"][1])
    if dx <= 0.0 and dz <= 0.0:
        return 0.0
    d = math.hypot(dx, dz)
    env = _smoothstep(0.0, 48.0, d)
    a = math.sin(x * 0.029 + 0.7) * math.cos(z * 0.023 - 0.4)
    b = math.sin(x * 0.017 - z * 0.019 + 1.9)
    c = math.sin((x + z) * 0.041 + 0.3)
    ridge = abs(math.sin(x * 0.0155 + z * 0.0113 + 0.5))
    roll = (a + 0.75 * b + 0.45 * c) / 2.2
    near = 2.2 + 2.6 * roll + 2.2 * (1.0 - ridge)      # ~0..7 m rolling
    far_w = _smoothstep(110.0, 360.0, d)
    wave = 0.5 + 0.5 * math.sin(x * 0.0113 - z * 0.0131 + 2.1)
    back = 15.0 + 11.0 * wave + 8.0 * ridge            # ~15..34 m backs
    humps = 0.0
    for (cx, cz, r, hh) in _STEPPE_HUMPS:
        ddx = x - cx
        ddz = z - cz
        r2 = ddx * ddx + ddz * ddz
        cut = 3.0 * r
        if r2 < cut * cut:
            humps += hh * math.exp(-r2 / (r * r))
    h = env * (near + far_w * back + humps)
    return round(max(0.0, min(58.0, h)), 4)


def steppe_ca(x: float, z: float) -> float:
    """Multi-scale luminance modulation for the steppe vertex ``ca`` byte.

    T-020 review: the former 150..480 m patches (0.76..1.0) left the
    20..120 m slope behind the fence almost flat yellow.  Now broad 70..160 m
    waves are combined with 25..65 m dry-grass / bare-soil patches (0.56..1.05)
    so the hills read as mottled terrain; bilinear-safe across the 11-30 m
    terrain rings; independent of the texture UV.
    """
    n_low = (0.52 * math.sin(x * 0.0131 + 0.7) * math.cos(z * 0.0167 - 0.4)
             + 0.30 * math.sin(x * 0.0274 - z * 0.0213 + 1.9)
             + 0.18 * math.sin((x - z) * 0.0330 + 0.3))
    n_mid = (0.36 * math.sin(x * 0.0781 + z * 0.0517 + 0.8)
             * math.cos(z * 0.0713 - x * 0.0291 - 0.5)
             + 0.28 * math.sin(x * 0.1317 - z * 0.1121 + 2.2)
             + 0.20 * math.sin((x + z) * 0.1777 + 1.1)
             + 0.12 * math.sin((x - z) * 0.2311 + 0.4))
    n = 0.35 * n_low + 0.85 * n_mid
    return max(0.46, min(1.10, 0.82 + 0.30 * n))


def steppe_normal(x: float, z: float):
    """Smooth upward normal from the height-field gradient (T-016).

    Flat per-triangle normals on the coarse steppe rings read as diagonal
    facets under the low sun; the OBJ carries these smooth ``vn`` instead.
    """
    e = 1.5
    gx = (steppe_height(x + e, z) - steppe_height(x - e, z)) / (2.0 * e)
    gz = (steppe_height(x, z + e) - steppe_height(x, z - e)) / (2.0 * e)
    inv = 1.0 / math.sqrt(gx * gx + 1.0 + gz * gz)
    return (-gx * inv, inv, -gz * inv)


def _steppe_uv(x: float, z: float):
    """Warped world-space steppe UVs: the 84 m tile lattice is never a
    regular grid (<=8% local stretch, smooth 60..100 m warp)."""
    u = (x / TILE + 0.050 * math.sin(z * 0.0211 + 0.6)
         + 0.028 * math.sin((x - z) * 0.0153 + 1.1))
    v = (z / TILE + 0.050 * math.sin(x * 0.0179 - 0.3)
         + 0.028 * math.sin((x + z) * 0.0137 + 2.4))
    return (round(u, 5), round(v, 5))


# Graded rectangular rings from the fence outwards: dense near the fence
# (12-52 m) so the low humps keep a soft silhouette, coarser far out to the
# fog horizon (+580 m) so the terrain reaches the horizon in every direction.
# T-016: NX/NZ trimmed 36x28 -> 28x22 so the finer ring set stays inside the
# 100 000 tri target (steppe ring: 8 bands x 2 x 100 = 1 600 tris).
# T-023: 32x26 -> 26x20 (smooth gradient normals keep the broad ridges soft;
# frees 480 tris for the Soviet props/interiors; ring = 1 840 tris).
TERRAIN_RINGS = (0.0, 16.0, 36.0, 52.0, 64.0, 84.0, 104.0, 160.0, 240.0, 360.0, 580.0)
TERRAIN_NX = 26
TERRAIN_NZ = 20


def _ring_points(d: float):
    x0 = FENCE_RECT["x"][0] - d
    x1 = FENCE_RECT["x"][1] + d
    z0 = FENCE_RECT["z"][0] - d
    z1 = FENCE_RECT["z"][1] + d
    pts = []
    for i in range(TERRAIN_NX):
        pts.append((x0 + (x1 - x0) * i / TERRAIN_NX, z0))
    for i in range(TERRAIN_NZ):
        pts.append((x1, z0 + (z1 - z0) * i / TERRAIN_NZ))
    for i in range(TERRAIN_NX):
        pts.append((x1 - (x1 - x0) * i / TERRAIN_NX, z1))
    for i in range(TERRAIN_NZ):
        pts.append((x0, z1 - (z1 - z0) * i / TERRAIN_NZ))
    return pts


def _ring_mesh_name(i: int) -> str:
    if i < TERRAIN_NX:
        return "steppe_n"
    if i < TERRAIN_NX + TERRAIN_NZ:
        return "steppe_e"
    if i < 2 * TERRAIN_NX + TERRAIN_NZ:
        return "steppe_s"
    return "steppe_w"


def _build_steppe(g: GeoBuilder):
    rings = []
    for d in TERRAIN_RINGS:
        pts = _ring_points(d)
        hs = [steppe_height(x, z) for (x, z) in pts]
        rings.append((pts, hs))
    n = len(rings[0][0])
    for k in range(len(TERRAIN_RINGS) - 1):
        (p0, h0), (p1, h1) = rings[k], rings[k + 1]
        for i in range(n):
            j = (i + 1) % n
            mesh = _ring_mesh_name(i)
            pa = (p0[i][0], h0[i], p0[i][1])
            pb = (p0[j][0], h0[j], p0[j][1])
            pc = (p1[j][0], h1[j], p1[j][1])
            pd = (p1[i][0], h1[i], p1[i][1])
            qa = _steppe_uv(p0[i][0], p0[i][1])
            qb = _steppe_uv(p0[j][0], p0[j][1])
            qc = _steppe_uv(p1[j][0], p1[j][1])
            qd = _steppe_uv(p1[i][0], p1[i][1])
            g.quad(mesh, "steppe", [pa, pb, pc, pd], [qa, qb, qc, qd])


def scene():
    """Build (once) the shared Scene: geometry, props, colliders.

    T-017 two-pass build: pass 1 collects ground occupancy (low geometry,
    colliders, decal flat spots) so bv3_ground.configure() can build the
    height field; pass 2 emits steppe, the organic ground mesh and all
    zones (weeds/mounds/decals then follow the final terrain heights).
    """
    global _SCENE
    if _SCENE is None:
        from bv3_layout import Scene
        from bv3_zones_b import build_all
        import bv3_ground
        sc0 = Scene()
        build_all(sc0)
        bv3_ground.configure(sc0)
        sc = Scene()
        _build_steppe(sc.g)
        bv3_ground.build_ground(sc.g)
        build_all(sc)
        _SCENE = sc
    return _SCENE


def build_geo() -> GeoBuilder:
    return scene().g


def build_props():
    """PROP entries (references to built .mtmesh parts) for the level."""
    return scene().props


def build_colliders():
    return scene().colliders


def world_entries(g=None):
    if g is None:
        g = build_geo()
    entries = []
    for mesh, mat_key in sorted(g.buckets.keys()):
        if not g.buckets[(mesh, mat_key)]:
            continue
        sp = MAT_SPECS[mat_key]
        entry = {
            "id": "sg_%s_%s" % (mesh, mat_key),
            "mesh": mesh_ref(mesh, mat_key),
            "material": material(mat_key),
            "transform": {"position": [0.0, 0.0, 0.0]},
            "collision": "none",
            "flags": [],
        }
        if sp.get("bake"):
            entry["lightmap"] = {"mode": "bake", "luxels_per_meter": 2.0,
                                 "cast_shadow": True, "receive_shadow": True}
        elif sp.get("variant") in ("glow", "masked"):
            entry["lightmap"] = {"mode": "flat", "cast_shadow": False,
                                 "receive_shadow": False}
        else:
            entry["lightmap"] = {"mode": "vertex", "cast_shadow": True,
                                 "receive_shadow": True}
        entries.append(entry)
    return entries


def bucket_names(g=None):
    if g is None:
        g = build_geo()
    return sorted(B.bucket_name(m, k) for (m, k) in g.buckets.keys()
                  if g.buckets[(m, k)])
