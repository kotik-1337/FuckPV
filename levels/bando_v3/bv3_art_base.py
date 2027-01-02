# SPDX-License-Identifier: MIT
"""bv3_art_base.py - bando_v3 world-art materials, mesh builder and merges (T-011).

Base version for T-012: muted post-Soviet palette (palette.md), materials
bound to the 50 bv3 texture slots, a deterministic GeoBuilder for merged
world-space meshes, and helpers to merge custom/CC0 neutral sources into
world buckets.  stdlib only; no Blender.
"""
from __future__ import annotations

import math
from pathlib import Path

HERE = Path(__file__).resolve().parent          # levels/bando_v3
SRC_CC0 = HERE / "src" / "cc0"
SRC_CUSTOM = HERE / "src" / "custom"
TEX = "tex://levels/bando_v3/%s.mttex"


def _srgb_to_linear(v: float) -> float:
    v = max(0.0, min(1.0, float(v)))
    return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4


def lin(hex_color: str):
    s = hex_color.lstrip("#")
    return [round(_srgb_to_linear(int(s[i:i + 2], 16) / 255.0), 4)
            for i in (0, 2, 4)] + [1.0]


# Muted palette linear tints (palette.md).  Texture slots use 0.85..1.05.
MAT_SPECS = {
    # ---- baked ground / terrain (lightmap class 0) ----------------------
    "ground_dirt": dict(variant="lightmap", tex="bv3_dirt",
                        tint=[1.04, 0.99, 0.91, 1.0], tile=9.0,
                        uv_scale=[52.5, 40.0], detail=True, bake=True),
    "ground_asphalt": dict(variant="lightmap", tex="bv3_asphalt_cracked",
                           tint=[1.20, 1.20, 1.17, 1.0], tile=9.0,
                           uv_scale=[42.0, 32.0], detail=True, bake=True),
    "ground_asphalt_old": dict(variant="lightmap", tex="bv3_asphalt_old",
                               tint=[1.20, 1.20, 1.17, 1.0], tile=9.0,
                               uv_scale=[42.0, 32.0], detail=True, bake=True),
    "ground_asphalt_patch": dict(variant="lightmap", tex="bv3_asphalt_patch",
                                 tint=[1.14, 1.14, 1.12, 1.0], tile=9.0,
                                 uv_scale=[42.0, 32.0], detail=True, bake=True),
    "ground_concrete": dict(variant="lightmap", tex="bv3_concrete_floor",
                            tint=[1.05, 1.05, 1.02, 1.0], tile=8.0,
                            uv_scale=[52.5, 40.0], detail=True, bake=True),
    "ground_gravel": dict(variant="lightmap", tex="bv3_gravel",
                          tint=[1.10, 1.08, 1.02, 1.0], tile=7.0,
                          uv_scale=[64.0, 48.0], detail=True, bake=True),
    "ground_dirt_grass": dict(variant="lightmap", tex="bv3_dirt_grass",
                              tint=[1.02, 0.97, 0.86, 1.0], tile=10.0,
                              uv_scale=[52.5, 40.0], detail=True, bake=True),
    "ground_grass_dry": dict(variant="lightmap", tex="bv3_grass_dry",
                             tint=[1.02, 0.97, 0.85, 1.0], tile=9.0,
                             uv_scale=[52.5, 40.0], detail=True, bake=True),
    "ground_rail": dict(variant="lightmap", tex="bv3_rail",
                        tint=[1.0, 1.0, 1.0, 1.0], tile=3.0,
                        uv_scale=[8.0, 4.0], detail=True, bake=True),
    # T-017: interior ground is a non-planar heightfield -> vertexlit (no
    # planar lightmap chart can fit it); textures/tints reused from ground_*.
    # T-020: larger tiles + warped UVs + stationary low-contrast textures
    # (see bv3_ground._uv_warp / gen_bv3_textures) kill the 9-10 m ground
    # wallpaper; muted tints keep dry grass olive-brown, never yellow-green.
    "gv_dirt": dict(tex="bv3_dirt", tint=[1.04, 1.00, 0.90, 1.0], tile=15.0),
    "gv_dirt_grass": dict(tex="bv3_dirt_grass", tint=[1.00, 0.98, 0.87, 1.0], tile=16.0),
    "gv_grass_dry": dict(tex="bv3_grass_dry", tint=[0.98, 0.95, 0.82, 1.0], tile=15.0),
    "gv_asphalt": dict(tex="bv3_asphalt_cracked", tint=[1.14, 1.14, 1.11, 1.0], tile=14.0),
    "gv_asphalt_old": dict(tex="bv3_asphalt_old", tint=[1.14, 1.14, 1.11, 1.0], tile=14.0),
    "gv_asphalt_patch": dict(tex="bv3_asphalt_patch", tint=[1.08, 1.08, 1.06, 1.0], tile=13.0),
    "gv_concrete": dict(tex="bv3_concrete_floor", tint=[1.05, 1.02, 0.93, 1.0], tile=12.0),
    "gv_gravel": dict(tex="bv3_gravel", tint=[1.08, 1.06, 1.00, 1.0], tile=9.0),
    # steppe hills are non-planar -> vertexlit (no single planar LM chart);
    # T-020 review: 84 m warped tile + stronger multi-scale per-vertex ca
    # patches, browner/more muted olive tint so slopes read as terrain.
    "steppe": dict(tex="bv3_steppe",
                   tint=[0.79, 0.75, 0.61, 1.0], tile=84.0, detail=True),
    # ---- textured surfaces (muted, 0.85..1.05 tint) ---------------------
    "mat_concrete": dict(tex="bv3_concrete_wall", tint=[0.78, 0.78, 0.75, 1.0], tile=6.0),
    "mat_concrete_light": dict(tex="bv3_concrete_wall_b", tint=[0.82, 0.82, 0.79, 1.0], tile=6.0),
    "mat_concrete_dark": dict(tex="bv3_concrete_wall_c", tint=[0.82, 0.81, 0.78, 1.0], tile=6.0),
    "mat_concrete_floor": dict(tex="bv3_concrete_floor", tint=[0.80, 0.80, 0.77, 1.0], tile=7.0),
    "mat_concrete_block": dict(tex="bv3_concrete_block", tint=[0.80, 0.80, 0.77, 1.0], tile=2.5),
    # T-020 review: CC0 road barriers took the pale mat_concrete and read as
    # bright white slabs on the entrance road; darker weathered concrete.
    "mat_concrete_barrier": dict(tex="bv3_concrete_wall_c", tint=[0.52, 0.50, 0.46, 1.0], tile=3.0),
    "mat_brick": dict(tex="bv3_brick_old", tint=[1.0, 0.98, 0.96, 1.0], tile=4.5),
    "mat_brick_light": dict(tex="bv3_brick_old_b", tint=[1.0, 0.98, 0.96, 1.0], tile=4.5),
    "mat_brick_soot": dict(tex="bv3_brick_soot", tint=[0.96, 0.94, 0.92, 1.0], tile=4.5),
    "mat_asphalt": dict(tex="bv3_asphalt_old", tint=[1.0, 1.0, 1.0, 1.0], tile=7.0),
    "mat_dirt": dict(tex="bv3_dirt", tint=[1.0, 1.0, 1.0, 1.0], tile=8.0),
    "mat_grass_dry": dict(tex="bv3_grass_dry", tint=[1.0, 1.0, 1.0, 1.0], tile=8.0),
    "mat_wood_fence": dict(tex="bv3_fence_wood", tint=[0.70, 0.67, 0.62, 1.0], tile=8.0),
    "mat_wood_fence_b": dict(tex="bv3_fence_wood_b", tint=[0.68, 0.65, 0.61, 1.0], tile=8.0),
    "mat_wood_grey": dict(tex="bv3_wood_old", tint=[0.98, 0.96, 0.92, 1.0], tile=3.0),
    "mat_wood_dark": dict(tex="bv3_wood_old", tint=[0.50, 0.46, 0.40, 1.0], tile=3.0),
    "mat_metal": dict(tex="bv3_metal_plate", tint=[0.86, 0.90, 0.94, 1.0], tile=3.0),
    "mat_metal_light": dict(tex="bv3_metal_plate", tint=[1.05, 1.05, 1.05, 1.0], tile=3.0),
    "mat_metal_dark": dict(tex="bv3_metal_plate", tint=[0.58, 0.62, 0.66, 1.0], tile=3.0),
    "mat_roof_rust": dict(tex="bv3_roof_rust", tint=[1.0, 1.0, 1.0, 1.0], tile=6.0),
    "mat_roof_metal": dict(tex="bv3_roof_rust", tint=[0.86, 0.90, 0.94, 1.0], tile=6.0),
    "mat_rust": dict(tex="bv3_rust", tint=[0.78, 0.76, 0.72, 1.0], tile=3.0),
    "mat_rust_light": dict(tex="bv3_rust", tint=[0.86, 0.81, 0.73, 1.0], tile=3.0),
    # T-020: dumpsters/gates rendered as bright mint cubes (A-15/B-09/D-15);
    # muted faded Soviet green-grey tint instead of full-bright texture.
    "mat_paint_green": dict(tex="bv3_peeled_paint_green", tint=[0.46, 0.48, 0.45, 1.0], tile=3.0),
    "mat_paint_blue": dict(tex="bv3_peeled_paint_blue", tint=[0.62, 0.66, 0.68, 1.0], tile=3.0),
    "mat_paint_yellow": dict(tex="bv3_peeled_paint_yellow", tint=[1.0, 1.0, 1.0, 1.0], tile=3.0),
    "mat_paint_red": dict(tex="bv3_detail_noise", tint=lin("#8f3d32"), tile=2.5),
    "mat_paint_white": dict(tex="bv3_detail_noise", tint=lin("#c4c1b2"), tile=2.5),
    "mat_corr_rust": dict(tex="bv3_corr_rust", tint=[1.0, 1.0, 1.0, 1.0], tile=6.0),
    "mat_corr_teal_faded": dict(tex="bv3_corr_teal_faded", tint=[1.0, 1.0, 1.0, 1.0], tile=6.0),
    "mat_corr_green_faded": dict(tex="bv3_corr_green_faded", tint=[1.0, 1.0, 1.0, 1.0], tile=6.0),
    "mat_slate": dict(tex="bv3_slate", tint=[1.0, 1.0, 1.0, 1.0], tile=4.5),
    "mat_glass_dark": dict(tex="bv3_glass_broken", tint=[0.62, 0.66, 0.70, 1.0], tile=2.5),
    # T-023: Soviet glass-block wall (8x8 blocks, 2 m tile, green-grey ribbed glass)
    "mat_glass_blocks": dict(tex="bv3_glass_blocks", tint=[0.94, 0.98, 0.96, 1.0], tile=2.0),
    "mat_roof_bitumen": dict(tex="bv3_roof_bitumen", tint=[1.0, 1.0, 1.0, 1.0], tile=5.0),
    "mat_car_rust": dict(tex="bv3_rust", tint=[0.60, 0.58, 0.55, 1.0], tile=3.0),
    # CC0 Grab3D "rusty car": its own baked colour atlas (body paint, glass,
    # tyres, chrome) rather than tiling the generic bv3 rust texture.
    "mat_car_paint": dict(tex="bv3_car_paint", tint=[1.0, 1.0, 1.0, 1.0], tile=1.0),
    "mat_rubber": dict(tex="bv3_detail_noise", tint=lin("#1c1d1e"), tile=1.5),
    "mat_puddle": dict(tex="bv3_detail_noise", tint=lin("#2f3a3d"), tile=2.0),
    "mat_plain_dark": dict(tex="bv3_detail_noise", tint=lin("#4a5052"), tile=1.5),
    "mat_plain_white": dict(tex="bv3_detail_noise", tint=lin("#c9c6b8"), tile=1.5),
    # T-020: coal heaps were flat near-black blobs (C-24); use mottled dark
    # gravel texture instead.  Trash-bag canvas is a muted warm sack grey,
    # not mint/teal (A-15/B-09/D-15).
    "mat_coal": dict(tex="bv3_gravel", tint=[0.52, 0.52, 0.55, 1.0], tile=1.6),
    "mat_canvas": dict(tex="bv3_detail_noise", tint=lin("#787468"), tile=2.0),
    "mat_water_tank": dict(tex="bv3_corr_rust", tint=[0.95, 0.93, 0.90, 1.0], tile=3.0),
    # ---- signs (research 18 palette; non-emissive, red accent only) ------
    "mat_sign_white": dict(tex="bv3_detail_noise", tint=lin("#d8d4c4"),
                           tile=1.0),
    "mat_sign_yellow": dict(tex="bv3_detail_noise", tint=lin("#c9a646"),
                            tile=1.0),
    "mat_sign_dark": dict(tex="bv3_detail_noise", tint=lin("#2e3536"), tile=1.0),
    "mat_sign_white_lit": dict(tex="bv3_detail_noise",
                               tint=lin("#d8d4c4"), tile=1.0),
    "mat_sign_yellow_lit": dict(tex="bv3_detail_noise",
                                tint=lin("#c9a646"), tile=1.0),
    # ---- lamps / beacons / glow -----------------------------------------
    "mat_sodium_lamp": dict(variant="emissive", tex="bv3_detail_noise",
                            tint=lin("#ffb45a"), emissive=2.3, tile=1.0),
    "mat_cold_lamp": dict(variant="emissive", tex="bv3_detail_noise",
                          tint=lin("#cfe0ea"), emissive=1.8, tile=1.0),
    # unlit dark red lens: the level is an overcast dusk scene, beacons are
    # dead (no red glow / flashing; PO T-016).
    "mat_beacon_red": dict(tex="bv3_detail_noise", tint=lin("#3f4548"),
                           tile=1.0),
    "mat_glow_warm": dict(variant="glow", tex="bv3_glow_radial",
                          tint=lin("#ffb45a"), emissive=1.7, tile=1.0),
    "mat_glow_cold": dict(variant="glow", tex="bv3_glow_radial",
                          tint=lin("#cfe0ea"), emissive=1.5, tile=1.0),
    "mat_window_lit": dict(variant="emissive", tex="bv3_detail_noise",
                           tint=lin("#c89a63"), emissive=0.78, tile=1.5),
    "mat_glow_red": dict(variant="glow", tex="bv3_glow_radial",
                         tint=lin("#c8c2ae"), emissive=0.0, tile=1.0),
    # ---- alpha-tested cards / decals -------------------------------------
    "mat_weed_card": dict(variant="masked", tex="bv3_weed_atlas",
                          tint=[1.0, 1.0, 1.0, 1.0], alpha_ref=0.4,
                          tile=1.0, two_sided=True),
    "mat_weed_card_b": dict(variant="masked", tex="bv3_weed_atlas",
                            tint=[0.94, 0.96, 0.88, 1.0], alpha_ref=0.4,
                            tile=1.0, two_sided=True),
    "decal_signs": dict(variant="masked", tex="bv3_soviet_signs_atlas",
                        tint=[1.0, 1.0, 1.0, 1.0], alpha_ref=0.4,
                        tile=1.0),
    "decal_sign_hero": dict(variant="masked", tex="bv3_sign_cex1_hero",
                            tint=[1.0, 1.0, 1.0, 1.0], alpha_ref=0.4,
                            tile=1.0),
    "decal_posters": dict(variant="masked", tex="bv3_posters_atlas",
                          tint=[1.0, 1.0, 1.0, 1.0], alpha_ref=0.4,
                          tile=1.0),
    "decal_puddle": dict(variant="masked", tex="bv3_puddle",
                         tint=[1.0, 1.0, 1.0, 1.0], alpha_ref=0.25,
                         tile=1.0),
    "decal_crack": dict(variant="masked", tex="bv3_crack_decal",
                        tint=[1.0, 1.0, 1.0, 1.0], alpha_ref=0.3, tile=1.0),
    # ---- container colour families (muted, no acid/magenta/cyan) --------
    "container_rust": dict(tex="bv3_container", tint=lin("#7a4526"), tile=6.0),
    "container_ochre": dict(tex="bv3_container", tint=lin("#8a7a4c"), tile=6.0),
    "container_graphite": dict(tex="bv3_container", tint=lin("#4a5054"), tile=6.0),
    "container_green": dict(tex="bv3_container", tint=lin("#5f7a63"), tile=6.0),
    "container_teal": dict(tex="bv3_container", tint=lin("#667b7c"), tile=6.0),
    # ---- flat paint fallback ---------------------------------------------
    "flat_dark": dict(tex="bv3_detail_noise", tint=lin("#1e2224"), tile=2.0),
    "flat_steel": dict(tex="bv3_detail_noise", tint=lin("#4a5054"), tile=2.0),
    "flat_steel_light": dict(tex="bv3_detail_noise", tint=lin("#8b9296"), tile=2.0),
    "flat_concrete": dict(tex="bv3_detail_noise", tint=lin("#8c8d88"), tile=2.0),
    "flat_glass": dict(tex="bv3_detail_noise", tint=lin("#2b3336"), tile=2.0),
    "flat_rust": dict(tex="bv3_detail_noise", tint=lin("#7a4526"), tile=2.0),
    "flat_yellow": dict(tex="bv3_detail_noise", tint=lin("#b9a45a"), tile=2.0),
    "flat_green": dict(tex="bv3_detail_noise", tint=lin("#5f7a63"), tile=2.0),
    "flat_red": dict(tex="bv3_detail_noise", tint=lin("#b7b1a0"), tile=2.0),
    "flat_white": dict(tex="bv3_detail_noise", tint=lin("#d8d4c4"), tile=2.0),
    "flat_cable": dict(tex="bv3_detail_noise", tint=lin("#22262a"), tile=1.0),
    "flat_crane": dict(tex="bv3_detail_noise", tint=lin("#b9a45a"), tile=2.0),
    "flat_booth": dict(tex="bv3_detail_noise", tint=lin("#5f7a63"), tile=2.0),
    "flat_maroon": dict(tex="bv3_detail_noise", tint=lin("#5a3a35"), tile=2.0),
    "flat_wood": dict(tex="bv3_detail_noise", tint=lin("#6b5a45"), tile=2.0),
    "flat_shutter": dict(tex="bv3_shutter", tint=[1.0, 1.0, 1.0, 1.0], tile=2.5),
}

