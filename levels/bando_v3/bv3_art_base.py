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
                        tint=[1.0, 1.0, 1.0, 1.0], tile=4.0,
                        uv_scale=[52.5, 40.0], detail=True, bake=True),
    "ground_asphalt": dict(variant="lightmap", tex="bv3_asphalt_cracked",
                           tint=[1.0, 1.0, 1.0, 1.0], tile=5.0,
                           uv_scale=[42.0, 32.0], detail=True, bake=True),
    "ground_asphalt_old": dict(variant="lightmap", tex="bv3_asphalt_old",
                               tint=[1.0, 1.0, 1.0, 1.0], tile=5.0,
                               uv_scale=[42.0, 32.0], detail=True, bake=True),
    "ground_asphalt_patch": dict(variant="lightmap", tex="bv3_asphalt_patch",
                                 tint=[1.0, 1.0, 1.0, 1.0], tile=5.0,
                                 uv_scale=[42.0, 32.0], detail=True, bake=True),
    "ground_concrete": dict(variant="lightmap", tex="bv3_concrete_floor",
                            tint=[1.0, 1.0, 1.0, 1.0], tile=4.0,
                            uv_scale=[52.5, 40.0], detail=True, bake=True),
    "ground_gravel": dict(variant="lightmap", tex="bv3_gravel",
                          tint=[1.0, 1.0, 1.0, 1.0], tile=3.3,
                          uv_scale=[64.0, 48.0], detail=True, bake=True),
    "ground_dirt_grass": dict(variant="lightmap", tex="bv3_dirt_grass",
                              tint=[1.0, 1.0, 1.0, 1.0], tile=5.0,
                              uv_scale=[52.5, 40.0], detail=True, bake=True),
    "ground_grass_dry": dict(variant="lightmap", tex="bv3_grass_dry",
                             tint=[1.0, 1.0, 1.0, 1.0], tile=4.0,
                             uv_scale=[52.5, 40.0], detail=True, bake=True),
    "ground_rail": dict(variant="lightmap", tex="bv3_rail",
                        tint=[1.0, 1.0, 1.0, 1.0], tile=3.0,
                        uv_scale=[8.0, 4.0], detail=True, bake=True),
    "steppe": dict(variant="lightmap", tex="bv3_steppe",
                   tint=[1.0, 1.0, 1.0, 1.0], tile=12.0,
                   uv_scale=[40.0, 34.0], detail=True, bake=True),
    # ---- textured surfaces (muted, 0.85..1.05 tint) ---------------------
    "mat_concrete": dict(tex="bv3_concrete_wall", tint=[0.98, 0.98, 0.96, 1.0], tile=4.0),
    "mat_concrete_light": dict(tex="bv3_concrete_wall_b", tint=[0.98, 0.98, 0.96, 1.0], tile=4.0),
    "mat_concrete_dark": dict(tex="bv3_concrete_wall_c", tint=[0.96, 0.96, 0.94, 1.0], tile=4.0),
    "mat_concrete_floor": dict(tex="bv3_concrete_floor", tint=[0.98, 0.98, 0.96, 1.0], tile=4.0),
    "mat_concrete_block": dict(tex="bv3_concrete_block", tint=[0.98, 0.98, 0.96, 1.0], tile=2.0),
    "mat_brick": dict(tex="bv3_brick_old", tint=[1.0, 0.98, 0.96, 1.0], tile=3.0),
    "mat_brick_light": dict(tex="bv3_brick_old_b", tint=[1.0, 0.98, 0.96, 1.0], tile=3.0),
    "mat_brick_soot": dict(tex="bv3_brick_soot", tint=[0.96, 0.94, 0.92, 1.0], tile=3.0),
    "mat_asphalt": dict(tex="bv3_asphalt_old", tint=[1.0, 1.0, 1.0, 1.0], tile=4.0),
    "mat_dirt": dict(tex="bv3_dirt", tint=[1.0, 1.0, 1.0, 1.0], tile=4.0),
    "mat_grass_dry": dict(tex="bv3_grass_dry", tint=[1.0, 1.0, 1.0, 1.0], tile=4.0),
    "mat_wood_fence": dict(tex="bv3_fence_wood", tint=[1.0, 1.0, 1.0, 1.0], tile=3.0),
    "mat_wood_grey": dict(tex="bv3_wood_old", tint=[0.98, 0.96, 0.92, 1.0], tile=2.0),
    "mat_wood_dark": dict(tex="bv3_wood_old", tint=[0.62, 0.58, 0.52, 1.0], tile=2.0),
    "mat_metal": dict(tex="bv3_metal_plate", tint=[0.86, 0.90, 0.94, 1.0], tile=2.0),
    "mat_metal_light": dict(tex="bv3_metal_plate", tint=[1.05, 1.05, 1.05, 1.0], tile=2.0),
    "mat_metal_dark": dict(tex="bv3_metal_plate", tint=[0.58, 0.62, 0.66, 1.0], tile=2.0),
    "mat_roof_rust": dict(tex="bv3_roof_rust", tint=[1.0, 1.0, 1.0, 1.0], tile=4.0),
    "mat_roof_metal": dict(tex="bv3_roof_rust", tint=[0.86, 0.90, 0.94, 1.0], tile=4.0),
    "mat_rust": dict(tex="bv3_rust", tint=[1.0, 1.0, 1.0, 1.0], tile=2.0),
    "mat_rust_light": dict(tex="bv3_rust", tint=[1.05, 1.02, 0.96, 1.0], tile=2.0),
    "mat_paint_green": dict(tex="bv3_peeled_paint_green", tint=[1.0, 1.0, 1.0, 1.0], tile=2.0),
    "mat_paint_blue": dict(tex="bv3_peeled_paint_blue", tint=[1.0, 1.0, 1.0, 1.0], tile=2.0),
    "mat_paint_yellow": dict(tex="bv3_peeled_paint_yellow", tint=[1.0, 1.0, 1.0, 1.0], tile=2.0),
    "mat_paint_red": dict(tex="bv3_detail_noise", tint=lin("#8f3d32"), tile=2.0),
    "mat_paint_white": dict(tex="bv3_detail_noise", tint=lin("#c4c1b2"), tile=2.0),
    "mat_corr_rust": dict(tex="bv3_corr_rust", tint=[1.0, 1.0, 1.0, 1.0], tile=4.0),
    "mat_corr_teal_faded": dict(tex="bv3_corr_teal_faded", tint=[1.0, 1.0, 1.0, 1.0], tile=4.0),
    "mat_corr_green_faded": dict(tex="bv3_corr_green_faded", tint=[1.0, 1.0, 1.0, 1.0], tile=4.0),
    "mat_slate": dict(tex="bv3_slate", tint=[1.0, 1.0, 1.0, 1.0], tile=3.0),
    "mat_glass_dark": dict(tex="bv3_glass_broken", tint=[0.96, 0.98, 1.0, 1.0], tile=2.0),
    "mat_roof_bitumen": dict(tex="bv3_roof_bitumen", tint=[1.0, 1.0, 1.0, 1.0], tile=4.0),
    "mat_car_rust": dict(tex="bv3_rust", tint=[0.82, 0.76, 0.70, 1.0], tile=2.0),
    "mat_rubber": dict(tex="bv3_detail_noise", tint=lin("#1c1d1e"), tile=1.5),
    "mat_puddle": dict(tex="bv3_detail_noise", tint=lin("#2f3a3d"), tile=2.0),
    "mat_plain_dark": dict(tex="bv3_detail_noise", tint=lin("#1e2224"), tile=1.5),
    "mat_plain_white": dict(tex="bv3_detail_noise", tint=lin("#c9c6b8"), tile=1.5),
    "mat_coal": dict(tex="bv3_detail_noise", tint=lin("#262628"), tile=2.0),
    "mat_canvas": dict(tex="bv3_detail_noise", tint=lin("#6f7f76"), tile=2.0),
    "mat_water_tank": dict(tex="bv3_detail_noise", tint=lin("#6f7c7d"), tile=2.0),
    # ---- signs (readable enamel; emissive 0.35..0.6, lightboxes 0.8..1.3)
    "mat_sign_white": dict(tex="bv3_detail_noise", tint=lin("#d8d4c4"),
                           emissive=0.45, tile=1.0),
    "mat_sign_yellow": dict(tex="bv3_detail_noise", tint=lin("#c9a646"),
                            emissive=0.45, tile=1.0),
    "mat_sign_red": dict(tex="bv3_detail_noise", tint=lin("#b23a2e"),
                         emissive=0.45, tile=1.0),
    "mat_sign_dark": dict(tex="bv3_detail_noise", tint=lin("#1f2426"), tile=1.0),
    "mat_sign_white_lit": dict(variant="emissive", tex="bv3_detail_noise",
                               tint=lin("#e6e0cd"), emissive=0.95, tile=1.0),
    "mat_sign_yellow_lit": dict(variant="emissive", tex="bv3_detail_noise",
                                tint=lin("#d8b955"), emissive=0.95, tile=1.0),
    # ---- emissive lamps / beacons / glow --------------------------------
    "mat_sodium_lamp": dict(variant="emissive", tex="bv3_detail_noise",
                            tint=lin("#ffb45a"), emissive=2.0, tile=1.0),
    "mat_cold_lamp": dict(variant="emissive", tex="bv3_detail_noise",
                          tint=lin("#cfe0ea"), emissive=1.7, tile=1.0),
    "mat_beacon_red": dict(variant="emissive", tex="bv3_detail_noise",
                           tint=lin("#ff5a4a"), emissive=2.8, tile=1.0),
    "mat_glow_warm": dict(variant="glow", tex="bv3_glow_radial",
                          tint=lin("#ffb45a"), emissive=1.8, tile=1.0),
    "mat_glow_cold": dict(variant="glow", tex="bv3_glow_radial",
                          tint=lin("#cfe0ea"), emissive=1.6, tile=1.0),
    "mat_glow_red": dict(variant="glow", tex="bv3_glow_flare",
                         tint=lin("#ff5a4a"), emissive=2.4, tile=1.0),
    # ---- alpha-tested cards / decals -------------------------------------
    "mat_weed_card": dict(variant="masked", tex="bv3_weed_atlas",
                          tint=[1.0, 1.0, 1.0, 1.0], alpha_ref=0.4,
                          emissive=0.2, tile=1.0, two_sided=True),
    "mat_weed_card_b": dict(variant="masked", tex="bv3_weed_atlas",
                            tint=[0.94, 0.96, 0.88, 1.0], alpha_ref=0.4,
                            emissive=0.2, tile=1.0, two_sided=True),
    "decal_signs": dict(variant="masked", tex="bv3_soviet_signs_atlas",
                        tint=[1.0, 1.0, 1.0, 1.0], alpha_ref=0.4,
                        emissive=0.45, tile=1.0),
    "decal_posters": dict(variant="masked", tex="bv3_posters_atlas",
                          tint=[1.0, 1.0, 1.0, 1.0], alpha_ref=0.4,
                          emissive=0.35, tile=1.0),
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
    "container_teal": dict(tex="bv3_container", tint=lin("#6f8a8c"), tile=6.0),
    # ---- flat paint fallback ---------------------------------------------
    "flat_dark": dict(tex="bv3_detail_noise", tint=lin("#1e2224"), tile=2.0),
    "flat_steel": dict(tex="bv3_detail_noise", tint=lin("#4a5054"), tile=2.0),
    "flat_steel_light": dict(tex="bv3_detail_noise", tint=lin("#8b9296"), tile=2.0),
    "flat_concrete": dict(tex="bv3_detail_noise", tint=lin("#8c8d88"), tile=2.0),
    "flat_glass": dict(tex="bv3_detail_noise", tint=lin("#2b3336"), tile=2.0),
    "flat_rust": dict(tex="bv3_detail_noise", tint=lin("#7a4526"), tile=2.0),
    "flat_yellow": dict(tex="bv3_detail_noise", tint=lin("#b9a45a"), tile=2.0),
    "flat_green": dict(tex="bv3_detail_noise", tint=lin("#5f7a63"), tile=2.0),
    "flat_red": dict(tex="bv3_detail_noise", tint=lin("#b23a2e"), tile=2.0),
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
    "mat_tower_steel": "flat_steel",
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
    if sp.get("two_sided"):
        m["two_sided"] = True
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
    """Rotate canonical local (x,z) by yaw (0 = -Z forward, +90 = +X?)."""
    # Level yaw convention: quaternion above rotates +Z -> +X at yaw=+90.
    a = math.radians(float(yaw_deg))
    c, s = math.cos(a), math.sin(a)
    return (x * c + z * s, -x * s + z * c)


