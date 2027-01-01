# SPDX-License-Identifier: MIT
"""bv_art_base.py - T-006b final art materials, world mesh builder and model merge.

Shared by ``build_art_assets.py`` (emits merged world-space OBJ sources and
imports them as ``.mtmesh``) and ``build_level.py`` (emits ``level.json``).
Deterministic, stdlib only.
"""
from __future__ import annotations

import math
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC_CC0 = HERE / "src" / "cc0"
SRC_CUSTOM = HERE / "src" / "custom"

TEX = "tex://levels/bando_v2/%s.mttex"

# Every material below is bound to a T-005c texture slot (no checkerboards).
# tex: texture id (without prefix), tile: world tile size in metres,
# variant: level schema material variant (default vertexlit).
MAT_SPECS = {
    # --- baked ground (lightmap class 0) ---------------------------------
    "ground_dirt": dict(variant="lightmap", tex="bv_ground_dirt",
                        tint=[1.45, 1.38, 1.55, 1.0],
                        uv_scale=[52.5, 40.0], detail=True, tile=4.0,
                        bake=True),
    "ground_asphalt": dict(variant="lightmap", tex="bv_asphalt",
                           tint=[1.40, 1.38, 1.50, 1.0],
                           uv_scale=[42.0, 32.0], detail=True, tile=5.0,
                           bake=True),
    "ground_concrete": dict(variant="lightmap", tex="bv_concrete_floor_b",
                            tint=[1.45, 1.40, 1.50, 1.0],
                            uv_scale=[52.5, 40.0], detail=True, tile=4.0,
                            bake=True),
    "ground_gravel": dict(variant="lightmap", tex="bv_gravel",
                          tint=[1.45, 1.38, 1.50, 1.0],
                          uv_scale=[64.0, 48.0], detail=True, tile=3.3,
                          bake=True),
    # --- vertexlit world surfaces ----------------------------------------
    "concrete_wall": dict(tex="bv_concrete_wall", tint=[1.20, 1.16, 1.24, 1.0], tile=4.0),
    "concrete_wall_b": dict(tex="bv_concrete_wall_b", tint=[1.24, 1.18, 1.14, 1.0], tile=4.0),
    "concrete_wall_c": dict(tex="bv_concrete_wall_c", tint=[1.15, 1.18, 1.25, 1.0], tile=4.0),
    "concrete_block": dict(tex="bv_concrete_block", tint=[1.24, 1.21, 1.17, 1.0], tile=2.0),
    "concrete_floor": dict(tex="bv_concrete_floor", tint=[1.20, 1.17, 1.19, 1.0], tile=4.0),
    "corr_rust": dict(tex="bv_corr_rust", tint=[1.25, 1.19, 1.15, 1.0], tile=4.0),
    "corr_rust_b": dict(tex="bv_corr_rust_b", tint=[1.25, 1.19, 1.15, 1.0], tile=4.0),
    "corr_teal": dict(tex="bv_corr_teal", tint=[1.18, 1.24, 1.24, 1.0], tile=4.0),
    "corr_green": dict(tex="bv_corr_green", tint=[1.18, 1.24, 1.18, 1.0], tile=4.0),
    "metal_plate": dict(tex="bv_metal_plate", tint=[1.15, 1.17, 1.24, 1.0], tile=2.0),
    "metal_grate": dict(tex="bv_metal_grate", tint=[1.10, 1.14, 1.16, 1.0], tile=2.0),
    "shutter": dict(tex="bv_shutter", tint=[1.15, 1.15, 1.10, 1.0], tile=2.5),
    "brick_old": dict(tex="bv_brick_old", tint=[1.25, 1.20, 1.15, 1.0], tile=3.0),
    "brick_old_b": dict(tex="bv_brick_old_b", tint=[1.25, 1.17, 1.12, 1.0], tile=3.0),
    "wood_old": dict(tex="bv_wood_old", tint=[1.18, 1.12, 1.06, 1.0], tile=2.0),
    "roof_bitumen": dict(tex="bv_roof_bitumen", tint=[1.20, 1.20, 1.25, 1.0], tile=4.0),
    "hazard": dict(tex="bv_hazard", tint=[1.20, 1.20, 1.20, 1.0], tile=1.0),
    "asphalt_road": dict(tex="bv_asphalt_b", tint=[1.20, 1.21, 1.25, 1.0], tile=4.0),
    # --- container corrugation with colour tints (bv_container) ----------
    "container_rust": dict(tex="bv_container", tint=[1.18, 0.56, 0.29, 1.0], tile=6.0),
    "container_teal": dict(tex="bv_container", tint=[0.40, 0.98, 0.98, 1.0], tile=6.0),
    "container_ochre": dict(tex="bv_container", tint=[1.18, 0.92, 0.45, 1.0], tile=6.0),
    "container_graphite": dict(tex="bv_container", tint=[0.50, 0.55, 0.62, 1.0], tile=6.0),
    "container_bordeaux": dict(tex="bv_container", tint=[0.94, 0.40, 0.44, 1.0], tile=6.0),
    "container_green": dict(tex="bv_container", tint=[0.53, 0.88, 0.53, 1.0], tile=6.0),
    # --- flat painted colours on the neutral detail-noise texture --------
    "flat_crane": dict(tex="bv_detail_noise", tint=[0.93, 0.58, 0.10, 1.0], tile=2.0),
    "flat_steel": dict(tex="bv_detail_noise", tint=[0.23, 0.25, 0.29, 1.0], tile=2.0),
    "flat_steel_light": dict(tex="bv_detail_noise", tint=[0.42, 0.45, 0.48, 1.0], tile=2.0),
    "flat_concrete": dict(tex="bv_detail_noise", tint=[0.56, 0.55, 0.50, 1.0], tile=2.0),
    "flat_glass": dict(tex="bv_detail_noise", tint=[0.07, 0.15, 0.21, 1.0], tile=2.0),
    "flat_cable": dict(tex="bv_detail_noise", tint=[0.09, 0.09, 0.10, 1.0], tile=2.0),
    "flat_rust": dict(tex="bv_detail_noise", tint=[0.52, 0.22, 0.09, 1.0], tile=2.0),
    "flat_red": dict(tex="bv_detail_noise", tint=[0.78, 0.10, 0.08, 1.0], tile=2.0),
    "flat_white": dict(tex="bv_detail_noise", tint=[0.86, 0.85, 0.82, 1.0], tile=2.0),
    "flat_green": dict(tex="bv_detail_noise", tint=[0.34, 0.38, 0.31, 1.0], tile=2.0),
    "flat_booth": dict(tex="bv_detail_noise", tint=[0.34, 0.38, 0.31, 1.0], tile=2.0),
    "flat_yellow": dict(tex="bv_detail_noise", tint=[0.92, 0.70, 0.16, 1.0], tile=2.0),
    "flat_dark": dict(tex="bv_detail_noise", tint=[0.13, 0.14, 0.16, 1.0], tile=2.0),
    "flat_orange": dict(tex="bv_detail_noise", tint=[1.00, 0.42, 0.08, 1.0], tile=2.0),
    "flat_rubber": dict(tex="bv_detail_noise", tint=[0.06, 0.06, 0.07, 1.0], tile=2.0),
    "flat_maroon": dict(tex="bv_detail_noise", tint=[0.42, 0.12, 0.12, 1.0], tile=2.0),
    "flat_tower": dict(tex="bv_detail_noise", tint=[0.34, 0.38, 0.39, 1.0], tile=2.0),
    # --- self-lit (class 1 with emissive) ---------------------------------
    "bulb_warm": dict(tex="bv_detail_noise", tint=[1.00, 0.64, 0.34, 1.0],
                      emissive=2.6, tile=2.0),
    # --- fullbright emissive (class 3) ------------------------------------
    "em_warm": dict(variant="emissive", tex="bv_detail_noise",
                    tint=[1.00, 0.80, 0.52, 1.0], emissive=3.0, tile=2.0),
    "em_cold": dict(variant="emissive", tex="bv_detail_noise",
                    tint=[0.78, 0.88, 1.00, 1.0], emissive=2.6, tile=2.0),
    "em_red": dict(variant="emissive", tex="bv_detail_noise",
                   tint=[1.00, 0.06, 0.05, 1.0], emissive=4.0, tile=2.0),
    "em_fire": dict(variant="emissive", tex="bv_detail_noise",
                    tint=[1.00, 0.40, 0.10, 1.0], emissive=2.5, tile=2.0),
    "em_screen": dict(variant="emissive", tex="bv_detail_noise",
                      tint=[0.45, 0.72, 1.00, 1.0], emissive=2.0, tile=2.0),
    "em_neon_magenta": dict(variant="emissive", tex="bv_detail_noise",
                            tint=[1.00, 0.12, 0.55, 1.0], emissive=4.0, tile=2.0),
    "em_neon_cyan": dict(variant="emissive", tex="bv_detail_noise",
                         tint=[0.20, 0.90, 1.00, 1.0], emissive=4.0, tile=2.0),
    "em_neon_warm": dict(variant="emissive", tex="bv_detail_noise",
                         tint=[1.00, 0.72, 0.30, 1.0], emissive=4.0, tile=2.0),
    "em_gate_amber": dict(variant="emissive", tex="bv_detail_noise",
                          tint=[1.00, 0.65, 0.25, 1.0], emissive=1.5, tile=2.0),
    "em_gate_cyan": dict(variant="emissive", tex="bv_detail_noise",
                         tint=[0.20, 0.85, 1.00, 1.0], emissive=1.4, tile=2.0),
    # --- additive glow halos (class 1 + ADDITIVE, transparent pass) -------
    "glow_warm": dict(variant="glow", tex="bv_glow_radial",
                      tint=[1.00, 0.62, 0.32, 1.0], emissive=1.8, tile=1.0),
    "glow_amber": dict(variant="glow", tex="bv_glow_radial",
                       tint=[1.00, 0.72, 0.30, 1.0], emissive=1.8, tile=1.0),
    "glow_cold": dict(variant="glow", tex="bv_glow_radial",
                      tint=[0.78, 0.86, 1.00, 1.0], emissive=1.6, tile=1.0),
    "glow_red": dict(variant="glow", tex="bv_glow_radial",
                     tint=[1.00, 0.06, 0.05, 1.0], emissive=2.4, tile=1.0),
    "glow_cyan": dict(variant="glow", tex="bv_glow_radial",
                      tint=[0.20, 0.90, 1.00, 1.0], emissive=1.8, tile=1.0),
    "glow_magenta": dict(variant="glow", tex="bv_glow_radial",
                         tint=[1.00, 0.12, 0.55, 1.0], emissive=1.8, tile=1.0),
    # --- alpha-tested decals (masked class 2) -----------------------------
    "decal_graffiti": dict(variant="masked", tex="bv_graffiti_atlas",
                           tint=[1.0, 1.0, 1.0, 1.0], alpha_ref=0.35,
                           emissive=0.35, tile=1.0),
    "decal_zone": dict(variant="masked", tex="bv_zone_sign_atlas",
                       tint=[1.0, 1.0, 1.0, 1.0], alpha_ref=0.4,
                       emissive=0.45, tile=1.0),
    "decal_arrow": dict(variant="masked", tex="bv_arrow_decal",
                        tint=[1.0, 1.0, 1.0, 1.0], alpha_ref=0.35,
                        emissive=0.7, tile=1.0),
    "decal_arrow_mag": dict(variant="masked", tex="bv_arrow_decal_magenta",
                            tint=[1.0, 1.0, 1.0, 1.0], alpha_ref=0.35,
                            emissive=0.7, tile=1.0),
}

