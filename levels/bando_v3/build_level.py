#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""build_level.py - T-012 deterministic level generator for bando_v3.

Generates:
  * T-017: no flat ground partition / gen specs any more - the interior
    ground is built by bv3_ground.build_ground() into the art buckets
    (adaptive heightfield mesh, vertexlit gv_* materials);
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

LEVEL_ID = "bando_v3"
GEN_DIR = HERE / "gen"
OVERLAP_EPS = 0.003


def _r(v, n=4):
    return round(float(v), n)


# --------------------------------------------------------------------------
# ground -> planar partition -> gen specs + static_geometry entries
# --------------------------------------------------------------------------

GEN_DIR = HERE / "gen"
BAKE_PADS = [
    ("pad0", "ground_concrete", -120.0, -108.0, 36.0, 10.0, 8.0),
]


def emit_gen_specs():
    GEN_DIR.mkdir(parents=True, exist_ok=True)
    for old in GEN_DIR.glob("ground_*.mesh.gen.json"):
        old.unlink()
    for i, (name, key, x0, z0, w, d, tile) in enumerate(BAKE_PADS):
        spec = {
            "schema": "mt_meshgen-1.0",
            "id": "levels/bando_v3/ground/%s" % name,
            "type": "terrain",
            "seed": 12100 + i,
            "lod": 1,
            "params": {
                "origin_m": [x0, z0],
                "size_m": [w, d],
                "base_y_m": 0.0,
                "amp_m": 0.0,
                "cells": [1, 1],
                "tile_m": tile,
            },
            "vertex_format": "world",
        }
        path = GEN_DIR / ("ground_%s.mesh.gen.json" % name)
        path.write_text(json.dumps(spec, indent=2, sort_keys=True) + "\n",
                        encoding="utf-8", newline="\n")


def ground_entries():
    out = []
    for (name, key, x0, z0, w, d, _tile) in BAKE_PADS:
        mat = dict(B.material(key))
        mat["id"] = "mat://bv3/gw_%s" % key
        mat["uv_scale"] = [1.0, 1.0]
        out.append({
            "id": "sg_ground_%s" % name,
            "mesh": "mesh://levels/bando_v3/ground/%s.mtmesh" % name,
            "material": mat,
            "transform": {"position": [0.0, 0.0, 0.0]},
            "lightmap": {"mode": "bake", "luxels_per_meter": 2.0,
                         "cast_shadow": True, "receive_shadow": True},
            "collision": "none",
            "flags": [],
        })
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
# T-017 review: the three terrain frames are eye-level shots from just
# inside the fence looking outward at the high outer ridges on every side
# (y ~4-4.5 m above the gentle inner ground), so the rolling skyline reads
# clearly against the overcast sky instead of a bare outer plain.
EXTRA_SHOTS = [
    ("bv3_33_horizon_south", [-100.0, 7.0, 168.0], 180.0, -1.0, 100.0),
    ("bv3_34_terrain_nw", [-170.0, 4.0, -140.0], 50.0, -2.0, 100.0),
    ("bv3_35_terrain_west", [-190.0, 4.5, 60.0], 90.0, -1.0, 100.0),
    ("bv3_36_terrain_east", [190.0, 4.5, -100.0], -90.0, -1.0, 100.0),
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
            "zenith_color": [0.2150, 0.2500, 0.2900],
            "horizon_color": [0.4300, 0.4600, 0.4700],
            "ground_color": [0.1250, 0.1300, 0.1050],
            "sun": {
                "direction": [0.280, 0.429, 0.859],
                "color": [0.7800, 0.8000, 0.8200],
                "intensity": 1.75,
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
            "mode": "linear", "start_m": 110.0, "end_m": 660.0,
            "color": [0.2779, 0.3115, 0.3428], "density": 0.0022,
            "height_falloff": 0.12, "ground_z": 0.0,
        },
        "ambient": {"color": [0.2150, 0.2450, 0.2750], "intensity": 1.95},
        # schema minimum for the world default is 4.0; ground slabs override
        # luxels_per_meter=2.0 per surface (T-010 bake budget).
        "lightmap": {
            "page_size": 512, "format": "rgb565", "max_pages": 8,
            "default_luxels_per_meter": 4.0, "overbright_scale": 2.0,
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
