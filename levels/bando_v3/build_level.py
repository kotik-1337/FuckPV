#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""build_level.py - T-012 deterministic level generator for bando_v3.

Generates:
  * ``levels/bando_v3/gen/ground_*.mesh.gen.json`` - flat lightmapped ground
    pieces (mtgen "terrain", amp 0, vertex_format world): the fence interior
    is flattened into a non-overlapping planar partition of rectangles (one
    single y=0 layer; no coplanar overlaps -> no z-fighting in the 16-bit
    reference depth buffer at distance).  uv0 is world/tile (seamless across
    pieces), uv1 is the per-piece [0,1] planar lightmap chart;
  * ``levels/bando_v3/level.json`` (schema 1.1):
      - static_geometry: merged zone art buckets (bv3_art.world_entries) +
        ground partition pieces sharing one lightmap material per key;
      - props: model parts referenced from built .mtmesh assets
        (bv3_art.build_props);
      - colliders: OOB envelope + axis-aligned box colliders from the layout,
        overlap-resolved (V-09) by shrinking lower-priority boxes;
      - 5 spawns, 32 camera bookmarks (+4 render-only extra shots), world
        palette from T-010.
  * ``levels/bando_v3/level.i18n.json``.

Run:
    python levels/bando_v3/build_level.py            # write level + i18n + gen
    python levels/bando_v3/build_level.py --check    # also run local checks
