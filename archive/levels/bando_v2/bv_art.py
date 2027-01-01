# SPDX-License-Identifier: MIT
"""bv_art.py - T-006b bando_v2 final art aggregator (geometry + hero props).

World geometry is merged per (zone, material) into static SURF buckets that
``build_art_assets.py`` imports as ``levels/bando_v2/art/*.mtmesh``.
Hero models from T-005a/T-005b (built .mtmesh) are referenced as PROP
instances with explicit transforms; repeated small models (containers,
lamps, towers, masts) are merged into the world chunks.
"""
from __future__ import annotations

import bv_art_base as B
from bv_art_base import (GeoBuilder, MAT_SPECS, material, mesh_ref, tile_of,
                         yaw_quat)
from bv_art_zones_a import z01, z02, z03, z04, z05, z06, z07
from bv_art_zones_b import (z08, z09, z10, z11, z12, z13, z14, fx,
                            TOWERS, MASTS, GATES, Z13_CONTAINERS)

CUSTOM = "mesh://levels/bando_v2/custom/%s.mtmesh"
CC0 = "mesh://levels/bando_v2/cc0/%s/%s.mtmesh"


def prop(pid, mesh, mat_key, pos, yaw=0.0, scale=None):
    tr = {"position": [round(float(v), 4) for v in pos],
          "rotation": [round(float(v), 7) for v in yaw_quat(yaw)]}
    if scale is not None:
        tr["scale"] = [round(float(v), 5) for v in scale]
    return {
        "id": pid,
        "mesh": mesh,
        "material": material(mat_key),
        "transform": tr,
        "static": True,
        "shadow": "none",
        "collider": {"type": "none"},
    }


def _custom(pid, asset_id, part, mat_key, pos, yaw=0.0, scale=None):
    mesh = CUSTOM % ("%s__%s" % (asset_id, part))
    return prop(pid, mesh, mat_key, pos, yaw=yaw, scale=scale)


def _cc0(pid, asset_id, part, mat_key, pos, yaw=0.0, scale=None):
    mesh = CC0 % (asset_id, "%s__%s" % (asset_id, part))
    return prop(pid, mesh, mat_key, pos, yaw=yaw, scale=scale)