# Compatibility aliases for legacy bando_v2 custom/CC0 material names.
MODEL_MAT_ALIASES = {
    "mat_tower_steel": "flat_steel", "mat_wood_old": "mat_wood_grey",
    "mat_booth": "flat_booth", "mat_cab_glass": "flat_glass",
    "mat_warm_lamp": "mat_sodium_lamp", "mat_red_beacon": "mat_beacon_red",
    "mat_warm_bulb": "mat_sodium_lamp", "mat_neon_magenta": "flat_red",
    "mat_neon_cyan": "flat_steel_light", "mat_neon_warm": "flat_yellow",
    "mat_tower_steel": "flat_steel", "mat_steel_dark": "mat_metal_dark",
    "mat_crane_yellow": "flat_crane", "mat_cable_hook": "flat_cable",
    "mat_glow_card": "mat_glow_warm",
}

USED_TEXTURES = sorted(
    {sp["tex"] for sp in MAT_SPECS.values()} | {"bv3_detail_noise"})


def material(key: str) -> dict:
    sp = MAT_SPECS[key]
    m = {"id": "mat://bv3/%s" % key,
         "variant": sp.get("variant", "vertexlit")}
    m["diffuse"] = TEX % sp["tex"]
    if sp.get("detail"):
        m["detail"] = TEX % "bv3_detail_noise"
    m["tint"] = [float(x) for x in sp.get("tint", [1, 1, 1, 1])]
    if sp.get("emissive") is not None:
        m["emissive"] = float(sp["emissive"])
    # schema material_ref has no 'two_sided' field; two-sidedness is produced
    # by emitting back faces in geometry (see GeoBuilder.card/halo).
    if "uv_scale" in sp:
        m["uv_scale"] = [float(x) for x in sp["uv_scale"]]
    if "alpha_ref" in sp:
        m["alpha_ref"] = float(sp["alpha_ref"])
    return m