"""
from __future__ import annotations

import argparse
import functools
import json
import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import bv3_art_base as B          # noqa: E402
import bv3_art                    # noqa: E402
import bv3_zones                  # noqa: E402

LEVEL_ID = "bando_v3"
GEN_DIR = HERE / "gen"
OVERLAP_EPS = 0.003


def _r(v, n=4):
    return round(float(v), n)


# --------------------------------------------------------------------------
# ground -> planar partition -> gen specs + static_geometry entries
# --------------------------------------------------------------------------

BASE_NAMES = ("base_nw", "base_ne", "base_sw", "base_se")


def ground_material(key: str) -> dict:
    """One shared world-UV lightmap material per ground key."""
    mat = dict(B.material(key))
    mat["id"] = "mat://bv3/gw_%s" % key
    mat["uv_scale"] = [1.0, 1.0]
    return mat


def _ground_layers():
    base = []
    overlays = []
    for entry in bv3_zones.GROUND_SLABS:
        name, key, cx, cz, w, d, _y = entry
        rect = (round(cx - w * 0.5, 4), round(cz - d * 0.5, 4),
                round(cx + w * 0.5, 4), round(cz + d * 0.5, 4))
        if name in BASE_NAMES:
            base.append((name, key, rect))
        else:
            overlays.append((name, key, rect))
    if not base:
        raise ValueError("GROUND_SLABS needs base_* background entries")
    return base, overlays


@functools.lru_cache(maxsize=1)
def ground_pieces():
    """Non-overlapping planar partition of the fence interior (all y=0).

    The four base_* quadrants form the background; overlay slabs replace the
    background where they cover it (later entries win).  Building footprints
    in ``bv3_zones.GROUND_HOLES`` are left empty (their own model floors
    cover the opening).  Output is a tuple of (name, material_key, x0, z0,
    x1, z1), deterministic and exact-covering.
    """
    base, overlays = _ground_layers()
    x0 = min(r[2][0] for r in base)
    z0 = min(r[2][1] for r in base)
    x1 = max(r[2][2] for r in base)
    z1 = max(r[2][3] for r in base)
    for name, _key, (rx0, rz0, rx1, rz1) in overlays:
        if (rx0 < x0 - 1e-6 or rx1 > x1 + 1e-6 or
                rz0 < z0 - 1e-6 or rz1 > z1 + 1e-6):
            raise ValueError("ground slab %s lies outside fence interior"
                             % name)
    holes = []
    for (hx0, hz0, hx1, hz1) in getattr(bv3_zones, "GROUND_HOLES", ()):
        if (hx0 < x0 - 1e-6 or hx1 > x1 + 1e-6 or
                hz0 < z0 - 1e-6 or hz1 > z1 + 1e-6):
            raise ValueError("ground hole lies outside fence interior")
        holes.append((hx0, hz0, hx1, hz1))
    xs = {x0, x1}
    zs = {z0, z1}
    for _name, _key, (rx0, rz0, rx1, rz1) in base:
        xs.add(rx0); xs.add(rx1); zs.add(rz0); zs.add(rz1)
    for _name, _key, (rx0, rz0, rx1, rz1) in overlays:
        xs.add(rx0); xs.add(rx1); zs.add(rz0); zs.add(rz1)
    for (hx0, hz0, hx1, hz1) in holes:
        xs.add(hx0); xs.add(hx1); zs.add(hz0); zs.add(hz1)
    xs = sorted(xs)
    zs = sorted(zs)
    nx, nz = len(xs) - 1, len(zs) - 1
    cell = [[None] * nx for _ in range(nz)]
    rev = list(reversed(overlays))
    for j in range(nz):
        zc = (zs[j] + zs[j + 1]) * 0.5
        for i in range(nx):
            xc = (xs[i] + xs[i + 1]) * 0.5
            if any(hx0 < xc < hx1 and hz0 < zc < hz1
                   for (hx0, hz0, hx1, hz1) in holes):
                cell[j][i] = None
                continue
            key = None
            for _name, okey, (rx0, rz0, rx1, rz1) in rev:
                if rx0 < xc < rx1 and rz0 < zc < rz1:
                    key = okey
                    break
            if key is None:
                for _bname, bkey, (rx0, rz0, rx1, rz1) in base:
                    if rx0 < xc < rx1 and rz0 < zc < rz1:
                        key = bkey
                        break
            if key is None:
                raise ValueError("no ground key for cell (%.3f, %.3f)"
                                 % (xc, zc))
            cell[j][i] = key
    # horizontal runs per row, then vertical merge of identical runs
    active = {}
    rects = []
    for j in range(nz):
        row = cell[j]
        runs = []
        i = 0
        while i < nx:
            key = row[i]
            i2 = i
            while i2 + 1 < nx and row[i2 + 1] == key:
                i2 += 1
            if key is not None:
                runs.append((xs[i], xs[i2 + 1], zs[j], zs[j + 1], key))
            i = i2 + 1
        new_active = {}
        for (ax, bx, az, bz, key) in runs:
            k = (ax, bx, key)
            if k in active:
                rect = active[k]
                rect[3] = bz
                new_active[k] = rect
            else:
                rect = [ax, bx, az, bz, key]
                new_active[k] = rect
                rects.append(rect)
        active = new_active
    # T-016: split any piece larger than 200 m so its 2 luxel/m planar
    # lightmap chart fits one 512x512 page (+padding).
    split = []
    for r in rects:
        ax0, bx0, az0, bz0, key = r
        nx = max(1, int(math.ceil((bx0 - ax0) / 200.0 - 1e-9)))
        nz = max(1, int(math.ceil((bz0 - az0) / 200.0 - 1e-9)))
        for ix in range(nx):
            xa = ax0 + (bx0 - ax0) * ix / nx
            xb = ax0 + (bx0 - ax0) * (ix + 1) / nx
            for iz in range(nz):
                za = az0 + (bz0 - az0) * iz / nz
                zb = az0 + (bz0 - az0) * (iz + 1) / nz
                split.append([xa, xb, za, zb, key])
    rects = split
    area = sum((r[1] - r[0]) * (r[3] - r[2]) for r in rects)
    hole_area = sum((hx1 - hx0) * (hz1 - hz0)
                    for (hx0, hz0, hx1, hz1) in holes)
    expected = (x1 - x0) * (z1 - z0) - hole_area
    if abs(area - expected) > 1e-3:
        raise ValueError("ground partition covers %.3f of %.3f m2"
                         % (area, expected))
    return tuple(("g%03d" % i, r[4], round(r[0], 4), round(r[2], 4),
                  round(r[1], 4), round(r[3], 4))
                 for i, r in enumerate(rects))


def emit_gen_specs():
    GEN_DIR.mkdir(parents=True, exist_ok=True)
    for old in GEN_DIR.glob("ground_*.mesh.gen.json"):
        old.unlink()
    for i, (name, key, x0, z0, x1, z1) in enumerate(ground_pieces()):
        spec = {
            "schema": "mt_meshgen-1.0",
            "id": "levels/bando_v3/ground/%s" % name,
            "type": "terrain",
            "seed": 12001 + i,
            "lod": 1,
            "params": {
                "origin_m": [x0, z0],
                "size_m": [_r(x1 - x0, 4), _r(z1 - z0, 4)],
                "base_y_m": 0.0,
                "amp_m": 0.0,
                "cells": [1, 1],
                "tile_m": B.tile_of(key),
            },
            "vertex_format": "world",
        }
        path = GEN_DIR / ("ground_%s.mesh.gen.json" % name)
        path.write_text(json.dumps(spec, indent=2, sort_keys=True) + "\n",
                        encoding="utf-8", newline="\n")


def ground_entries():
    out = []
    for (name, key, x0, z0, x1, z1) in ground_pieces():
        entry = {
            "id": "sg_ground_%s" % name,
            "mesh": "mesh://levels/bando_v3/ground/%s.mtmesh" % name,
            "material": ground_material(key),
            "transform": {"position": [0.0, 0.0, 0.0]},
            "lightmap": {"mode": "bake", "luxels_per_meter": 2.0,
                         "cast_shadow": True, "receive_shadow": True},
            "collision": "none",
            "flags": [],
        }
        out.append(entry)
    return out


# --------------------------------------------------------------------------
# colliders: OOB + layout, overlap-resolved (axis-aligned boxes)
# --------------------------------------------------------------------------

def oob_colliders():
    items = [
        {"id": "col_oob_001", "c": [0.0, -0.5, 0.0], "h": [240.0, 0.5, 200.0],
         "surface": "dirt", "prio": 0},
        {"id": "col_oob_002", "c": [-239.75, 146.0, 0.0],
         "h": [0.25, 146.0, 199.5], "surface": "concrete", "prio": 0},
        {"id": "col_oob_003", "c": [239.75, 146.0, 0.0],
         "h": [0.25, 146.0, 199.5], "surface": "concrete", "prio": 0},
        {"id": "col_oob_004", "c": [0.0, 146.0, -199.75],
         "h": [239.5, 146.0, 0.25], "surface": "concrete", "prio": 0},
        {"id": "col_oob_005", "c": [0.0, 146.0, 199.75],
         "h": [239.5, 146.0, 0.25], "surface": "concrete", "prio": 0},
        {"id": "col_oob_006", "c": [0.0, 291.75, 0.0],
         "h": [239.5, 0.25, 199.5], "surface": "concrete", "prio": 0},
    ]
    return items


def _volume(it):
    return (2 * it["h"][0]) * (2 * it["h"][1]) * (2 * it["h"][2])


def resolve_colliders(items):
    """Shrink/drop overlapping AABB colliders so V-09 stays at zero."""
    active = []
    for it in items:
        d = {"id": it["id"], "c": list(it["c"]), "h": list(it["h"]),
             "surface": it.get("surface", "concrete"),
             "prio": int(it.get("prio", 1)), "drop": False}
        active.append(d)
    drops = 0
    for _pass in range(60):
        changed = False
        n = len(active)
        for i in range(n):
            a = active[i]
            if a["drop"]:
                continue
            for j in range(i + 1, n):
                b = active[j]
                if b["drop"]:
                    continue
                ov = []
                hit = True
                for ax in range(3):
                    lo = max(a["c"][ax] - a["h"][ax], b["c"][ax] - b["h"][ax])
                    hi = min(a["c"][ax] + a["h"][ax], b["c"][ax] + b["h"][ax])
                    if hi - lo <= 0.0009:
                        hit = False
                        break
                    ov.append(hi - lo)
                if not hit:
                    continue
                # victim: higher prio number loses; ties -> smaller volume;
                # OOB (prio 0) is never shrunk against non-OOB.
                if a["prio"] == 0 and b["prio"] == 0:
                    continue
                if a["prio"] == 0:
                    victim, other = b, a
                elif b["prio"] == 0:
                    victim, other = a, b
                else:
                    ka = (a["prio"], -_volume(a))
                    kb = (b["prio"], -_volume(b))
                    if ka > kb:
                        victim, other = a, b
                    elif kb > ka:
                        victim, other = b, a
                    else:
                        victim, other = (a, b) if i > j else (b, a)
                ax = min(range(3), key=lambda k: ov[k])
                lo_v = victim["c"][ax] - victim["h"][ax]
                hi_v = victim["c"][ax] + victim["h"][ax]
                lo_o = other["c"][ax] - other["h"][ax]
                hi_o = other["c"][ax] + other["h"][ax]
                if victim["c"][ax] >= other["c"][ax]:
                    new_lo = hi_o + OVERLAP_EPS
                    new_hi = hi_v
                else:
                    new_hi = lo_o - OVERLAP_EPS
                    new_lo = lo_v
                nh = (new_hi - new_lo) * 0.5
                if nh <= 0.02:
                    victim["drop"] = True
                    drops += 1
                else:
                    nc = (new_lo + new_hi) * 0.5
                    victim["c"][ax] = _r(nc, 4)
                    victim["h"][ax] = _r(nh, 4)
                changed = True
        if not changed:
            break
    out = []
    for it in active:
        if it["drop"]:
            continue
        surf = it["surface"]
        if surf not in ("concrete", "metal", "wood", "dirt", "grass",
                        "plastic", "glass", "carpet"):
            surf = "concrete"
        mat = {"surface": surf}
        if surf == "concrete":
            mat["friction"] = 0.7
            mat["restitution"] = 0.15
        elif surf == "metal":
            mat["friction"] = 0.45
            mat["restitution"] = 0.25
        elif surf == "wood":
            mat["friction"] = 0.65
            mat["restitution"] = 0.2
        else:
            mat["friction"] = 0.85
            mat["restitution"] = 0.05
        out.append({
            "id": it["id"],
            "type": "box",
            "transform": {"position": [_r(v, 4) for v in it["c"]]},
            "half_extents": [_r(v, 4) for v in it["h"]],
            "material": mat,
            "flags": ["solid"],
        })
    return out, drops


# --------------------------------------------------------------------------
# spawns / cameras / world / meta
# --------------------------------------------------------------------------

SPAWNS = [
    ("sp_free_start", "freestyle", (0.0, 1.7, 158.0), 0.0),
    ("sp_respawn", "respawn", (0.0, 1.8, 150.0), 0.0),
    ("sp_town", "freestyle", (-105.0, 1.8, 155.0), -25.0),
    ("sp_fuel", "freestyle", (160.0, 1.8, -5.0), 0.0),
    ("sp_boiler", "freestyle", (-50.0, 1.8, -115.0), -90.0),
]

CAMERAS = [
    ("bv3_01_overview", [140.0, 48.0, 195.0], -35.0, -8.4, 100.0),
    ("bv3_02_gate_spawn", [0.0, 3.4, 172.0], 0.0, 1.2, 90.0),
    ("bv3_03_shop_ext", [0.0, 16.0, 68.0], 55.0, -4.0, 95.0),
    ("bv3_04_shop_nave", [-10.0, 6.0, 4.0], 90.0, 1.1, 95.0),
    ("bv3_05_shop_mezzanine", [20.0, 9.0, 30.0], 63.4, 2.0, 95.0),
    ("bv3_06_shop_roof", [30.0, 38.0, 70.0], 8.1, -17.3, 100.0),
    ("bv3_07_boiler_chimney", [-40.0, 24.0, -70.0], -53.1, -1.5, 95.0),
    ("bv3_08_water_tower", [-135.0, 10.0, -25.0], -58.9, -2.0, 95.0),
    ("bv3_09_panel_quarter", [-96.0, 15.0, 166.0], -54.0, -4.0, 95.0),
    ("bv3_10_garages", [-108.0, 6.0, 74.0], -62.0, -2.0, 95.0),
    ("bv3_11_ruins", [118.0, 7.0, 100.0], 99.0, -3.1, 100.0),
    ("bv3_12_fuel_rail", [152.0, 8.0, 12.0], 8.0, -2.0, 95.0),
    ("bv3_13_fence_steppe", [100.0, 12.0, -150.0], 48.0, -7.6, 100.0),
    ("bv3_14_wasteland", [-40.0, 8.0, 70.0], 90.0, -3.2, 100.0),
    ("bv3_15_gate_back", [0.0, 6.0, 125.0], 180.0, -0.6, 90.0),
    ("bv3_16_top_axial", [0.0, 140.0, 195.0], 0.0, -34.7, 100.0),
    # --- 36-shot acceptance set (PO 2027-01-01): aerial, edges, details ---
    ("bv3_17_top_north", [0.0, 150.0, -190.0], 180.0, -38.0, 100.0),
    ("bv3_18_top_nw", [-160.0, 130.0, -130.0], 129.1, -32.3, 100.0),
    ("bv3_19_top_west", [-232.0, 110.0, 0.0], 90.0, -30.0, 100.0),
    ("bv3_20_top_east", [232.0, 110.0, 0.0], -90.0, -30.0, 100.0),
    ("bv3_21_edge_south", [0.0, 14.0, 160.0], 180.0, -2.0, 100.0),
    ("bv3_22_edge_north", [40.0, 14.0, -145.0], 0.0, -2.0, 100.0),
    ("bv3_23_edge_east", [198.0, 16.0, -40.0], 90.0, -3.0, 100.0),
    ("bv3_24_edge_west", [-198.0, 16.0, 40.0], -90.0, -3.0, 100.0),
    ("bv3_25_skyline_se", [180.0, 80.0, 180.0], -45.0, -10.0, 100.0),
    ("bv3_26_shop_east_int", [92.0, 6.0, 4.0], -90.0, 1.2, 95.0),
    ("bv3_27_shop_crane", [46.0, 8.5, -2.0], 108.4, 5.7, 95.0),
    ("bv3_28_shop_gate_north", [40.0, 4.0, -24.0], 0.0, 2.0, 95.0),
    ("bv3_29_boiler_roof", [-102.0, 17.0, -93.0], 0.0, -22.0, 95.0),
    ("bv3_30_settlement_yard", [-140.0, 4.0, 142.0], -74.0, -3.0, 95.0),
    ("bv3_31_signs_detail", [14.0, 2.9, 165.0], 0.0, 2.0, 75.0),
    ("bv3_32_lamp_detail", [-4.0, 4.5, 110.0], -36.3, 21.0, 80.0),
]

# Four extra render-only frames (schema camera_bookmarks maxItems = 32).
# T-016 review: the three terrain frames are eye-level shots ~4 m above
# the local ground just outside the fence (y = steppe_height + 4.0), so
# the low humps/ridges on every side read as a rolling silhouette against
# the overcast sky instead of flattening into a plain from 15+ m up.
EXTRA_SHOTS = [
    ("bv3_33_horizon_south", [-100.0, 7.0, 168.0], 180.0, -1.0, 100.0),
    ("bv3_34_terrain_nw", [-226.0, 6.9, -186.0], -45.0, -1.0, 100.0),
    ("bv3_35_terrain_west", [-236.0, 8.2, 60.0], -90.0, -1.0, 100.0),
    ("bv3_36_terrain_east", [232.0, 7.3, -100.0], 90.0, -1.0, 100.0),
]

I18N = {
    "format_version": "1.0",
    "name_ru": "Завод „Восход“",
    "name_en": "Voskhod Factory",
    "description_ru": (
        "Заброшенный советский завод «Восход» пасмурной осенью: главный "
        "корпус ЦЕХ №1, котельная с 45-метровой трубой, водонапорная башня "
        "Рожновского, рабочий посёлок с панельками, ГСК и автопарк, "
        "складская площадка с контейнерами, склад ГСМ с ж/д тупиком, руины "
        "и завалы, пустырь с теплотрассой и ЛЭП; за высоким деревянным "
        "забором — степь и вышки. Фристайл без таймера."),
    "description_en": (
        "Abandoned Soviet Voskhod factory on an overcast autumn evening: "
        "CEX No.1 main hall, boiler house with a 45 m chimney, Rozhnovsky "
        "water tower, panel-block workers' settlement, garages and motor "
        "pool, container yard, fuel depot with rail siding, ruins and "
        "rubble, wasteland with heat mains and power lines; steppe hills and "
        "watchtowers behind the high wooden fence. Freestyle, no timer."),
}


def build_world():
    return {
        "bounds": {"min": [-240.0, -8.0, -200.0],
                   "max": [240.0, 292.0, 200.0]},
        "geometry_mode": "grid",
        "grid": {"cell_size_m": 24.0, "pvs_mode": "heightfield",
                 "pvs_eye_height_m": 1.5, "pvs_compress": "rle"},
        "sky": {
            "kind": "gradient",
            "zenith_color": [0.1559, 0.1845, 0.2159],
            "horizon_color": [0.3231, 0.3515, 0.3663],
            "ground_color": [0.0931, 0.0976, 0.0782],
            "sun": {
                "direction": [0.280, 0.429, 0.859],
                "color": [0.6445, 0.6654, 0.6867],
                "intensity": 1.25,
                "angular_radius_deg": 1.0,
                "disc": False,
            },
            "clouds": {"coverage": 0.85, "scale": 1.8, "speed_m_s": 2.0,
                       "height_m": 700.0},
            "stars": False,
        },
        "fog": {
            # T-016 review (horizon slit): the fog colour matches what
            # shaders/src/sky.glsl shows just above the horizon
            # (mix(horizon, zenith, sqrt(0.5)) = horizon*0.2929 +
            # zenith*0.7071) so the fully fogged far terrain dissolves into
            # the sky instead of cutting a light horizontal band.
            "mode": "linear", "start_m": 85.0, "end_m": 540.0,
            "color": [0.2049, 0.2334, 0.2599], "density": 0.0028,
            "height_falloff": 0.12, "ground_z": 0.0,
        },
        "ambient": {"color": [0.1470, 0.1714, 0.1981], "intensity": 1.35},
        # schema minimum for the world default is 4.0; ground slabs override
        # luxels_per_meter=2.0 per surface (T-010 bake budget).
        "lightmap": {
            "page_size": 512, "format": "rgb565", "max_pages": 8,
            "default_luxels_per_meter": 4.0, "overbright_scale": 1.7,
            "bounce": 1,
        },
        "detail_props": {"enabled": False},
        "wind_volumes": [],
        "out_of_bounds": {
            "enabled": True, "hard_wall": True,
            "warning_distance_m": 8.0, "respawn_after_s": 7.0,
            "respawn_point": "sp_respawn",
            "warning_message_key": "oob.return_to_bounds",
        },
    }


def build_meta():
    return {
        "id": LEVEL_ID,
        "name": "Bando V3: Zavod Voskhod",
        "mode": "freestyle",
        "author": "Dev-H/Dev-D content team",
        "license": "CC0-1.0",
        "description": (
            "Post-Soviet abandoned Voskhod factory on an overcast autumn "
            "evening: CEX No.1 assembly hall, boiler house with a 45 m "
            "chimney, Rozhnovsky water tower, panel-block settlement, "
            "garages and motor pool, container yard, fuel depot with rail "
            "siding, ruins, wasteland and steppe behind a high wooden "
            "fence. Freestyle, no timer."),
        "created": "2027-01-01",
        "modified": "2027-01-01",
        "difficulty": 3,
        "tags": ["freestyle", "bando", "industrial", "soviet",
                 "post-soviet", "overcast", "autumn", "large", "nemotron"],
        "class": "5inch_freestyle",
        "preview_camera": {
            "position": [140.0, 48.0, 195.0],
            "yaw_deg": -35.0,
            "pitch_deg": -8.4,
            "fov_h_deg": 100.0,
            "cam_tilt_deg": 0.0,
        },
        "build": {
            "lightmap_quality": "normal",
            "bake_bounce": 1,
            "detail_props": False,
            "merge_static_props": False,
        },
    }


def build_spawns():
    out = []
    for (sid, kind, pos, yaw) in SPAWNS:
        out.append({
            "id": sid,
            "transform": {
                "position": [_r(v) for v in pos],
                "rotation": [round(float(v), 7) for v in B.yaw_quat(yaw)],
            },
            "kind": kind,
            "drone_class": "5inch_freestyle",
            "clearance_check": True,
        })
    return out


def build_cameras():
    out = []
    for (name, pos, yaw, pitch, fov) in CAMERAS:
        out.append({
            "name": name,
            "pose": {
                "position": [_r(v) for v in pos],
                "yaw_deg": yaw,
                "pitch_deg": pitch,
                "fov_h_deg": fov,
                "cam_tilt_deg": 0.0,
            },
        })
    return out


def build_level():
    g = bv3_art.build_geo()
    static = bv3_art.world_entries(g) + ground_entries()
    static.sort(key=lambda e: e["id"])
    props = bv3_art.build_props()
    raw_cols = oob_colliders() + bv3_art.build_colliders()
    colliders, drops = resolve_colliders(raw_cols)
    level = {
        "format_version": "1.1",
        "meta": build_meta(),
        "world": build_world(),
        "static_geometry": static,
        "props": props,
        "gates": [],
        "checkpoints": [],
        "spawn_points": build_spawns(),
        "triggers": [],
        "colliders": colliders,
        "audio_emitters": [],
        "race": {},
        "editor_hints": {
            "grid_m": 2.0,
            "snap_m": 0.25,
            "notes": ("bando_v3 «Завод „Восход“»: 13 зон, 32 камеры приёмки "
                      "bv3_01..bv3_32 (плюс 4 доп. кадра bv3_33..36 в "
                      "README), ЦЕХ №1 в (40,0,4), забор x=±210 z=±170, "
                      "terrain до +580 м за bounds."),
            "camera_bookmarks": build_cameras(),
        },
    }
    stats = {
        "static": len(static),
        "props": len(props),
        "colliders": len(colliders),
        "collider_drops": drops,
        "art_buckets": sum(1 for (m, k) in g.buckets.keys()
                           if g.buckets[(m, k)]),
        "art_tris": g.tri_count(),
        "model_tris": sum(g.model_tris.values()),
    }
    return level, stats


def self_check(level, stats):
    problems = []
    bmin = level["world"]["bounds"]["min"]
    bmax = level["world"]["bounds"]["max"]
    margin = 8.0
    # spawn clearance vs colliders
    for sp in level["spawn_points"]:
        p = sp["transform"]["position"]
        for c in level["colliders"]:
            cc = c["transform"]["position"]
            h = c["half_extents"]
            dx = max(abs(p[0] - cc[0]) - h[0], 0.0)
            dy = max(abs(p[1] - cc[1]) - h[1], 0.0)
            dz = max(abs(p[2] - cc[2]) - h[2], 0.0)
            d = math.sqrt(dx * dx + dy * dy + dz * dz)
            if d <= 0.16 + 1e-6:
                problems.append("spawn %s too close to collider %s (%.3f m)"
                                % (sp["id"], c["id"], d))
    # V-04 bounds on all explicit positions
    def chk(label, pos):
        for ax in range(3):
            if not (bmin[ax] - margin - 1e-6 <= pos[ax]
                    <= bmax[ax] + margin + 1e-6):
                problems.append("%s coord %s outside bounds+margin"
                                % (label, pos[ax]))
    for sp in level["spawn_points"]:
        chk("spawn " + sp["id"], sp["transform"]["position"])
    for pr in level["props"]:
        chk("prop " + pr["id"], pr["transform"]["position"])
    for cm in level["editor_hints"]["camera_bookmarks"]:
        chk("camera " + cm["name"], cm["pose"]["position"])
    # unique ids
    for section in ("static_geometry", "props", "colliders"):
        ids = [e["id"] for e in level[section]]
        if len(ids) != len(set(ids)):
            problems.append("duplicate ids in %s" % section)
    return problems


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", default=str(HERE / "level.json"))
    ap.add_argument("--i18n-out", default=str(HERE / "level.i18n.json"))
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()

    emit_gen_specs()
    level, stats = build_level()
    Path(args.out).write_text(
        json.dumps(level, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8", newline="\n")
    Path(args.i18n_out).write_text(
        json.dumps(I18N, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8", newline="\n")
    print("build_level: wrote %s" % args.out)
    print("  static=%d props=%d colliders=%d (dropped=%d) "
          "art_buckets=%d art_tris=%d model_tris=%d" % (
              stats["static"], stats["props"], stats["colliders"],
              stats["collider_drops"], stats["art_buckets"],
              stats["art_tris"], stats["model_tris"]))
    if args.check:
        problems = self_check(level, stats)
        if problems:
            print("  SELF-CHECK PROBLEMS:")
            for p in problems:
                print("   ", p)
            raise SystemExit(1)
        print("  self-check: OK")


if __name__ == "__main__":
    main()