# Textures referenced by the level (must stay <= 32 for the T-006b budget).
USED_TEXTURES = sorted({sp["tex"] for sp in MAT_SPECS.values()} |
                       {"bv_detail_noise"})


def material(key: str) -> dict:
    sp = MAT_SPECS[key]
    m = {"id": "mat://bv2/%s" % key,
         "variant": sp.get("variant", "vertexlit")}
    m["diffuse"] = TEX % sp["tex"]
    if sp.get("detail"):
        m["detail"] = TEX % "bv_detail_noise"
    m["tint"] = [float(x) for x in sp.get("tint", [1, 1, 1, 1])]
    if sp.get("emissive") is not None:
        m["emissive"] = float(sp["emissive"])
    if "uv_scale" in sp:
        m["uv_scale"] = [float(x) for x in sp["uv_scale"]]
    if "alpha_ref" in sp:
        m["alpha_ref"] = float(sp["alpha_ref"])
    return m


def tile_of(mat_key: str) -> float:
    return float(MAT_SPECS[mat_key].get("tile", 2.0))


def yaw_quat(yaw_deg: float):
    a = math.radians(-float(yaw_deg)) * 0.5
    return [0.0, math.sin(a), 0.0, math.cos(a)]


def yaw_rot(x: float, z: float, yaw_deg: float):
    """Rotate canonical (x, z) by the level yaw convention (0 = -Z)."""
    a = math.radians(yaw_deg)
    c = math.cos(a)
    s = math.sin(a)
    return (x * c - z * s, x * s + z * c)