def tile_of(mat_key: str) -> float:
    return float(MAT_SPECS[mat_key].get("tile", 2.0))


def yaw_quat(yaw_deg: float):
    """Level yaw quaternion (same convention as bando_v2: 0 = -Z forward)."""
    a = math.radians(-float(yaw_deg)) * 0.5
    return [0.0, round(math.sin(a), 7), 0.0, round(math.cos(a), 7)]


def rot_canonical(x: float, z: float, yaw_deg: float):
    """Rotate canonical local (x,z) by level yaw (same as yaw_quat / bando_v2).

    yaw=0 keeps -Z forward; yaw=+90 maps -Z forward to +X (east).
    """
    a = math.radians(float(yaw_deg))
    c, s = math.cos(a), math.sin(a)
    return (x * c - z * s, x * s + z * c)


def rot_collider(center, he, yaw_deg):
    """World-space collider box transform for a yaw-rotated model."""
    rx, rz = rot_canonical(center[0], center[2], yaw_deg)
    return ([round(rx, 4), round(center[1], 4), round(rz, 4)],
            [round(he[0], 4), round(he[1], 4), round(he[2], 4)],
            yaw_quat(yaw_deg))


def _box_uv(p, n, tile):
    ax, ay, az = abs(n[0]), abs(n[1]), abs(n[2])
    if az >= ax and az >= ay:
        return (p[0] / tile, p[1] / tile)
    if ax >= ay:
        return (p[2] / tile, p[1] / tile)
    return (p[0] / tile, p[2] / tile)