class GeoBuilder:
    """Accumulates world-space triangles per (mesh_bucket, material_key)."""

    def __init__(self):
        self.buckets = {}

    def tri(self, mesh: str, mat: str, p0, p1, p2,
            uv0=(0.0, 0.0), uv1=(1.0, 0.0), uv2=(1.0, 1.0)):
        if mat not in MAT_SPECS:
            raise KeyError("unknown MAT_SPECS key %r" % (mat,))
        self.buckets.setdefault((mesh, mat), []).append(
            ((tuple(p0), tuple(uv0)), (tuple(p1), tuple(uv1)),
             (tuple(p2), tuple(uv2))))

    def quad_face(self, mesh: str, mat: str, p0, p1, p2, p3, tile: float,
                  uv_rect=None):
        """Quad facing p0->p1->p2->p3 CCW; UV from world coords or cell."""
        if uv_rect is None:
            u0, v0, u1, v1 = uv_rect or (None, None, None, None)
        if uv_rect is None:
            def uvp(p):
                return (p[0] / tile, p[2] / tile)
            uv0, uv1, uv2, uv3 = uvp(p0), uvp(p1), uvp(p2), uvp(p3)
        else:
            ua, va, ub, vb = uv_rect
            uv0, uv1, uv2, uv3 = (ua, vb), (ub, vb), (ub, va), (ua, va)
        self.tri(mesh, mat, p0, p1, p2, uv0, uv1, uv2)
        self.tri(mesh, mat, p0, p2, p3, uv0, uv2, uv3)

    def add_tri_records(self, mesh: str, mat: str, tris):
        if mat not in MAT_SPECS:
            raise KeyError("unknown MAT_SPECS key %r" % (mat,))
        self.buckets.setdefault((mesh, mat), []).extend(tris)


