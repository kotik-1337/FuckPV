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
TILE = 12.0

_SCENE = None


def steppe_height(x: float, z: float) -> float:
    """Deterministic steppe relief 0..24 m; 0 on the fence rectangle.

    T-016 PO feedback: outside the fence the steppe must read as rolling
    humps and ridges, not a flat plate.  Low humps (2-7 m) start 30 m past
    the fence and grow into 10-22 m backs/ridges at 120-300 m, so from
    ground level their crests rise above the horizon in every direction.
    """
    dx = max(0.0, abs(x) - FENCE_RECT["x"][1])
    dz = max(0.0, abs(z) - FENCE_RECT["z"][1])
    if dx <= 0.0 and dz <= 0.0:
        return 0.0
    d = math.hypot(dx, dz)
    env = max(0.0, min(1.0, d / 30.0))       # ramp from the fence line
    far = max(0.0, min(1.0, d / 260.0))      # ridges grow with distance
    # multi-directional non-commensurate waves + a ridged component
    a = math.sin(x * 0.029 + 0.7) * math.cos(z * 0.023 - 0.4)
    b = math.sin(x * 0.013 + z * 0.017 + 1.9)
    c = math.sin((x - z) * 0.051 + 0.3)
    ridge = abs(math.sin(x * 0.0165 + z * 0.0118 + 0.5))
    base = (a + 0.75 * b + 0.45 * c) / 2.2
    near = 2.4 + 3.0 * base + 2.0 * (1.0 - ridge)     # ~1..8 m humps
    wave = 0.5 + 0.5 * math.sin(x * 0.0123 - z * 0.0151 + 2.1)
    back = 8.0 + 13.0 * wave + 6.0 * ridge            # ~8..27 m backs
    h = env * near + env * far * back
    return round(max(0.0, min(34.0, h)), 4)


# Graded rectangular rings from the fence outwards: 0..30 m to bounds,
# then far out (+580 m) so the terrain reaches the fog horizon in every
# direction and never shows a platform edge (T-012/T-016 PO feedback).
TERRAIN_RINGS = (0.0, 14.0, 36.0, 75.0, 140.0, 280.0, 580.0)
TERRAIN_NX = 36
TERRAIN_NZ = 28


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
            qa = (p0[i][0] / TILE, p0[i][1] / TILE)
            qb = (p0[j][0] / TILE, p0[j][1] / TILE)
            qc = (p1[j][0] / TILE, p1[j][1] / TILE)
            qd = (p1[i][0] / TILE, p1[i][1] / TILE)
            g.quad(mesh, "steppe", [pa, pb, pc, pd], [qa, qb, qc, qd])


def scene():
    """Build (once) the shared Scene: geometry, props, colliders."""
    global _SCENE
    if _SCENE is None:
        from bv3_layout import Scene
        from bv3_zones_b import build_all
        sc = Scene()
        _build_steppe(sc.g)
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