class GeoBuilder:
    """Accumulates world-space triangles per (mesh_bucket, material_key)."""

    def __init__(self):
        self.buckets = {}
        self.model_tris = {}      # asset_id -> triangles merged (budget report)

    def tri(self, mesh: str, mat: str, p0, p1, p2,
            uv0=(0.0, 0.0), uv1=(1.0, 0.0), uv2=(1.0, 1.0)):
        if mat not in MAT_SPECS:
            raise KeyError("unknown MAT_SPECS key %r" % (mat,))
        self.buckets.setdefault((mesh, mat), []).append(
            ((tuple(p0), tuple(uv0)), (tuple(p1), tuple(uv1)),
             (tuple(p2), tuple(uv2))))

    def tri_count(self):
        return sum(len(v) for v in self.buckets.values())

    def quad(self, mesh: str, mat: str, pts, uvs):
        p0, p1, p2, p3 = pts
        u0, u1, u2, u3 = uvs
        self.tri(mesh, mat, p0, p1, p2, u0, u1, u2)
        self.tri(mesh, mat, p0, p2, p3, u0, u2, u3)

    def quad_face(self, mesh: str, mat: str, cx, cy, cz, w, h, facing,
                  cell=None, cols=1, rows=1, tile=None, uv_rect=None):
        """Axis-aligned planar quad with tiling or an atlas cell."""
        if cell is not None:
            col, row = cell
            u0, u1 = col / cols, (col + 1) / cols
            v0, v1 = row / rows, (row + 1) / rows
        elif uv_rect is not None:
            u0, v0, u1, v1 = uv_rect
        else:
            u0, u1, v0, v1 = 0.0, 1.0, 0.0, 1.0
        t = tile if tile is not None else tile_of(mat)
        hw, hh = w * 0.5, h * 0.5
        if facing == "+z":
            pts = [(cx - hw, cy - hh, cz), (cx + hw, cy - hh, cz),
                   (cx + hw, cy + hh, cz), (cx - hw, cy + hh, cz)]
        elif facing == "-z":
            pts = [(cx + hw, cy - hh, cz), (cx - hw, cy - hh, cz),
                   (cx - hw, cy + hh, cz), (cx + hw, cy + hh, cz)]
        elif facing == "+x":
            pts = [(cx, cy - hh, cz + hw), (cx, cy - hh, cz - hw),
                   (cx, cy + hh, cz - hw), (cx, cy + hh, cz + hw)]
        elif facing == "-x":
            pts = [(cx, cy - hh, cz - hw), (cx, cy - hh, cz + hw),
                   (cx, cy + hh, cz + hw), (cx, cy + hh, cz - hw)]
        elif facing == "+y":
            pts = [(cx - hw, cy, cz + hh), (cx + hw, cy, cz + hh),
                   (cx + hw, cy, cz - hh), (cx - hw, cy, cz - hh)]
        elif facing == "-y":
            pts = [(cx - hw, cy, cz - hh), (cx + hw, cy, cz - hh),
                   (cx + hw, cy, cz + hh), (cx - hw, cy, cz + hh)]
        else:
            raise ValueError("bad facing %r" % facing)
        if cell is not None or uv_rect is not None:
            uvs = [(u0, v1), (u1, v1), (u1, v0), (u0, v0)]
        elif facing in ("+y", "-y"):
            uvs = [(p[0] / t, p[2] / t) for p in pts]
        elif facing in ("+z", "-z"):
            uvs = [(p[0] / t, p[1] / t) for p in pts]
        else:
            uvs = [(p[2] / t, p[1] / t) for p in pts]
        self.quad(mesh, mat, pts, uvs)

    def box(self, mesh: str, mat: str, cx, cy, cz, sx, sy, sz, tile=None,
            faces="all"):
        t = tile if tile is not None else tile_of(mat)
        hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
        x0, x1 = cx - hx, cx + hx
        y0, y1 = cy - hy, cy + hy
        z0, z1 = cz - hz, cz + hz
        defs = []
        if "all" in faces or "+z" in faces:
            defs.append(([(x0, y0, z1), (x1, y0, z1), (x1, y1, z1),
                          (x0, y1, z1)], (0, 0, 1)))
        if "all" in faces or "-z" in faces:
            defs.append(([(x1, y0, z0), (x0, y0, z0), (x0, y1, z0),
                          (x1, y1, z0)], (0, 0, -1)))
        if "all" in faces or "+x" in faces:
            defs.append(([(x1, y0, z1), (x1, y0, z0), (x1, y1, z0),
                          (x1, y1, z1)], (1, 0, 0)))
        if "all" in faces or "-x" in faces:
            defs.append(([(x0, y0, z0), (x0, y0, z1), (x0, y1, z1),
                          (x0, y1, z0)], (-1, 0, 0)))
        if "all" in faces or "+y" in faces:
            defs.append(([(x0, y1, z1), (x1, y1, z1), (x1, y1, z0),
                          (x0, y1, z0)], (0, 1, 0)))
        if "all" in faces or "-y" in faces:
            defs.append(([(x0, y0, z0), (x1, y0, z0), (x1, y0, z1),
                          (x0, y0, z1)], (0, -1, 0)))
        for pts, n in defs:
            uvs = [_box_uv(p, n, t) for p in pts]
            self.quad(mesh, mat, pts, uvs)

    def decal(self, mat: str, cx, cy, cz, w, h, facing, cell, cols, rows,
              mesh="fx_decal"):
        idx = int(cell)
        col, row = idx % cols, idx // cols
        self.quad_face(mesh, mat, cx, cy, cz, w, h, facing,
                       cell=(col, row), cols=cols, rows=rows)

    def halo(self, color_mat: str, cx, cy, cz, w, h, yaw=0.0,
             mesh="fx_glow"):
        """Crossed additive cards with full 0..1 UVs (both windings)."""
        hw, hh = w * 0.5, h * 0.5
        for extra in (0.0, 90.0):
            pts = []
            for lx, ly in ((-hw, -hh), (hw, -hh), (hw, hh), (-hw, hh)):
                rx, rz = rot_canonical(lx, 0.0, yaw + extra)
                pts.append((cx + rx, cy + ly, cz + rz))
            uvs = [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)]
            self.quad(mesh, color_mat, pts, uvs)

    def card(self, mat: str, cx, base_y, cz, w, h, cell, cols, rows,
             yaw=0.0, mesh="fx_weeds"):
        """Upright alpha card (weed/bush) with back-face duplicate."""
        col, row = int(cell) % cols, int(cell) // cols
        u0, u1 = col / cols, (col + 1) / cols
        v0, v1 = row / rows, (row + 1) / rows
        hw = w * 0.5
        for extra in (0.0, 90.0):
            a = yaw + extra
            bl = rot_canonical(-hw, 0.0, a)
            br = rot_canonical(hw, 0.0, a)
            p0 = (cx + bl[0], base_y, cz + bl[1])
            p1 = (cx + br[0], base_y, cz + br[1])
            p2 = (cx + br[0], base_y + h, cz + br[1])
            p3 = (cx + bl[0], base_y + h, cz + bl[1])
            self.tri(mesh, mat, p0, p1, p2, (u0, v1), (u1, v1), (u1, v0))
            self.tri(mesh, mat, p0, p2, p3, (u0, v1), (u1, v0), (u0, v0))
            self.tri(mesh, mat, p1, p0, p3, (u1, v1), (u0, v1), (u0, v0))
            self.tri(mesh, mat, p1, p3, p2, (u1, v1), (u0, v0), (u1, v0))

    def cyl(self, mesh: str, mat: str, cx, cz, y0, y1, r0, r1, sides=12,
            caps=True, cap_bottom=False, tile=None):
        t = tile if tile is not None else tile_of(mat)
        urep = max(1.0, round(2.0 * math.pi * max(r0, r1) / t))
        for i in range(sides):
            a0 = 2.0 * math.pi * i / sides
            a1 = 2.0 * math.pi * (i + 1) / sides
            c0, s0 = math.cos(a0), math.sin(a0)
            c1, s1 = math.cos(a1), math.sin(a1)
            u0, u1 = (i / sides) * urep, ((i + 1) / sides) * urep
            p00 = (cx + r0 * c0, y0, cz + r0 * s0)
            p01 = (cx + r0 * c1, y0, cz + r0 * s1)
            p11 = (cx + r1 * c1, y1, cz + r1 * s1)
            p10 = (cx + r1 * c0, y1, cz + r1 * s0)
            self.quad(mesh, mat, [p00, p10, p11, p01],
                      [(u0, y0 / t), (u0, y1 / t), (u1, y1 / t),
                       (u1, y0 / t)])
        if caps and r1 > 1e-6:
            top_c = (cx, y1, cz)
            for i in range(sides):
                a0 = 2.0 * math.pi * i / sides
                a1 = 2.0 * math.pi * (i + 1) / sides
                p0 = (cx + r1 * math.cos(a0), y1, cz + r1 * math.sin(a0))
                p1 = (cx + r1 * math.cos(a1), y1, cz + r1 * math.sin(a1))
                uv = lambda p: (p[0] / t, p[2] / t)
                self.tri(mesh, mat, top_c, p1, p0,
                         uv(top_c), uv(p1), uv(p0))
        if cap_bottom and r0 > 1e-6:
            bot_c = (cx, y0, cz)
            for i in range(sides):
                a0 = 2.0 * math.pi * i / sides
                a1 = 2.0 * math.pi * (i + 1) / sides
                p0 = (cx + r0 * math.cos(a0), y0, cz + r0 * math.sin(a0))
                p1 = (cx + r0 * math.cos(a1), y0, cz + r0 * math.sin(a1))
                uv = lambda p: (p[0] / t, p[2] / t)
                self.tri(mesh, mat, bot_c, p0, p1,
                         uv(bot_c), uv(p0), uv(p1))

    def cyl_x(self, mesh: str, mat: str, cx, cy, cz, length, radius,
              sides=10, caps=True, tile=None):
        t = tile if tile is not None else tile_of(mat)
        x0, x1 = cx - length * 0.5, cx + length * 0.5
        urep = max(1.0, round(2.0 * math.pi * radius / t))
        for i in range(sides):
            a0 = 2.0 * math.pi * i / sides
            a1 = 2.0 * math.pi * (i + 1) / sides
            c0, s0 = math.cos(a0), math.sin(a0)
            c1, s1 = math.cos(a1), math.sin(a1)
            u0, u1 = (i / sides) * urep, ((i + 1) / sides) * urep
            a0p = (x0, cy + radius * c0, cz + radius * s0)
            a1p = (x0, cy + radius * c1, cz + radius * s1)
            b1p = (x1, cy + radius * c1, cz + radius * s1)
            b0p = (x1, cy + radius * c0, cz + radius * s0)
            self.quad(mesh, mat, [a0p, a1p, b1p, b0p],
                      [(u0, 0.0), (u1, 0.0), (u1, length / t),
                       (u0, length / t)])
        if caps:
            for xx, sign in ((x1, 1.0), (x0, -1.0)):
                cc = (xx, cy, cz)
                for i in range(sides):
                    a0 = 2.0 * math.pi * i / sides
                    a1 = 2.0 * math.pi * (i + 1) / sides
                    p0 = (xx, cy + radius * math.cos(a0),
                          cz + radius * math.sin(a0))
                    p1 = (xx, cy + radius * math.cos(a1),
                          cz + radius * math.sin(a1))
                    uv = lambda p: (p[1] / t, p[2] / t)
                    if sign > 0:
                        self.tri(mesh, mat, cc, p0, p1,
                                 uv(cc), uv(p0), uv(p1))
                    else:
                        self.tri(mesh, mat, cc, p1, p0,
                                 uv(cc), uv(p1), uv(p0))

    def cyl_z(self, mesh: str, mat: str, cx, cy, cz, length, radius,
              sides=10, caps=True, tile=None):
        t = tile if tile is not None else tile_of(mat)
        z0, z1 = cz - length * 0.5, cz + length * 0.5
        urep = max(1.0, round(2.0 * math.pi * radius / t))
        for i in range(sides):
            a0 = 2.0 * math.pi * i / sides
            a1 = 2.0 * math.pi * (i + 1) / sides
            c0, s0 = math.cos(a0), math.sin(a0)
            c1, s1 = math.cos(a1), math.sin(a1)
            u0, u1 = (i / sides) * urep, ((i + 1) / sides) * urep
            a0p = (cx + radius * c0, cy + radius * s0, z0)
            a1p = (cx + radius * c1, cy + radius * s1, z0)
            b1p = (cx + radius * c1, cy + radius * s1, z1)
            b0p = (cx + radius * c0, cy + radius * s0, z1)
            self.quad(mesh, mat, [a0p, a1p, b1p, b0p],
                      [(u0, 0.0), (u1, 0.0), (u1, length / t),
                       (u0, length / t)])
        if caps:
            for zz, sign in ((z1, 1.0), (z0, -1.0)):
                cc = (cx, cy, zz)
                for i in range(sides):
                    a0 = 2.0 * math.pi * i / sides
                    a1 = 2.0 * math.pi * (i + 1) / sides
                    p0 = (cx + radius * math.cos(a0),
                          cy + radius * math.sin(a0), zz)
                    p1 = (cx + radius * math.cos(a1),
                          cy + radius * math.sin(a1), zz)
                    uv = lambda p: (p[0] / t, p[1] / t)
                    if sign > 0:
                        self.tri(mesh, mat, cc, p0, p1,
                                 uv(cc), uv(p0), uv(p1))
                    else:
                        self.tri(mesh, mat, cc, p1, p0,
                                 uv(cc), uv(p1), uv(p0))

    def mound(self, mesh: str, mat, cx, cz, radius, height, sides=8,
              tile=None, yaw=0.0):
        """Low irregular heap for coal/slag/sand (T-020: lobed base + mid
        ring so it reads as a textured pile, not a flat black oval disc)."""
        t = tile if tile is not None else tile_of(mat)
        try:
            import bv3_ground as _G
            base_y = _G.height(cx, cz)
        except Exception:
            _G = None
            base_y = 0.0
        yr = math.radians(yaw)
        apex = (cx + radius * 0.12 * math.sin(yr + 0.7),
                base_y + height,
                cz + radius * 0.10 * math.cos(yr * 1.3 + 0.4))
        base = []
        mid = []
        for i in range(sides):
            a = 2.0 * math.pi * i / sides + yr
            # irregular lobed footprint (not a smooth ellipse)
            rr = radius * (1.0 + 0.17 * math.sin(3.0 * a + yaw * 0.31)
                           + 0.09 * math.sin(5.0 * a + 1.3 + yaw * 0.17)
                           + 0.05 * math.sin(7.0 * a + 0.5))
            px = cx + rr * math.cos(a)
            pz = cz + rr * math.sin(a)
            ry = (_G.height(px, pz) - 0.08
                  if (_G is not None and _G._READY) else 0.0)
            base.append((px, ry, pz))
            mr = rr * (0.58 + 0.08 * math.sin(2.0 * a + yaw))
            mx = cx + mr * math.cos(a)
            mz = cz + mr * math.sin(a)
            my = ry + (apex[1] - ry) * (0.52 + 0.10 * math.sin(3.0 * a
                                                                + yaw * 0.5))
            mid.append((mx, my, mz))
        uv = lambda p: (p[0] / t, p[2] / t)
        for i in range(sides):
            j = (i + 1) % sides
            self.tri(mesh, mat, base[i], base[j], mid[j],
                     uv(base[i]), uv(base[j]), uv(mid[j]))
            self.tri(mesh, mat, base[i], mid[j], mid[i],
                     uv(base[i]), uv(mid[j]), uv(mid[i]))
            self.tri(mesh, mat, mid[i], mid[j], apex,
                     uv(mid[i]), uv(mid[j]), uv(apex))

    def hill(self, mesh: str, mat: str, cx: float, cz: float, radius: float,
             height: float, sides: int = 14, tile=None, yaw: float = 0.0,
             skirt: float = 0.06):
        """Gentle rounded hill with a small plateau (low-poly terrain bump).

        Three rings: base skirt just above the flat ground (to avoid
        z-fighting with the y=0 ground pieces), mid slope, flat crown.
        Deterministic and low triangle count (3 * sides * 2).
        """
        t = tile if tile is not None else tile_of(mat)
        rings = (
            (radius, skirt),
            (radius * 0.66, height * 0.42),
            (radius * 0.38, height * 0.86),
            (radius * 0.24, height),
        )
        yy = yaw * math.pi / 180.0
        def pt(r, y, i):
            a = 2.0 * math.pi * i / sides + yy
            return (cx + r * math.cos(a), y, cz + r * math.sin(a))
        def uv(p):
            return (p[0] / t, p[2] / t)
        for k in range(len(rings) - 1):
            r0, h0 = rings[k]
            r1, h1 = rings[k + 1]
            for i in range(sides):
                j = (i + 1) % sides
                p0 = pt(r0, h0, i)
                p1 = pt(r0, h0, j)
                p2 = pt(r1, h1, j)
                p3 = pt(r1, h1, i)
                self.tri(mesh, mat, p0, p1, p2, uv(p0), uv(p1), uv(p2))
                self.tri(mesh, mat, p0, p2, p3, uv(p0), uv(p2), uv(p3))
        # flat crown
        top = rings[-1]
        c = (cx, height, cz)
        for i in range(sides):
            j = (i + 1) % sides
            p0 = pt(top[0], top[1], i)
            p1 = pt(top[0], top[1], j)
            self.tri(mesh, mat, c, p1, p0, uv(c), uv(p1), uv(p0))

    def add_tri_records(self, mesh: str, mat: str, tris):
        if mat not in MAT_SPECS:
            raise KeyError("unknown MAT_SPECS key %r" % (mat,))
        self.buckets.setdefault((mesh, mat), []).extend(tris)