def build_props():
    P = []

    # ---- custom hero models (T-005b built .mtmesh) ----------------------
    # Z01 club props (individual groups at their own origins).
    P += [
        _custom("pr_club_barrel_stove", "bv_club_props", "barrel_stove",
                "flat_rust", (-30.0, 0.0, 64.0), yaw=0),
        _custom("pr_club_barrel_fire", "bv_club_props", "barrel_fire",
                "em_fire", (-30.0, 0.0, 64.0), yaw=0),
        _custom("pr_club_workbench", "bv_club_props", "workbench",
                "wood_old", (-36.0, 0.0, 66.0), yaw=0),
        _custom("pr_club_workbench_frame", "bv_club_props", "workbench_frame",
                "flat_steel", (-36.0, 0.0, 66.0), yaw=0),
        _custom("pr_club_toolbox", "bv_club_props", "toolbox",
                "flat_red", (-36.0, 0.0, 66.0), yaw=0),
        _custom("pr_club_bench", "bv_club_props", "bench",
                "wood_old", (12.0, 0.0, 76.0), yaw=0),
        _custom("pr_club_table", "bv_club_props", "table",
                "wood_old", (-8.0, 0.0, 70.0), yaw=0),
        _custom("pr_club_flagpole", "bv_club_props", "flagpole",
                "flat_steel", (10.0, 0.0, 56.0), yaw=0),
        _custom("pr_club_flag", "bv_club_props", "flag",
                "flat_red", (10.0, 0.0, 56.0), yaw=0),
        _custom("pr_club_flagpole2", "bv_club_props", "flagpole",
                "flat_steel", (-42.0, 0.0, 88.0), yaw=0),
        _custom("pr_club_flag2", "bv_club_props", "flag",
                "flat_red", (-42.0, 0.0, 88.0), yaw=0),
        _custom("pr_club_antenna_mast", "bv_club_props", "antenna_mast",
                "flat_steel", (-24.0, 3.5, 58.0), yaw=0),
        _custom("pr_club_antenna_beacon", "bv_club_props", "antenna_beacon",
                "em_red", (-24.0, 3.5, 58.0), yaw=0),
    ]
    # Z01 string lights (poles + cables + bulbs + halo cards, one instance).
    for part, mk in (("poles", "flat_steel"), ("pole_footings", "flat_concrete"),
                     ("cables", "flat_cable"), ("bulbs", "bulb_warm"),
                     ("halo_quads", "glow_warm")):
        P.append(_custom("pr_string_" + part, "bv_string_lights", part, mk,
                         (-6.0, 0.0, 72.0), yaw=0))
    # Z01 neon signs (3 panels; text/tube parts per panel).
    sign_parts = (
        ("node9_panel", "flat_dark", (-20.0, 4.4, 59.75), 180.0),
        ("node9_text", "em_neon_magenta", (-20.0, 4.4, 59.75), 180.0),
        ("node9_tube", "em_neon_cyan", (-20.0, 4.4, 59.75), 180.0),
        ("shop03_panel", "flat_dark", (75.0, 10.4, -31.48), 180.0),
        ("shop03_text", "em_neon_cyan", (75.0, 10.4, -31.48), 180.0),
        ("shop03_tube", "em_neon_magenta", (75.0, 10.4, -31.48), 180.0),
        ("open_panel", "flat_dark", (-22.0, 2.55, 59.72), 180.0),
        ("open_text", "em_neon_warm", (-22.0, 2.55, 59.72), 180.0),
        ("open_tube", "em_neon_magenta", (-22.0, 2.55, 59.72), 180.0),
    )
    for part, mk, pos, yw in sign_parts:
        P.append(_custom("pr_sign_" + part, "bv_neon_signs", part, mk, pos, yaw=yw))
    # Z02 overhead crane (CC0, scaled to span 60 m; beam top ~y13).
    P += [
        _cc0("pr_overhead_crane", "ph_overhead_crane", "overhead_crane",
             "flat_crane", (-70.0, 6.8, -55.0), scale=(4.8, 1.2, 1.2)),
        _cc0("pr_overhead_crane_trim", "ph_overhead_crane",
             "overhead_crane_trim", "flat_steel", (-70.0, 6.8, -55.0),
             scale=(4.8, 1.2, 1.2)),
    ]
    # Z02 fire escape against the east inner wall.
    P.append(_cc0("pr_fire_escape_a", "g3d_fire_escape",
                  "fire-escape_body_pbr", "flat_steel",
                  (-35.4, 0.0, -70.0), yaw=90.0))
    # Z04 tower crane (6 parts, mast base at (155,0,-100), jib west).
    crane_parts = (
        ("crane_structure", "flat_crane"),
        ("crane_steel", "flat_steel"),
        ("concrete_weights", "flat_concrete"),
        ("cab_glass", "flat_glass"),
        ("cable_hook", "flat_cable"),
        ("beacons", "em_red"),
    )
    for part, mk in crane_parts:
        P.append(_custom("pr_crane_" + part, "bv_tower_crane_112", part, mk,
                         (155.0, 0.0, -100.0), yaw=180.0))
    # Z04 site office, cable reel (CC0).
    P += [
        _cc0("pr_site_office_body", "g3d_site_office", "site-office_body_pbr",
             "flat_booth", (138.0, 0.0, -86.0)),
        _cc0("pr_site_office_door", "g3d_site_office", "site-office_door_pbr",
             "flat_steel", (138.0, 0.0, -86.0)),
        _cc0("pr_cable_reel_body", "g3d_cable_reel", "cable-reel_body_pbr",
             "wood_old", (140.0, 0.0, -118.0), yaw=20.0),
        _cc0("pr_cable_reel_spool", "g3d_cable_reel", "cable-reel_spool_pbr",
             "flat_steel", (140.0, 0.0, -118.0), yaw=20.0),
    ]
    # Z05 gantry crane (4 parts).
    for part, mk in (("gantry_structure", "flat_crane"),
                     ("gantry_steel", "flat_steel"),
                     ("gantry_cab_glass", "flat_glass"),
                     ("hoist_cable", "flat_cable")):
        P.append(_custom("pr_gantry_" + part, "bv_gantry_crane", part, mk,
                         (-150.0, 0.0, 42.0), yaw=0.0))
    # Z01 club CC0 furniture and Z11 roller shutter (CC0).
    P += [
        _cc0("pr_sofa_a", "ph_chinese_sofa", "chinese_sofa", "flat_maroon",
             (-27.0, 0.0, 66.5), yaw=15.0),
        _cc0("pr_sofa_b", "ph_chinese_sofa", "chinese_sofa", "flat_maroon",
             (-30.5, 0.0, 69.0), yaw=-20.0),
        _cc0("pr_cc0_table", "ph_wooden_table", "wooden_table_02", "wood_old",
             (-28.0, 0.0, 67.5), yaw=10.0),
        _cc0("pr_chair_a", "ph_wooden_chair", "painted_wooden_chair_01",
             "wood_old", (-29.6, 0.0, 65.8), yaw=-30.0),
        _cc0("pr_chair_b", "ph_wooden_chair", "painted_wooden_chair_01",
             "wood_old", (-26.4, 0.0, 68.1), yaw=160.0),
        _cc0("pr_boombox", "ph_boombox", "boombox", "flat_steel",
             (-8.0, 0.81, 70.0), yaw=10.0),
        _cc0("pr_boombox_speakers", "ph_boombox", "boombox_speakers",
             "flat_dark", (-8.0, 0.81, 70.0), yaw=10.0),
        _cc0("pr_tv", "ph_television", "television_01", "flat_dark",
             (16.0, 0.999, 94.0), yaw=0.0),
        _cc0("pr_toolbox", "ph_toolbox", "metal_toolbox", "flat_red",
             (-36.0, 0.98, 66.0), yaw=0.0),
        _cc0("pr_barrel_stove", "ph_barrel_stove", "barrel_stove",
             "flat_rust", (0.0, 0.0, 79.0), yaw=0.0),
        _cc0("pr_crate_club", "ph_wooden_crate", "wooden_crate_01",
             "wood_old", (16.0, 0.0, 94.0), yaw=20.0, scale=(1.3, 2.8, 1.3)),
        _cc0("pr_roller_door", "ph_rollershutter_door", "rollershutter_door",
             "shutter", (-123.2, 2.4, 87.28), yaw=0.0,
             scale=(1.43, 0.62, 1.0)),
        _cc0("pr_roller_door_graffiti", "ph_rollershutter_door",
             "rollershutter_door_graffiti", "flat_steel",
             (-123.2, 2.4, 87.28), yaw=0.0, scale=(1.43, 0.62, 1.0)),
    ]
    # Z04 crane beacon halos use the custom bv_glow_cross_unit mesh.
    for i, (bx, by, bz) in enumerate(((173.0, 107.97, -100.0),
                                      (155.0, 112.36, -100.0),
                                      (89.0, 108.28, -100.0))):
        P.append(_custom("pr_crane_beacon_halo_%d" % i,
                         "bv_glow_cross_unit", "glow_cross", "glow_red",
                         (bx, by, bz), yaw=0.0, scale=(1.7, 1.7, 1.7)))
    return P


def build_geo():
    g = GeoBuilder()
    z01(g); z02(g); z03(g); z04(g); z05(g); z06(g); z07(g)
    z08(g); z09(g); z10(g); z11(g); z12(g); z13(g); z14(g)
    fx(g)
    return g


def world_entries(g=None):
    """Return sorted static_geometry entries for all merged world buckets."""
    if g is None:
        g = build_geo()
    entries = []
    for mesh, mat_key in sorted(g.buckets.keys()):
        if not g.buckets[(mesh, mat_key)]:
            continue
        sp = MAT_SPECS[mat_key]
        is_light = bool(sp.get("bake"))
        entry = {
            "id": "sg_%s_%s" % (mesh, mat_key),
            "mesh": mesh_ref(mesh, mat_key),
            "material": material(mat_key),
            "transform": {"position": [0.0, 0.0, 0.0]},
            "collision": "none",
            "flags": [],
        }
        if is_light:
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