def _box_uv(p, n, tile):
    ax, ay, az = abs(n[0]), abs(n[1]), abs(n[2])
    if az >= ax and az >= ay:
        return (p[0] / tile, p[1] / tile)
    if ax >= ay:
        return (p[2] / tile, p[1] / tile)
    return (p[0] / tile, p[2] / tile)


class GeoBuilder:
    """Accumulates world-space triangles into (mesh_name, material) buckets."""

    def __init__(self):
        self.buckets = {}

    def tri(self, mesh, mat, a, b, c):
        self.buckets.setdefault((mesh, mat), []).append((a, b, c))

    def quad(self, mesh, mat, pts, uvs):
        p0, p1, p2, p3 = pts
        u0, u1, u2, u3 = uvs
        self.tri(mesh, mat, (p0, u0), (p1, u1), (p2, u2))
        self.tri(mesh, mat, (p0, u0), (p2, u2), (p3, u3))

    def tri_count(self):
        return sum(len(v) for v in self.buckets.values())

    def box(self, mesh, mat, cx, cy, cz, sx, sy, sz, tile=None, faces="all"):
        t = tile if tile is not None else tile_of(mat)
        hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
        x0, x1 = cx - hx, cx + hx
        y0, y1 = cy - hy, cy + hy
        z0, z1 = cz - hz, cz + hz
        defs = []
        if "all" in faces or "+z" in faces:
            defs.append(([(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)], (0, 0, 1)))
        if "all" in faces or "-z" in faces:
            defs.append(([(x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0)], (0, 0, -1)))
        if "all" in faces or "+x" in faces:
            defs.append(([(x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1)], (1, 0, 0)))
        if "all" in faces or "-x" in faces:
            defs.append(([(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)], (-1, 0, 0)))
        if "all" in faces or "+y" in faces:
            defs.append(([(x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0)], (0, 1, 0)))
        if "all" in faces or "-y" in faces:
            defs.append(([(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)], (0, -1, 0)))
        for pts, n in defs:
            uvs = [_box_uv(p, n, t) for p in pts]
            self.quad(mesh, mat, pts, uvs)

    def quad_face(self, mesh, mat, cx, cy, cz, w, h, facing,
                  cell=None, cols=1, rows=1, tile=None):
        """Axis-aligned planar quad with tiling or an atlas cell."""
        if cell is not None:
            col, row = cell
            u0, u1 = col / cols, (col + 1) / cols
            v0, v1 = row / rows, (row + 1) / rows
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
        else:
            raise ValueError("bad facing %r" % facing)
        if cell is not None:
            uvs = [(u0, v1), (u1, v1), (u1, v0), (u0, v0)]
        else:
            # world-tiled UVs: horizontal along the face, v = up/plan
            if facing in ("+y", "-y"):
                uvs = [(p[0] / t, p[2] / t) for p in pts]
            elif facing in ("+z", "-z"):
                uvs = [(p[0] / t, p[1] / t) for p in pts]
            else:
                uvs = [(p[2] / t, p[1] / t) for p in pts]
        self.quad(mesh, mat, pts, uvs)

    def decal(self, mat, cx, cy, cz, w, h, facing, cell, cols, rows):
        idx = int(cell)
        col, row = idx % cols, idx // cols
        self.quad_face("fx_decal", mat, cx, cy, cz, w, h, facing,
                       cell=(col, row), cols=cols, rows=rows)

    def halo(self, color_mat, cx, cy, cz, w, h, yaw=0.0):
        """Two crossed additive cards with full 0..1 radial UVs."""
        mesh = "fx_glow"
        hw, hh = w * 0.5, h * 0.5
        for extra in (0.0, 90.0):
            pts = []
            for lx, ly in ((-hw, -hh), (hw, -hh), (hw, hh), (-hw, hh)):
                rx, rz = yaw_rot(lx, 0.0, yaw + extra)
                pts.append((cx + rx, cy + ly, cz + rz))
            uvs = [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)]
            self.quad(mesh, color_mat, pts, uvs)

    def cyl(self, mesh, mat, cx, cz, y0, y1, r0, r1, sides=16,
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
            self.quad(mesh, mat,
                      [p00, p10, p11, p01],
                      [(u0, y0 / t), (u0, y1 / t), (u1, y1 / t), (u1, y0 / t)])
        if caps and r1 > 1e-6:
            top_c = (cx, y1, cz)
            for i in range(sides):
                a0 = 2.0 * math.pi * i / sides
                a1 = 2.0 * math.pi * (i + 1) / sides
                p0 = (cx + r1 * math.cos(a0), y1, cz + r1 * math.sin(a0))
                p1 = (cx + r1 * math.cos(a1), y1, cz + r1 * math.sin(a1))
                uv = lambda p: (p[0] / t, p[2] / t)
                self.tri(mesh, mat, (top_c, uv(top_c)), (p1, uv(p1)), (p0, uv(p0)))
        if cap_bottom and r0 > 1e-6:
            bot_c = (cx, y0, cz)
            for i in range(sides):
                a0 = 2.0 * math.pi * i / sides
                a1 = 2.0 * math.pi * (i + 1) / sides
                p0 = (cx + r0 * math.cos(a0), y0, cz + r0 * math.sin(a0))
                p1 = (cx + r0 * math.cos(a1), y0, cz + r0 * math.sin(a1))
                uv = lambda p: (p[0] / t, p[2] / t)
                self.tri(mesh, mat, (bot_c, uv(bot_c)), (p0, uv(p0)), (p1, uv(p1)))

    def cyl_x(self, mesh, mat, cx, cy, cz, length, radius, sides=12,
              caps=True, tile=None):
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
                      [(u0, 0.0), (u1, 0.0), (u1, length / t), (u0, length / t)])
        if caps:
            for xx, sign in ((x1, 1.0), (x0, -1.0)):
                cc = (xx, cy, cz)
                for i in range(sides):
                    a0 = 2.0 * math.pi * i / sides
                    a1 = 2.0 * math.pi * (i + 1) / sides
                    p0 = (xx, cy + radius * math.cos(a0), cz + radius * math.sin(a0))
                    p1 = (xx, cy + radius * math.cos(a1), cz + radius * math.sin(a1))
                    uv = lambda p: (p[1] / t, p[2] / t)
                    if sign > 0:
                        self.tri(mesh, mat, (cc, uv(cc)), (p0, uv(p0)), (p1, uv(p1)))
                    else:
                        self.tri(mesh, mat, (cc, uv(cc)), (p1, uv(p1)), (p0, uv(p0)))

    def cyl_z(self, mesh, mat, cx, cy, cz, length, radius, sides=12,
              caps=True, tile=None):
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
                      [(u0, 0.0), (u1, 0.0), (u1, length / t), (u0, length / t)])
        if caps:
            for zz, sign in ((z1, 1.0), (z0, -1.0)):
                cc = (cx, cy, zz)
                for i in range(sides):
                    a0 = 2.0 * math.pi * i / sides
                    a1 = 2.0 * math.pi * (i + 1) / sides
                    p0 = (cx + radius * math.cos(a0), cy + radius * math.sin(a0), zz)
                    p1 = (cx + radius * math.cos(a1), cy + radius * math.sin(a1), zz)
                    uv = lambda p: (p[0] / t, p[1] / t)
                    if sign > 0:
                        self.tri(mesh, mat, (cc, uv(cc)), (p0, uv(p0)), (p1, uv(p1)))
                    else:
                        self.tri(mesh, mat, (cc, uv(cc)), (p1, uv(p1)), (p0, uv(p0)))