def bucket_name(mesh: str, mat: str) -> str:
    return "%s__%s" % (mesh, mat)


def mesh_ref(mesh: str, mat: str) -> str:
    return "mesh://levels/bando_v3/art/%s__art.mtmesh" % bucket_name(mesh, mat)


def obj_bytes(g: GeoBuilder, mesh: str, mat: str, ca_fn=None,
              nrm_fn=None) -> str:
    """Serialise one bucket as world-space OBJ.

    When ``ca_fn`` is given, every vertex is written with the optional
    6-component OBJ colour ``v x y z r g b`` (grey level from ca_fn(pos),
    0..1) which ``import-mesh --vertex-format world`` stores in the per-vertex
    ``ca`` byte (T-016 steppe macro variation).  ``nrm_fn(pos)`` (optional)
    emits smooth ``vn`` normals instead of the importer's flat face normals.
    """
    tris = g.buckets[(mesh, mat)]
    lines = ["# bando_v3 T-011 merged art", "o art", "g art",
             "usemtl %s" % mat]
    verts = []
    uvs = []
    nrms = []
    faces = []
    for tri in tris:
        fi = []
        for pos, uv in tri:
            if ca_fn is not None:
                val = max(0.0, min(1.0, float(ca_fn(pos))))
                grey = int(round(val * 255.0)) / 255.0
                verts.append("v %.4f %.4f %.4f %.6f %.6f %.6f" % (
                    pos[0], pos[1], pos[2], grey, grey, grey))
            else:
                verts.append("v %.4f %.4f %.4f" % pos)
            uvs.append("vt %.5f %.5f" % uv)
            if nrm_fn is not None:
                n = nrm_fn(pos)
                nrms.append("vn %.5f %.5f %.5f" % (n[0], n[1], n[2]))
            fi.append(len(verts))
        if nrm_fn is not None:
            faces.append("f %d/%d/%d %d/%d/%d %d/%d/%d" % (
                fi[0], fi[0], fi[0], fi[1], fi[1], fi[1],
                fi[2], fi[2], fi[2]))
        else:
            faces.append("f %d/%d %d/%d %d/%d" % (
                fi[0], fi[0], fi[1], fi[1], fi[2], fi[2]))
    return "\n".join(lines + verts + uvs + nrms + faces) + "\n"