def bucket_name(mesh: str, mat: str) -> str:
    return "%s__%s" % (mesh, mat)


def mesh_ref(mesh: str, mat: str) -> str:
    return "mesh://levels/bando_v3/art/%s__art.mtmesh" % bucket_name(mesh, mat)


def obj_bytes(g: GeoBuilder, mesh: str, mat: str) -> str:
    tris = g.buckets[(mesh, mat)]
    lines = ["# bando_v3 T-011 merged art", "o art", "g art",
             "usemtl %s" % mat]
    verts = []
    uvs = []
    faces = []
    for tri in tris:
        fi = []
        for pos, uv in tri:
            verts.append("v %.4f %.4f %.4f" % pos)
            uvs.append("vt %.5f %.5f" % uv)
            fi.append(len(verts))
        faces.append("f %d/%d %d/%d %d/%d" % (
            fi[0], fi[0], fi[1], fi[1], fi[2], fi[2]))
    return "\n".join(lines + verts + uvs + faces) + "\n"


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


def asset_obj_files(kind: str, asset_id: str):
    """Return [(obj_path, axes, src_kind)] for custom/cc0 neutral sources."""
    if kind == "custom":
        folder = SRC_CUSTOM / asset_id
        manifest = folder / "manifest.json"
        if manifest.is_file():
            import json
            data = json.loads(manifest.read_text(encoding="utf-8"))
            return [(folder / p["obj"], "canonical", "custom")
                    for p in sorted(data["parts"], key=lambda x: x["obj"])]
        return [(folder / (asset_id + ".obj"), "blender", "custom")]
    if kind == "cc0":
        folder = SRC_CC0 / asset_id
        return [(folder / (asset_id + ".obj"), "blender", "cc0")]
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
                mat_map: dict | None = None, material_override: str | None = None):
    """Merge a neutral custom/CC0 OBJ (or skill parts) into world buckets."""
    px, py, pz = pos
    for path, axes, _src in asset_obj_files(kind, asset_id):
        parsed = parse_obj_file(path, axes=axes)
        for mat_name, tris in sorted(parsed.items(), key=lambda kv: kv[0] or ""):
            key = material_override or resolve_mat_key(mat_name or "", mat_map)
            recs = []
            for tri in tris:
                new = []
                for p, uv in tri:
                    x, y, z = p[0] * scale, p[1] * scale, p[2] * scale
                    rx, rz = rot_canonical(x, z, yaw_deg)
                    new.append(((rx + px, y + py, rz + pz), uv))
                recs.append(tuple(new))
            g.add_tri_records(mesh, key, recs)
    return g