# ---------------------------------------------------------------- models ----

_OBJ_CACHE = {}


def _find_obj(kind: str, asset_id: str) -> Path:
    base = SRC_CUSTOM if kind == "custom" else SRC_CC0
    if kind == "custom":
        p = base / asset_id / (asset_id + ".obj")
        if not p.is_file():
            raise FileNotFoundError(p)
        return p
    cands = sorted((base / asset_id).glob("*.obj"))
    if not cands:
        raise FileNotFoundError(base / asset_id)
    return cands[0]


def _parse_obj(path: Path):
    key = str(path)
    if key in _OBJ_CACHE:
        return _OBJ_CACHE[key]
    verts = []
    uvs = []
    faces = []
    cur_g = None
    cur_m = None
    with open(path, encoding="utf-8", errors="replace") as fh:
        for line in fh:
            if not line or line[0] == "#":
                continue
            parts = line.split()
            if not parts:
                continue
            kw = parts[0]
            if kw == "v" and len(parts) >= 4:
                verts.append((float(parts[1]), float(parts[2]), float(parts[3])))
            elif kw == "vt" and len(parts) >= 3:
                uvs.append((float(parts[1]), float(parts[2])))
            elif kw == "g":
                cur_g = parts[1] if len(parts) >= 2 else None
            elif kw == "o":
                cur_g = parts[1] if len(parts) >= 2 else None
            elif kw == "usemtl":
                cur_m = parts[1] if len(parts) >= 2 else None
            elif kw == "f" and len(parts) >= 4:
                corners = []
                for tok in parts[1:]:
                    sp = tok.split("/")
                    vi = int(sp[0])
                    ti = int(sp[1]) if len(sp) > 1 and sp[1] else 0
                    if vi < 0:
                        vi = len(verts) + vi
                    else:
                        vi -= 1
                    if ti < 0:
                        ti = len(uvs) + ti
                    elif ti > 0:
                        ti -= 1
                    else:
                        ti = -1
                    corners.append((vi, ti))
                faces.append((cur_g, cur_m, corners))
    data = (verts, uvs, faces)
    _OBJ_CACHE[key] = data
    return data