# --------------------------------------------------------------------------- #
# Neutral-source merge helpers for T-012
# --------------------------------------------------------------------------- #

_BLENDER_MATRIX = ((-1.0, 0.0, 0.0), (0.0, 0.0, 1.0), (0.0, 1.0, 0.0))


def _apply_axis(p):
    return (-p[0], p[2], p[1])


def parse_obj_file(path: Path, axes: str = "canonical"):
    """Return list of (material, [((pos, uv), (pos, uv), (pos, uv)) ...])."""
    pos_list = []
    uv_list = []
    tris = []  # (material, pos_idx[3], uv_idx[3])
    cur_mat = None
    for raw in Path(path).read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("v "):
            p = line.split()
            pos_list.append((float(p[1]), float(p[2]), float(p[3])))
        elif line.startswith("vt "):
            p = line.split()
            u = float(p[1])
            v = float(p[2]) if len(p) > 2 else 0.0
            uv_list.append((u, v))
        elif line.startswith("usemtl "):
            cur_mat = line[7:].strip()
        elif line.startswith("f "):
            toks = line[2:].split()
            corners = []
            for tok in toks:
                bits = tok.split("/")
                vi = int(bits[0]) - 1
                ti = int(bits[1]) - 1 if len(bits) > 1 and bits[1] else -1
                corners.append((vi, ti))
            for i in range(1, len(corners) - 1):
                tri = (corners[0], corners[i], corners[i + 1])
                tris.append((cur_mat, tri))
    out = {}
    for mat, tri in tris:
        corners = []
        for vi, ti in tri:
            p = pos_list[vi]
            if axes == "blender":
                p = _apply_axis(p)
            uv = uv_list[ti] if 0 <= ti < len(uv_list) else (0.0, 0.0)
            corners.append((p, uv))
        out.setdefault(mat, []).append(tuple(corners))
    return out


