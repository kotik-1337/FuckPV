# SPDX-License-Identifier: MIT
"""bv3_art.py - bando_v3 base world art builder (T-011, T-012 extends).

Base scope: deterministic perimeter steppe terrain ring between the fence
rectangle x +-210 / z +-170 and world bounds x +-240 / z +-200 (hills 0..8 m,
flat 0 at the fence line), split into 4 side buckets with material ``steppe``
(texture bv3_steppe).  T-012 adds zones Z01..Z13, roads, fence instances,
props, signs/decals, glow cards using the helpers in bv3_art_base.py.

Canonical world frame: Y up, -Z north, +X east, metres; origin at level centre.
"""
from __future__ import annotations

import math

import bv3_art_base as B
from bv3_art_base import GeoBuilder, MAT_SPECS, material, mesh_ref, tile_of, yaw_quat

# Zone AABB / anchor reference from bando_v3_design.md (for T-012)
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


def steppe_height(x: float, z: float) -> float:
    """Deterministic steppe hill height 0..8 m; 0 on the fence rectangle."""
    dx = max(0.0, abs(x) - FENCE_RECT["x"][1])
    dz = max(0.0, abs(z) - FENCE_RECT["z"][1])
    if dx <= 0.0 and dz <= 0.0:
        return 0.0
    d = max(dx, dz) / 28.0
    env = max(0.0, min(1.0, d))
    base = (math.sin(x * 0.043 + 1.7) + math.cos(z * 0.048 - 0.6) +
            0.5 * math.sin((x + z) * 0.031))
    base = base / 2.5
    h = env * (2.8 + 3.2 * base + 2.0 * env)
    return round(max(0.0, min(8.0, h)), 4)


def _side_of(cx: float, cz: float) -> str:
    if cz < FENCE_RECT["z"][0]:
        return "n"
    if cz > FENCE_RECT["z"][1]:
        return "s"
    return "w" if cx < 0 else "e"


def build_geo() -> GeoBuilder:
    g = GeoBuilder()
    x0b, x1b = BOUNDS["min"][0], BOUNDS["max"][0]
    z0b, z1b = BOUNDS["min"][2], BOUNDS["max"][2]
    nx = int(round((x1b - x0b) / STEP))
    nz = int(round((z1b - z0b) / STEP))
    for iz in range(nz):
        z0 = z0b + iz * STEP
        z1 = z0 + STEP
        for ix in range(nx):
            x0 = x0b + ix * STEP
            x1 = x0 + STEP
            cx, cz = (x0 + x1) * 0.5, (z0 + z1) * 0.5
            inside = (FENCE_RECT["x"][0] <= cx <= FENCE_RECT["x"][1] and
                      FENCE_RECT["z"][0] <= cz <= FENCE_RECT["z"][1])
            if inside:
                continue
            mesh = "steppe_" + _side_of(cx, cz)
            h00 = steppe_height(x0, z0)
            h10 = steppe_height(x1, z0)
            h11 = steppe_height(x1, z1)
            h01 = steppe_height(x0, z1)
            p0 = (x0, h01, z1)
            p1 = (x1, h11, z1)
            p2 = (x1, h10, z0)
            p3 = (x0, h00, z0)
            uv0 = (x0 / TILE, z1 / TILE)
            uv1 = (x1 / TILE, z1 / TILE)
            uv2 = (x1 / TILE, z0 / TILE)
            uv3 = (x0 / TILE, z0 / TILE)
            g.tri(mesh, "steppe", p0, p1, p2, uv0, uv1, uv2)
            g.tri(mesh, "steppe", p0, p2, p3, uv0, uv2, uv3)
    return g


def build_props():
    """Base PROP list (T-012 appends hero props; steppe terrain is geo)."""
    return []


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