def _mat_lookup(mat_map: dict, name):
    if name in mat_map:
        return mat_map[name]
    if name is not None:
        for k, v in mat_map.items():
            if k.endswith("*") and name.startswith(k[:-1]):
                return v
    if "*" in mat_map:
        return mat_map["*"]
    raise KeyError("no material mapping for %r" % (name,))


def merge_model(g: GeoBuilder, mesh: str, kind: str, asset_id: str,
                pos, yaw=0.0, scale=(1.0, 1.0, 1.0), mat_map=None,
                only_groups=None, skip_groups=(), uv_default=(0.5, 0.5)):
    """Merge a Blender-frame source OBJ into world-space static geometry."""
    path = _find_obj(kind, asset_id)
    verts, uvs, faces = _parse_obj(path)
    mat_map = mat_map or {"*": "flat_steel"}
    only = set(only_groups) if only_groups is not None else None
    skip = set(skip_groups)
    sx, sy, sz = scale
    px, py, pz = pos
    cache = {}
    for group, usemtl, corners in faces:
        if only is not None and group not in only:
            continue
        if group in skip:
            continue
        mk = _mat_lookup(mat_map, usemtl)
        if mk is None:
            continue
        tri_pts = []
        for vi, ti in corners[:3]:
            if vi not in cache:
                xb, yb, zb = verts[vi]
                # documented --axes blender rotation: (x,y,z)_b -> (-x, z, y)
                x, y, z = -xb * sx, zb * sy, yb * sz
                rx, rz = yaw_rot(x, z, yaw)
                cache[vi] = (px + rx, py + y, pz + rz)
            if ti >= 0 and ti < len(uvs):
                uv = uvs[ti]
            else:
                uv = uv_default
            tri_pts.append((cache[vi], uv))
        if len(corners) > 3:
            v0, uv0 = tri_pts[0]
            rest = []
            for vi, ti in corners[1:]:
                if vi not in cache:
                    xb, yb, zb = verts[vi]
                    x, y, z = -xb * sx, zb * sy, yb * sz
                    rx, rz = yaw_rot(x, z, yaw)
                    cache[vi] = (px + rx, py + y, pz + rz)
                uv = uvs[ti] if 0 <= ti < len(uvs) else uv_default
                rest.append((cache[vi], uv))
            for i in range(1, len(rest) - 1):
                g.tri(mesh, mk, (v0, uv0), rest[i - 1], rest[i])
        else:
            if len(tri_pts) == 3:
                g.tri(mesh, mk, tri_pts[0], tri_pts[1], tri_pts[2])