_MANIFEST_CACHE: dict = {}


def custom_manifest(asset_id: str):
    import json
    if asset_id not in _MANIFEST_CACHE:
        folder = SRC_CUSTOM / asset_id
        path = folder / "manifest.json"
        if path.is_file():
            _MANIFEST_CACHE[asset_id] = json.loads(path.read_text(encoding="utf-8"))
        else:
            _MANIFEST_CACHE[asset_id] = None
    return _MANIFEST_CACHE[asset_id]


def asset_obj_files(kind: str, asset_id: str, skip_groups=(), skip_materials=(),
                    only_groups=None):
    """Return [(obj_path, axes, group, material)] for neutral sources."""
    out = []
    if kind == "custom":
        folder = SRC_CUSTOM / asset_id
        data = custom_manifest(asset_id)
        if data is not None:
            only = set(only_groups) if only_groups is not None else None
            for p in sorted(data["parts"], key=lambda x: x["obj"]):
                grp = p.get("group") or ""
                mat = p.get("material") or ""
                if only is not None and grp not in only:
                    continue
                if grp in set(skip_groups) or mat in set(skip_materials):
                    continue
                out.append((folder / p["obj"], "canonical", grp, mat))
            return out
        return [(folder / (asset_id + ".obj"), "blender", "", "")]
    if kind == "cc0":
        folder = SRC_CC0 / asset_id
        return [(folder / (asset_id + ".obj"), "blender", "", "")]
    raise KeyError(kind)


def resolve_mat_key(material: str, mat_map: dict | None = None) -> str:
    if mat_map and material in mat_map:
        return mat_map[material]
    if material in MAT_SPECS:
        return material
    if material in MODEL_MAT_ALIASES:
        return MODEL_MAT_ALIASES[material]
    return "flat_dark"


def merge_asset(g: GeoBuilder, mesh: str, kind: str, asset_id: str,
                pos=(0.0, 0.0, 0.0), yaw_deg: float = 0.0, scale: float = 1.0,
                mat_map: dict | None = None, material_override: str | None = None,
                skip_groups=(), skip_materials=(), only_groups=None):
    """Merge a neutral custom/CC0 OBJ (or skill parts) into world buckets."""
    px, py, pz = pos
    added = 0
    for path, axes, _grp, part_mat in asset_obj_files(
            kind, asset_id, skip_groups=skip_groups,
            skip_materials=skip_materials, only_groups=only_groups):
        parsed = parse_obj_file(path, axes=axes)
        for mat_name, tris in sorted(parsed.items(), key=lambda kv: kv[0] or ""):
            if material_override:
                key = material_override
            elif part_mat and kind == "custom":
                key = resolve_mat_key(part_mat, mat_map)
            else:
                key = resolve_mat_key(mat_name or "", mat_map)
            recs = []
            for tri in tris:
                new = []
                for p, uv in tri:
                    x, y, z = p[0] * scale, p[1] * scale, p[2] * scale
                    rx, rz = rot_canonical(x, z, yaw_deg)
                    new.append(((rx + px, y + py, rz + pz), uv))
                recs.append(tuple(new))
            g.add_tri_records(mesh, key, recs)
            added += len(recs)
    if added:
        g.model_tris[asset_id] = g.model_tris.get(asset_id, 0) + added
    return g


def custom_parts(asset_id: str, skip_groups=(), skip_materials=()):
    """Return [(token, group, material, mesh_ref)] for a bv3 skill model.

    Part tokens follow tools/asset_import.py assign_part_tokens(): one
    material per group (verified for all bv3_* manifests) -> token = group.
    """
    data = custom_manifest(asset_id)
    if data is None:
        return []
    out = []
    skip_g = set(skip_groups)
    skip_m = set(skip_materials)
    for p in sorted(data["parts"], key=lambda x: x["obj"]):
        grp = p.get("group") or ""
        mat = p.get("material") or ""
        if grp in skip_g or mat in skip_m:
            continue
        token = grp
        ref = "mesh://levels/bando_v3/custom/%s__%s.mtmesh" % (asset_id, token)
        out.append((token, grp, mat, ref))
    return out