def merge_custom(g: GeoBuilder, mesh: str, asset_id: str, pos, yaw=0.0,
                 scale=(1.0, 1.0, 1.0), mat_map=None, only_groups=None,
                 skip_groups=()):
    merge_model(g, mesh, "custom", asset_id, pos, yaw, scale, mat_map,
                only_groups=only_groups, skip_groups=skip_groups)


def merge_cc0(g: GeoBuilder, mesh: str, asset_id: str, pos, yaw=0.0,
              scale=(1.0, 1.0, 1.0), mat_map=None, only_groups=None,
              skip_groups=()):
    merge_model(g, mesh, "cc0", asset_id, pos, yaw, scale, mat_map,
                only_groups=only_groups, skip_groups=skip_groups)


def merge_container(g: GeoBuilder, mesh: str, pos, yaw=0.0, color_mat="container_rust",
                    sx=6.13, sy=2.59, sz=2.44, fit=False):
    """Merge one 20ft container; fit=True scales it to the 6.0x2.6x2.4 collider."""
    if fit:
        sx, sy, sz = 6.0 / 6.13, 2.6 / 2.59, 2.4 / 2.44
    merge_cc0(g, mesh, "g3d_container_20ft", pos, yaw, (sx, sy, sz),
              mat_map={"shipping-container_body_pbr_001": color_mat})


def obj_bytes(g: GeoBuilder, mesh: str, mat: str) -> str:
    """Deterministic OBJ text for one (mesh, material) bucket."""
    tris = g.buckets[(mesh, mat)]
    lines = ["# bando_v2 T-006b merged art", "o art", "g art",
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


def bucket_name(mesh: str, mat: str) -> str:
    return "%s__%s" % (mesh, mat)


def mesh_ref(mesh: str, mat: str) -> str:
    return "mesh://levels/bando_v2/art/%s__art.mtmesh" % bucket_name(mesh, mat)
