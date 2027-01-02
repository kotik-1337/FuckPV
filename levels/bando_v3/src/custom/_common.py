"""bv3 _common.py - deterministic bando_v3 authoring geometry + Blender scene writer.

T-011-nemotron-new-levels.  Blender is an authoring tool only: each
``build_<id>.py`` script loads this module inside headless Blender, builds an
in-memory model, writes a temporary ``.blend`` plus the committed
``asset.json``; ``tools/blender/export_scene.py`` then exports neutral
canonical OBJ/MTL + ``manifest.json`` into the asset folder.

Coordinate contract
-------------------
All geometry is authored directly in the **canonical mtlvl frame**
(metres, right-handed: +X east/right, +Y up, +Z south/back; forward = -Z).
``write_blend`` maps canonical -> Blender authoring frame with the inverse of
the skill's fixed rotation::

    (x_b, y_b, z_b) = (-x_c, z_c, y_c)   det = +1

and ``tools/blender/export_scene.py`` maps back 1:1 to canonical, so the
exported OBJ is already canonical and is imported with ``--axes canonical``.
Winding/normals are preserved (proper rotation).  Standing assets sit on y=0
and are centred on x=z=0 unless documented in ``asset.json`` placement.

UVs: world-scale planar/box mapping (1 UV unit = ``tile`` metres, default 4 m)
for surfaces; full 0..1 UVs for cards/decals/text are not needed (text uses
flat-tint sign materials).  Textures are assigned in ``level.json`` by T-012.
"""
from __future__ import annotations

import argparse
import json
import math
import os
import sys
from pathlib import Path

ASSET_ID = ""
AUTHOR = "FuckPV content (T-011-nemotron-new-levels)"
LICENSE = "CC0-1.0"
SOURCE_URL = "https://github.com/kotik-1337/FuckPV"
TASK_REF = "T-011-nemotron-new-levels"
GENERATOR = "Blender 5.3 headless build_<id>.py (bv3 _common.py) + tools/blender/export_scene.py"

# --------------------------------------------------------------------------- #
# Palette (palette.md => linear RGB; sRGB->linear standard formula)
# --------------------------------------------------------------------------- #


def _srgb_to_linear(v: float) -> float:
    v = max(0.0, min(1.0, float(v)))
    if v <= 0.04045:
        return v / 12.92
    return ((v + 0.055) / 1.055) ** 2.4


def hex_lin(value: str):
    s = value.lstrip("#")
    return tuple(round(_srgb_to_linear(int(s[i:i + 2], 16) / 255.0), 6)
                 for i in (0, 2, 4))


# Material palette: name -> (hex, variant, emissive, alpha).
# Variants follow the level schema: prop / emissive / glow / masked.
_MAT_DEFS = {
    "mat_brick": ("#7f4c3a", "prop", 0.0, 1.0),
    "mat_brick_light": ("#8a5a45", "prop", 0.0, 1.0),
    "mat_brick_soot": ("#6e4334", "prop", 0.0, 1.0),
    "mat_concrete": ("#8c8d88", "prop", 0.0, 1.0),
    "mat_concrete_light": ("#a09f97", "prop", 0.0, 1.0),
    "mat_concrete_dark": ("#666762", "prop", 0.0, 1.0),
    "mat_asphalt": ("#3f4143", "prop", 0.0, 1.0),
    "mat_dirt": ("#5c4f3e", "prop", 0.0, 1.0),
    "mat_grass_dry": ("#8a7f52", "prop", 0.0, 1.0),
    "mat_wood_fence": ("#6b5a45", "prop", 0.0, 1.0),
    "mat_wood_grey": ("#7a7062", "prop", 0.0, 1.0),
    "mat_wood_dark": ("#4f4335", "prop", 0.0, 1.0),
    "mat_metal": ("#4a5054", "prop", 0.0, 1.0),
    "mat_metal_light": ("#8b9296", "prop", 0.0, 1.0),
    "mat_metal_dark": ("#2f3336", "prop", 0.0, 1.0),
    "mat_roof_rust": ("#5a4634", "prop", 0.0, 1.0),
    "mat_roof_metal": ("#4b4a48", "prop", 0.0, 1.0),
    "mat_rust": ("#7a4526", "prop", 0.0, 1.0),
    "mat_rust_light": ("#a05a2c", "prop", 0.0, 1.0),
    "mat_paint_green": ("#5f7a63", "prop", 0.0, 1.0),
    "mat_paint_blue": ("#5b7d8c", "prop", 0.0, 1.0),
    "mat_paint_yellow": ("#b9a45a", "prop", 0.0, 1.0),
    "mat_paint_red": ("#8f3d32", "prop", 0.0, 1.0),
    "mat_paint_white": ("#c4c1b2", "prop", 0.0, 1.0),
    "mat_corr_rust": ("#6c4b37", "prop", 0.0, 1.0),
    "mat_corr_teal_faded": ("#6f8a8c", "prop", 0.0, 1.0),
    "mat_corr_green_faded": ("#677a66", "prop", 0.0, 1.0),
    "mat_slate": ("#6c7375", "prop", 0.0, 1.0),
    "mat_glass_dark": ("#2b3336", "prop", 0.0, 1.0),
    "mat_glass_blocks": ("#7d9490", "prop", 0.0, 1.0),
    "mat_puddle": ("#2f3a3d", "prop", 0.0, 1.0),
    "mat_rubber": ("#1c1d1e", "prop", 0.0, 1.0),
    "mat_car_rust": ("#6b4a38", "prop", 0.0, 1.0),
    "mat_plain_dark": ("#1e2224", "prop", 0.0, 1.0),
    "mat_plain_white": ("#c9c6b8", "prop", 0.0, 1.0),
    # Signs / enamel: research 18 palette, NON-emissive (T-019: no glowing
    # signs; red is a muted accent #96342b only, never a full red plate).
    "mat_sign_white": ("#d8d4c4", "prop", 0.0, 1.0),
    "mat_sign_yellow": ("#c9a646", "prop", 0.0, 1.0),
    "mat_sign_white_lit": ("#d8d4c4", "prop", 0.0, 1.0),
    "mat_sign_yellow_lit": ("#c9a646", "prop", 0.0, 1.0),
    "mat_sign_dark": ("#2e3536", "prop", 0.0, 1.0),
    # Emissive lamps / beacons (design 11.2)
    "mat_sodium_lamp": ("#ffb45a", "emissive", 2.0, 1.0),
    "mat_cold_lamp": ("#cfe0ea", "emissive", 1.7, 1.0),
    "mat_beacon_red": ("#ff5a4a", "emissive", 2.8, 1.0),
    "mat_glow_warm": ("#ffb45a", "glow", 1.8, 1.0),
    "mat_glow_cold": ("#cfe0ea", "glow", 1.6, 1.0),
    "mat_glow_red": ("#ff5a4a", "glow", 2.4, 1.0),
    # Nature cards (alpha-tested; texture bv3_weed_atlas in level materials)
    "mat_weed_card": ("#8a7f52", "masked", 0.0, 1.0),
    "mat_weed_card_b": ("#6e6f4a", "masked", 0.0, 1.0),
    # Structural dark / coal / misc
    "mat_coal": ("#262628", "prop", 0.0, 1.0),
    "mat_canvas": ("#6f7f76", "prop", 0.0, 1.0),
    "mat_water_tank": ("#6f7c7d", "prop", 0.0, 1.0),
}

MATERIALS = {}
for _name, (_hex, _variant, _em, _alpha) in _MAT_DEFS.items():
    MATERIALS[_name] = {
        "rgb": hex_lin(_hex),
        "hex": _hex,
        "variant": _variant,
        "emissive": _em,
        "alpha": _alpha,
    }

CUBE_FACES = (
    (((1, -1, 1), (1, -1, -1), (1, 1, -1), (1, 1, 1)), (1, 0, 0)),
    (((-1, -1, -1), (-1, -1, 1), (-1, 1, 1), (-1, 1, -1)), (-1, 0, 0)),
    (((-1, 1, -1), (-1, 1, 1), (1, 1, 1), (1, 1, -1)), (0, 1, 0)),
    (((-1, -1, 1), (-1, -1, -1), (1, -1, -1), (1, -1, 1)), (0, -1, 0)),
    (((-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1)), (0, 0, 1)),
    (((1, -1, -1), (-1, -1, -1), (-1, 1, -1), (1, 1, -1)), (0, 0, -1)),
)

# --------------------------------------------------------------------------- #
# Vector helpers
# --------------------------------------------------------------------------- #


def vadd(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def vsub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def vmul(a, s):
    return (a[0] * s, a[1] * s, a[2] * s)


def vdot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def vcross(a, b):
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def vlen(a):
    return math.sqrt(vdot(a, a))


def vnorm(a):
    length = vlen(a)
    if length < 1e-12:
        return (0.0, 1.0, 0.0)
    return (a[0] / length, a[1] / length, a[2] / length)


def basis_from_axis(direction):
    """Right-handed orthonormal basis (ex, ey, ez) with ez along direction."""
    ez = vnorm(direction)
    ref = (0.0, 0.0, 1.0) if abs(ez[1]) < 0.92 else (1.0, 0.0, 0.0)
    ex = vnorm(vcross(ref, ez))
    ey = vcross(ez, ex)
    return ex, ey, ez


def yaw_point(x, z, yaw_deg):
    """Rotate (x, z) about +Y by yaw degrees (0 => +Z south facing)."""
    a = math.radians(float(yaw_deg))
    c, s = math.cos(a), math.sin(a)
    return (x * c + z * s, -x * s + z * c)


def slug(text: str) -> str:
    import re
    s = re.sub(r"[^a-z0-9_.-]+", "_", str(text).strip().lower()).strip("._-")
    return s or "part"


# --------------------------------------------------------------------------- #
# Part / Model
# --------------------------------------------------------------------------- #


class Part:
    def __init__(self, name, material, collider=False):
        self.name = str(name)
        self.material = str(material)
        self.collider = bool(collider)
        self.tris = []  # each: (c0, c1, c2), c=(x,y,z,u,v)

    @property
    def tri_count(self):
        return len(self.tris)

    def add_tri(self, c0, c1, c2):
        self.tris.append((c0, c1, c2))

    def add_quad(self, q0, q1, q2, q3, uvs=None):
        if uvs is None:
            uvs = ((0, 0), (1, 0), (1, 1), (0, 1))
        c = [
            (q0[0], q0[1], q0[2], uvs[0][0], uvs[0][1]),
            (q1[0], q1[1], q1[2], uvs[1][0], uvs[1][1]),
            (q2[0], q2[1], q2[2], uvs[2][0], uvs[2][1]),
            (q3[0], q3[1], q3[2], uvs[3][0], uvs[3][1]),
        ]
        self.add_tri(c[0], c[1], c[2])
        self.add_tri(c[0], c[2], c[3])


def _box_uv(p, n, tile):
    ax, ay, az = abs(n[0]), abs(n[1]), abs(n[2])
    if ay >= ax and ay >= az:
        return (p[0] / tile, p[2] / tile)
    if ax >= az:
        return (p[2] / tile, p[1] / tile)
    return (p[0] / tile, p[1] / tile)


class Model:
    def __init__(self, asset_id, title, material_names=None, display_name=None):
        self.asset_id = asset_id
        self.title = title
        self.display_name = display_name or title
        names = list(material_names or [])
        self.materials = {}
        for n in names:
            if n not in MATERIALS:
                raise KeyError("unknown material %r" % (n,))
            self.materials[n] = dict(MATERIALS[n])
        self.parts = []
        self._index = {}
        self.colliders = []
        self.placement = {}
        self.notes = ""
        self.origin_note = "base y=0; centred on x=z=0"
        self.aabb_override = None

    def part(self, name, material, collider=False):
        if material not in self.materials:
            self.materials[material] = dict(MATERIALS[material])
        if name in self._index:
            p = self.parts[self._index[name]]
            if p.material != material:
                raise ValueError("part %r reused with another material" % name)
            if collider:
                p.collider = True
            return p
        p = Part(name, material, collider=collider)
        self._index[name] = len(self.parts)
        self.parts.append(p)
        return p

    @property
    def tri_count(self):
        return sum(p.tri_count for p in self.parts)

    def collider(self, center, half, note=""):
        c = [round(float(v), 4) for v in center]
        h = [round(float(v), 4) for v in half]
        rec = {"center": c, "half_extents": h}
        if note:
            rec["note"] = note
        self.colliders.append(rec)
        return rec

    # -- primitives -------------------------------------------------------- #

    def box(self, part, center, size, yaw=0.0, tile=4.0):
        cx, cy, cz = center
        hx, hy, hz = size[0] * 0.5, size[1] * 0.5, size[2] * 0.5
        a = math.radians(float(yaw))
        ca, sa = math.cos(a), math.sin(a)
        for face, n in CUBE_FACES:
            pts = []
            for lx, ly, lz in face:
                dx, dy, dz = lx * hx, ly * hy, lz * hz
                x = cx + dx * ca + dz * sa
                z = cz - dx * sa + dz * ca
                pts.append((x, cy + dy, z))
            # normal in world (rotate local normal by yaw)
            nx = n[0] * ca + n[2] * sa
            nz = -n[0] * sa + n[2] * ca
            wn = (nx, n[1], nz)
            uvs = [_box_uv(p, wn, tile) for p in pts]
            part.add_quad(pts[0], pts[1], pts[2], pts[3], uvs)

    def box_bounds(self, part, x0, x1, y0, y1, z0, z1, tile=4.0):
        self.box(part, ((x0 + x1) * 0.5, (y0 + y1) * 0.5, (z0 + z1) * 0.5),
                 (x1 - x0, y1 - y0, z1 - z0), tile=tile)

    def quad(self, part, pts, uvs=None):
        part.add_quad(pts[0], pts[1], pts[2], pts[3], uvs)

    def box_oriented(self, part, center, size, ex, ey, ez, tile=4.0):
        hx, hy, hz = size[0] * 0.5, size[1] * 0.5, size[2] * 0.5
        cx, cy, cz = center

        def w(lx, ly, lz):
            return (
                cx + ex[0] * lx + ey[0] * ly + ez[0] * lz,
                cy + ex[1] * lx + ey[1] * ly + ez[1] * lz,
                cz + ex[2] * lx + ey[2] * ly + ez[2] * lz,
            )

        for face, n in CUBE_FACES:
            pts = [w(lx * hx, ly * hy, lz * hz) for lx, ly, lz in face]
            wn = (
                ex[0] * n[0] + ey[0] * n[1] + ez[0] * n[2],
                ex[1] * n[0] + ey[1] * n[1] + ez[1] * n[2],
                ex[2] * n[0] + ey[2] * n[1] + ez[2] * n[2],
            )
            uvs = [_box_uv(p, wn, tile) for p in pts]
            part.add_quad(pts[0], pts[1], pts[2], pts[3], uvs)

    def beam(self, part, a, b, width, depth=None, tile=4.0):
        if depth is None:
            depth = width
        a = tuple(a)
        b = tuple(b)
        direction = vsub(b, a)
        length = vlen(direction)
        if length < 1e-9:
            return
        ex, ey, ez = basis_from_axis(direction)
        mid = vmul(vadd(a, b), 0.5)
        self.box_oriented(part, mid, (width, depth, length), ex, ey, ez, tile=tile)

    def cylinder(self, part, a, b, radius, radius2=None, seg=8, caps=True, tile=4.0):
        if radius2 is None:
            radius2 = radius
        a = tuple(a)
        b = tuple(b)
        axis = vsub(b, a)
        if vlen(axis) < 1e-9:
            return
        ex, ey, ez = basis_from_axis(axis)

        def ring(center, r):
            out = []
            for j in range(seg):
                th = 2.0 * math.pi * j / seg
                ct, st = math.cos(th), math.sin(th)
                out.append((
                    center[0] + r * (ex[0] * ct + ey[0] * st),
                    center[1] + r * (ex[1] * ct + ey[1] * st),
                    center[2] + r * (ex[2] * ct + ey[2] * st),
                ))
            return out

        r0 = ring(a, radius)
        r1 = ring(b, radius2)
        length = vlen(axis)
        circ = max(1.0, 2.0 * math.pi * max(radius, radius2) / tile)
        for j in range(seg):
            jn = (j + 1) % seg
            u0 = j / seg * circ
            u1 = (j + 1) / seg * circ
            v0, v1 = 0.0, length / tile
            q0 = (r0[j][0], r0[j][1], r0[j][2], u0, v0)
            q1 = (r0[jn][0], r0[jn][1], r0[jn][2], u1, v0)
            q2 = (r1[jn][0], r1[jn][1], r1[jn][2], u1, v1)
            q3 = (r1[j][0], r1[j][1], r1[j][2], u0, v1)
            part.add_tri(q0, q1, q2)
            part.add_tri(q0, q2, q3)
        if caps:
            ca = (a[0], a[1], a[2])
            cb = (b[0], b[1], b[2])
            for j in range(seg):
                jn = (j + 1) % seg
                part.add_tri(
                    (ca[0], ca[1], ca[2], 0.5, 0.5),
                    (r0[jn][0], r0[jn][1], r0[jn][2], 0.0, 0.0),
                    (r0[j][0], r0[j][1], r0[j][2], 1.0, 0.0))
                part.add_tri(
                    (cb[0], cb[1], cb[2], 0.5, 0.5),
                    (r1[j][0], r1[j][1], r1[j][2], 0.0, 1.0),
                    (r1[jn][0], r1[jn][1], r1[jn][2], 1.0, 1.0))

    def tube(self, part, points, radius, seg=4, caps=False, tile=4.0):
        pts = [tuple(p) for p in points]
        if len(pts) < 2:
            return
        tangents = []
        for i in range(len(pts)):
            if i == 0:
                t = vsub(pts[1], pts[0])
            elif i == len(pts) - 1:
                t = vsub(pts[-1], pts[-2])
            else:
                t = vsub(pts[i + 1], pts[i - 1])
            tangents.append(vnorm(t))
        t0 = tangents[0]
        ref = (0.0, 0.0, 1.0) if abs(t0[1]) < 0.92 else (1.0, 0.0, 0.0)
        normal = vnorm(vcross(ref, t0))
        normals = [normal]
        for i in range(1, len(pts)):
            t = tangents[i]
            n = vsub(normals[-1], vmul(t, vdot(normals[-1], t)))
            if vlen(n) < 1e-8:
                ref = (0.0, 0.0, 1.0) if abs(t[1]) < 0.92 else (1.0, 0.0, 0.0)
                n = vcross(ref, t)
            normals.append(vnorm(n))
        rings = []
        for i, p in enumerate(pts):
            t = tangents[i]
            n = normals[i]
            b = vcross(t, n)
            ring = []
            for j in range(seg):
                th = 2.0 * math.pi * j / seg
                ct, st = math.cos(th), math.sin(th)
                off = vadd(vmul(n, radius * ct), vmul(b, radius * st))
                ring.append(vadd(p, off))
            rings.append(ring)
        # cumulative length for V
        dist = [0.0]
        for i in range(1, len(pts)):
            dist.append(dist[-1] + vlen(vsub(pts[i], pts[i - 1])))
        circ = max(1.0, 2.0 * math.pi * radius / tile)
        for i in range(len(pts) - 1):
            r0, r1 = rings[i], rings[i + 1]
            v0, v1 = dist[i] / tile, dist[i + 1] / tile
            for j in range(seg):
                jn = (j + 1) % seg
                u0, u1 = j / seg * circ, (j + 1) / seg * circ
                q0 = (r0[j][0], r0[j][1], r0[j][2], u0, v0)
                q1 = (r0[jn][0], r0[jn][1], r0[jn][2], u1, v0)
                q2 = (r1[jn][0], r1[jn][1], r1[jn][2], u1, v1)
                q3 = (r1[j][0], r1[j][1], r1[j][2], u0, v1)
                part.add_tri(q0, q1, q2)
                part.add_tri(q0, q2, q3)
        if caps:
            for end_i, outward in ((0, -1.0), (len(pts) - 1, 1.0)):
                center = pts[end_i]
                ring = rings[end_i]
                for j in range(seg):
                    jn = (j + 1) % seg
                    if outward > 0:
                        part.add_tri(
                            (center[0], center[1], center[2], 0.5, 0.5),
                            (ring[j][0], ring[j][1], ring[j][2], 0, 1),
                            (ring[jn][0], ring[jn][1], ring[jn][2], 1, 1))
                    else:
                        part.add_tri(
                            (center[0], center[1], center[2], 0.5, 0.5),
                            (ring[jn][0], ring[jn][1], ring[jn][2], 1, 0),
                            (ring[j][0], ring[j][1], ring[j][2], 0, 0))

    def sphere(self, part, center, radius, seg=8, rings=5):
        cx, cy, cz = center
        grid = []
        for i in range(rings + 1):
            theta = math.pi * i / rings
            st, ct = math.sin(theta), math.cos(theta)
            row = []
            for j in range(seg):
                phi = 2.0 * math.pi * j / seg
                row.append((
                    cx + radius * st * math.cos(phi),
                    cy + radius * ct,
                    cz + radius * st * math.sin(phi),
                ))
            grid.append(row)
        for i in range(rings):
            for j in range(seg):
                jn = (j + 1) % seg
                u0, u1 = j / seg, (j + 1) / seg
                v0, v1 = 1.0 - i / rings, 1.0 - (i + 1) / rings
                a = grid[i][j]
                b = grid[i][jn]
                c = grid[i + 1][jn]
                d = grid[i + 1][j]
                if i == 0:
                    part.add_tri((a[0], a[1], a[2], u0, v0),
                                 (c[0], c[1], c[2], u1, v1),
                                 (d[0], d[1], d[2], u0, v1))
                elif i == rings - 1:
                    part.add_tri((a[0], a[1], a[2], u0, v0),
                                 (b[0], b[1], b[2], u1, v0),
                                 (d[0], d[1], d[2], u0, v1))
                else:
                    part.add_quad(a, b, c, d,
                                  ((u0, v0), (u1, v0), (u1, v1), (u0, v1)))

    def card_quad(self, part, p0, p1, p2, p3, uv_rect=(0, 0, 1, 1)):
        """Vertical quad with explicit UV rect (u0,v0,u1,v1) for cards/decals."""
        u0, v0, u1, v1 = uv_rect
        part.add_quad(p0, p1, p2, p3,
                      ((u0, v1), (u1, v1), (u1, v0), (u0, v0)))

    def cross_card(self, part, base_center, width, height, yaw=0.0,
                   uv_rect=(0, 0, 1, 1)):
        """Two crossed vertical cards from y=base_center[1] upward."""
        cx, by, cz = base_center
        hw = width * 0.5
        for extra in (0.0, 90.0):
            a = math.radians(yaw + extra)
            c, s = math.cos(a), math.sin(a)
            # right vector along local X rotated by yaw about Y: (cos, 0, -sin)
            rx, rz = c, -s
            p0 = (cx - rx * hw, by, cz - rz * hw)
            p1 = (cx + rx * hw, by, cz + rz * hw)
            p2 = (cx + rx * hw, by + height, cz + rz * hw)
            p3 = (cx - rx * hw, by + height, cz - rz * hw)
            self.card_quad(part, p0, p1, p2, p3, uv_rect=uv_rect)

    def ground_decal(self, part, cx, cz, w, d, y=0.02, uv_rect=(0, 0, 1, 1)):
        """Horizontal quad facing +Y with explicit UV rect (u0,v0,u1,v1)."""
        u0, v0, u1, v1 = uv_rect
        p0 = (cx - w * 0.5, y, cz + d * 0.5)
        p1 = (cx + w * 0.5, y, cz + d * 0.5)
        p2 = (cx + w * 0.5, y, cz - d * 0.5)
        p3 = (cx - w * 0.5, y, cz - d * 0.5)
        # (p1-p0)=+X, (p2-p0)=+X-Z => cross = +X x (-Z) = +Y? x cross -z = +y
        part.add_quad(p0, p1, p2, p3,
                      ((u0, v1), (u1, v1), (u1, v0), (u0, v0)))

    def wall_x(self, part, x, z0, z1, y0, y1, thickness, holes=(), tile=4.0):
        """Wall in plane X=x (constant), spanning z in [z0,z1], y in [y0,y1].

        holes: iterable of (z0, z1, y0, y1) cut-outs.
        """
        self._wall(part, "x", x, z0, z1, y0, y1, thickness, holes, tile)

    def wall_z(self, part, z, x0, x1, y0, y1, thickness, holes=(), tile=4.0):
        """Wall in plane Z=z, spanning x in [x0,x1], y in [y0,y1]."""
        self._wall(part, "z", z, x0, x1, y0, y1, thickness, holes, tile)

    def _wall(self, part, axis, fixed, u0, u1, v0, v1, thickness, holes, tile):
        holes = [tuple(float(v) for v in h) for h in (holes or [])]
        us = sorted({u0, u1} | {h[0] for h in holes} | {h[1] for h in holes})
        us = [u for u in us if u0 - 1e-9 <= u <= u1 + 1e-9]
        for i in range(len(us) - 1):
            a, b = us[i], us[i + 1]
            if b - a < 1e-6:
                continue
            mid = (a + b) * 0.5
            active = [h for h in holes if h[0] - 1e-9 <= mid <= h[1] + 1e-9]
            # subtract vertical intervals
            spans = [(v0, v1)]
            for h in active:
                h0, h1 = max(v0, h[2]), min(v1, h[3])
                nxt = []
                for s0, s1 in spans:
                    if h1 <= s0 or h0 >= s1:
                        nxt.append((s0, s1))
                    else:
                        if h0 > s0:
                            nxt.append((s0, h0))
                        if h1 < s1:
                            nxt.append((h1, s1))
                spans = nxt
            for s0, s1 in spans:
                if s1 - s0 < 1e-6:
                    continue
                if axis == "x":
                    self.box_bounds(part, fixed - thickness * 0.5,
                                    fixed + thickness * 0.5, s0, s1, a, b,
                                    tile=tile)
                else:
                    self.box_bounds(part, a, b, s0, s1,
                                    fixed - thickness * 0.5,
                                    fixed + thickness * 0.5, tile=tile)

    def railing(self, part, x0, z0, x1, z1, y, height=1.0, spacing=2.0,
                thickness=0.06, tile=4.0):
        dx, dz = x1 - x0, z1 - z0
        length = math.hypot(dx, dz)
        if length < 1e-6:
            return
        n = max(1, int(round(length / spacing)))
        for i in range(n + 1):
            t = i / n
            px, pz = x0 + dx * t, z0 + dz * t
            self.box(part, (px, y + height * 0.5, pz),
                     (thickness, height, thickness), tile=tile)
        self.beam(part, (x0, y + height, z0), (x1, y + height, z1),
                  thickness, tile=tile)
        self.beam(part, (x0, y + height * 0.5, z0), (x1, y + height * 0.5, z1),
                  thickness * 0.8, tile=tile)

    def colliders_wall_x(self, x, z0, z1, y0, y1, thickness, holes=()):
        """Emit box colliders matching wall_x decomposition (holes excluded)."""
        holes = [tuple(float(v) for v in h) for h in (holes or [])]
        us = sorted({z0, z1} | {h[0] for h in holes} | {h[1] for h in holes})
        us = [u for u in us if z0 - 1e-9 <= u <= z1 + 1e-9]
        for i in range(len(us) - 1):
            a, b = us[i], us[i + 1]
            if b - a < 1e-6:
                continue
            mid = (a + b) * 0.5
            active = [h for h in holes if h[0] - 1e-9 <= mid <= h[1] + 1e-9]
            spans = [(y0, y1)]
            for h in active:
                h0, h1 = max(y0, h[2]), min(y1, h[3])
                nxt = []
                for s0, s1 in spans:
                    if h1 <= s0 or h0 >= s1:
                        nxt.append((s0, s1))
                    else:
                        if h0 > s0:
                            nxt.append((s0, h0))
                        if h1 < s1:
                            nxt.append((h1, s1))
                spans = nxt
            for s0, s1 in spans:
                if s1 - s0 < 1e-6:
                    continue
                self.collider((x, (s0 + s1) * 0.5, (a + b) * 0.5),
                              (thickness * 0.5, (s1 - s0) * 0.5,
                               (b - a) * 0.5), "wall")
        return self

    def colliders_wall_z(self, z, x0, x1, y0, y1, thickness, holes=()):
        holes = [tuple(float(v) for v in h) for h in (holes or [])]
        us = sorted({x0, x1} | {h[0] for h in holes} | {h[1] for h in holes})
        us = [u for u in us if x0 - 1e-9 <= u <= x1 + 1e-9]
        for i in range(len(us) - 1):
            a, b = us[i], us[i + 1]
            if b - a < 1e-6:
                continue
            mid = (a + b) * 0.5
            active = [h for h in holes if h[0] - 1e-9 <= mid <= h[1] + 1e-9]
            spans = [(y0, y1)]
            for h in active:
                h0, h1 = max(y0, h[2]), min(y1, h[3])
                nxt = []
                for s0, s1 in spans:
                    if h1 <= s0 or h0 >= s1:
                        nxt.append((s0, s1))
                    else:
                        if h0 > s0:
                            nxt.append((s0, h0))
                        if h1 < s1:
                            nxt.append((h1, s1))
                spans = nxt
            for s0, s1 in spans:
                if s1 - s0 < 1e-6:
                    continue
                self.collider(((a + b) * 0.5, (s0 + s1) * 0.5, z),
                              ((b - a) * 0.5, (s1 - s0) * 0.5,
                               thickness * 0.5), "wall")
        return self

    def colliders_box(self, x0, x1, y0, y1, z0, z1, note=""):
        self.collider(((x0 + x1) * 0.5, (y0 + y1) * 0.5, (z0 + z1) * 0.5),
                      ((x1 - x0) * 0.5, (y1 - y0) * 0.5, (z1 - z0) * 0.5),
                      note)
        return self

    def sign(self, panel_part, text_part, body, center, width, height, yaw=0.0,
             panel_mat="mat_sign_dark", text_mat="mat_sign_white",
             thickness=0.06, font_max_width=None, font_max_height=None,
             backing=True, text_offset=0.03, font="pt"):
        """Sign panel + Cyrillic mesh text (OFL PT Sans Narrow Bold default).

        ``center`` is the panel face centre (mid height).  Facing normal at
        yaw=0 is +Z (south); yaw 90 = east, 180 = north, -90 = west.
        Text meshes are flat front-facing glyphs (no back cap, no two-sided
        faces); the dark panel behind them is the opaque back side.
        """
        if backing and panel_part is not None:
            ex, ey, ez = basis_from_axis((0.0, 0.0, 1.0))
            # rotated panel box aligned with facing normal
            cx, cy, cz = center
            a = math.radians(float(yaw))
            ca, sa = math.cos(a), math.sin(a)
            half_d = thickness * 0.5
            # panel sits behind the face center
            bcx = cx - sa * half_d
            bcz = cz - ca * half_d
            ox = (ca, 0.0, -sa)  # local X right
            oy = (0.0, 1.0, 0.0)
            oz = (sa, 0.0, ca)   # facing normal
            self.box_oriented(panel_part, (bcx, cy, bcz),
                              (width, height, thickness), ox, oy, oz)
        if text_part is not None and body:
            self.text(text_part, body, center,
                      font_max_width if font_max_width is not None else width * 0.86,
                      font_max_height if font_max_height is not None else height * 0.62,
                      yaw=yaw, extrude=0.0, depth_offset=text_offset,
                      font=font)
        return self

    def stairs(self, part, x_center, width, z0, z1, y0, y1, steps=None,
               tread=0.28, tile=4.0, stringers=True, handrail=True):
        """Straight staircase from (z0,y0) to (z1,y1), steps along Z.

        T-021: solid step blocks are accompanied by two side stringers and
        railings (posts + sloped top rail) so the flight never reads as
        floating dark steps without supports.
        """
        if steps is None:
            steps = max(3, int(round(abs(y1 - y0) / max(0.15, tread * 1.6))))
        dz = (z1 - z0) / steps
        dy = (y1 - y0) / steps
        for i in range(steps):
            za = z0 + dz * i
            zb = z0 + dz * (i + 1)
            top = y0 + dy * (i + 1)
            # solid step block down to y0 (visual + collider friendly)
            self.box_bounds(part, x_center - width * 0.5,
                            x_center + width * 0.5,
                            min(y0, top - 0.18), top,
                            min(za, zb), max(za, zb), tile=tile)
        if stringers:
            for sx in (x_center - width * 0.5 - 0.04,
                       x_center + width * 0.5 + 0.04):
                self.beam(part, (sx, y0 + 0.12, z0), (sx, y1 + 0.12, z1),
                          0.08, 0.24, tile=tile)
        if handrail:
            n_post = max(2, int(round(abs(z1 - z0) / 3.2)) + 1)
            for sx in (x_center - width * 0.5 - 0.05,
                       x_center + width * 0.5 + 0.05):
                self.beam(part, (sx, y0 + 0.98, z0), (sx, y1 + 0.98, z1),
                          0.06, tile=tile)
                for k in range(n_post):
                    t = k / float(n_post - 1)
                    pz = z0 + (z1 - z0) * t
                    py = y0 + (y1 - y0) * t
                    self.box(part, (sx, py + 0.50, pz),
                             (0.06, 0.96, 0.06), tile=tile)

    def ladder(self, part, x, z, y0, y1, width=0.6, facing="z",
               rung_step=0.4, rail=0.06, tile=4.0):
        """Vertical ladder on plane Z=z (facing 'z') or X=x (facing 'x')."""
        if facing == "z":
            for sx in (-width * 0.5, width * 0.5):
                self.box_bounds(part, x + sx - rail * 0.5, x + sx + rail * 0.5,
                                y0, y1, z - rail * 0.5, z + rail * 0.5,
                                tile=tile)
            y = y0 + rung_step
            while y < y1 - 0.05:
                self.box_bounds(part, x - width * 0.5, x + width * 0.5,
                                y - rail * 0.35, y + rail * 0.35,
                                z - rail * 0.4, z + rail * 0.4, tile=tile)
                y += rung_step
        else:
            for sz in (-width * 0.5, width * 0.5):
                self.box_bounds(part, x - rail * 0.5, x + rail * 0.5,
                                y0, y1, z + sz - rail * 0.5, z + sz + rail * 0.5,
                                tile=tile)
            y = y0 + rung_step
            while y < y1 - 0.05:
                self.box_bounds(part, x - rail * 0.4, x + rail * 0.4,
                                y - rail * 0.35, y + rail * 0.35,
                                z - width * 0.5, z + width * 0.5, tile=tile)
                y += rung_step

    # -- Cyrillic mesh text (vendored OFL-1.1 fonts, ADR-003) -------------- #

    _FONT_FILES = {
        "pt": "ptsansnarrow/PT_Sans-Narrow-Web-Bold.ttf",
        "russo": "russoone/RussoOne-Regular.ttf",
        "mono": "ptmono/PTM55FT.ttf",
    }

    def _load_font(self, kind="pt"):
        import bpy
        if kind not in self._FONT_FILES:
            raise ValueError("unknown sign font %r (use pt/russo/mono)" % kind)
        cache = getattr(self, "_fonts", None)
        if cache is None:
            cache = {}
            self._fonts = cache
        if kind in cache:
            return cache[kind]
        # levels/bando_v3/src/custom/_common.py -> levels/bando_v3/src/textures/fonts
        font_root = Path(__file__).resolve().parent.parent / "textures" / "fonts"
        path = font_root / self._FONT_FILES[kind]
        if not path.is_file():
            raise RuntimeError(
                "vendored OFL font missing (ADR-003): %s" % path)
        font = bpy.data.fonts.load(str(path), check_existing=True)
        cache[kind] = font
        return font

    def text(self, part, body, center, max_width, max_height, yaw=0.0,
             extrude=0.0, spacing=1.0, depth_offset=0.0, font="pt"):
        """Cyrillic-capable mesh text in the canonical frame.

        Glyph plane faces +Z (south) at yaw=0; ``yaw`` rotates about +Y
        (90 = east, 180 = north, -90 = west).  Text is uniformly scaled to fit
        max_width x max_height and centred at ``center``.  A small depth
        offset along the facing normal avoids z-fighting with sign panels.
        Glyphs are flat FRONT-only fills (no extrude, no back faces, no
        mirrored back side); ``extrude`` is accepted for compatibility only.
        """
        import bpy

        cu = bpy.data.curves.new("bv3_text_curve", type="FONT")
        cu.body = str(body)
        cu.font = self._load_font(font)
        cu.align_x = "CENTER"
        cu.align_y = "CENTER"
        cu.size = 1.0
        cu.extrude = 0.0
        cu.resolution_u = 1
        cu.space_character = float(spacing)
        cu.fill_mode = "FRONT"
        ob = bpy.data.objects.new("bv3_text_obj", cu)
        bpy.context.scene.collection.objects.link(ob)
        try:
            bpy.context.view_layer.update()
            dg = bpy.context.evaluated_depsgraph_get()
            ev = ob.evaluated_get(dg)
            me = ev.to_mesh()
            me.calc_loop_triangles()
            xs = [v.co.x for v in me.vertices]
            ys = [v.co.y for v in me.vertices]
            zs = [v.co.z for v in me.vertices]
            if not xs:
                raise ValueError("text %r produced no geometry" % (body,))
            minx, maxx = min(xs), max(xs)
            miny, maxy = min(ys), max(ys)
            minz, maxz = min(zs), max(zs)
            bw, bh = maxx - minx, maxy - miny
            bx, by, bz = ((minx + maxx) * 0.5, (miny + maxy) * 0.5,
                          (minz + maxz) * 0.5)
            scale = min(max_width / max(bw, 1e-6), max_height / max(bh, 1e-6))
            cx, cy, cz = center
            a = math.radians(float(yaw))
            ca, sa = math.cos(a), math.sin(a)
            # facing normal at yaw=0 is +Z -> rotated: (sin, 0, cos)
            nx, nz = sa, ca
            cx += nx * depth_offset
            cz += nz * depth_offset
            for tri in me.loop_triangles:
                corners = []
                for vi in tri.vertices:
                    co = me.vertices[vi].co
                    gx = (co.x - bx) * scale
                    gy = (co.y - by) * scale
                    gz = (co.z - bz) * scale
                    # rotate about +Y: x' = x cos + z sin, z' = -x sin + z cos
                    rx = gx * ca + gz * sa
                    rz = -gx * sa + gz * ca
                    corners.append((cx + rx, cy + gy, cz + rz, 0.0, 0.0))
                part.add_tri(corners[0], corners[1], corners[2])
            ev.to_mesh_clear()
        finally:
            bpy.data.objects.remove(ob, do_unlink=True)
            bpy.data.curves.remove(cu)

    # -- output ------------------------------------------------------------ #

    def aabb(self):
        xs, ys, zs = [], [], []
        for p in self.parts:
            for tri in p.tris:
                for c in tri:
                    xs.append(c[0])
                    ys.append(c[1])
                    zs.append(c[2])
        if not xs:
            return None
        return ([round(min(xs), 4), round(min(ys), 4), round(min(zs), 4)],
                [round(max(xs), 4), round(max(ys), 4), round(max(zs), 4)])


# --------------------------------------------------------------------------- #
# Blender scene + asset.json
# --------------------------------------------------------------------------- #


def _canon_to_blender(p):
    """Inverse of export_scene's canonical matrix: (x,y,z)_c -> (-x,z,y)_b."""
    return (-p[0], p[2], p[1])


def write_blend(model: Model, blend_path: Path):
    import bpy

    # clear factory-startup scene data deterministically
    for ob in list(bpy.data.objects):
        bpy.data.objects.remove(ob, do_unlink=True)
    for me in list(bpy.data.meshes):
        bpy.data.meshes.remove(me)
    for mat in list(bpy.data.materials):
        bpy.data.materials.remove(mat)

    bpy_mats = {}
    for idx in sorted(model.materials):
        sp = model.materials[idx]
        mat = bpy.data.materials.new(name=idx)
        if mat.node_tree is None:
            mat.use_nodes = True
        bsdf = next((n for n in mat.node_tree.nodes
                     if n.type == "BSDF_PRINCIPLED"), None)
        rgb = sp["rgb"]
        if bsdf is not None:
            bsdf.inputs["Base Color"].default_value = (rgb[0], rgb[1], rgb[2], 1.0)
            bsdf.inputs["Alpha"].default_value = float(sp.get("alpha", 1.0))
        mat.diffuse_color = (rgb[0], rgb[1], rgb[2], float(sp.get("alpha", 1.0)))
        mat["mt_tint"] = [float(rgb[0]), float(rgb[1]), float(rgb[2]), float(sp.get("alpha", 1.0))]
        mat["mt_variant"] = str(sp.get("variant", "prop"))
        mat["mt_emissive"] = float(sp.get("emissive", 0.0))
        bpy_mats[idx] = mat

    for part in model.parts:
        if part.tri_count == 0:
            continue
        verts = []
        faces = []
        uvs = []
        for tri in part.tris:
            base = len(verts)
            for c in tri:
                verts.append(_canon_to_blender((c[0], c[1], c[2])))
                uvs.append((c[3], c[4]))
            faces.append((base, base + 1, base + 2))
        me = bpy.data.meshes.new(part.name)
        me.from_pydata(verts, [], faces)
        me.update()
        uv_layer = me.uv_layers.new(name="UVMap")
        for li, uv in enumerate(uvs):
            uv_layer.data[li].uv = uv
        me.materials.append(bpy_mats[part.material])
        ob = bpy.data.objects.new(part.name, me)
        ob["mt_group"] = part.name
        if part.collider:
            ob["mt_collider"] = "box"
        bpy.context.scene.collection.objects.link(ob)

    scene = bpy.context.scene
    scene["author"] = AUTHOR
    scene["source_url"] = SOURCE_URL
    scene["license"] = LICENSE
    scene["asset_id"] = model.asset_id
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 1.0
    blend_path = Path(blend_path)
    blend_path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))
    return blend_path


def write_asset_json(model: Model, out_dir: Path):
    out_dir = Path(out_dir)
    parts = []
    for p in model.parts:
        if p.tri_count == 0:
            continue
        parts.append({
            "group": p.name,
            "part_id": slug("%s__%s" % (p.name, p.material)),
            "material": p.material,
            "material_key": p.material,
            "triangles": p.tri_count,
            "collider_hint": bool(p.collider),
        })
    aabb = model.aabb()
    doc = {
        "schema": "bv3_custom_asset-1.0",
        "id": model.asset_id,
        "title": model.title,
        "display_name": model.display_name,
        "author": AUTHOR,
        "license": LICENSE,
        "generator": GENERATOR,
        "task": TASK_REF,
        "axis": {
            "source": "canonical mtlvl frame (Y up, -Z forward, metres) via Blender skill",
            "import": "tools/blender/export_scene.py -> tool import-mesh --axes canonical --vertex-format prop",
            "canonical_mapping": "(x,y,z)_blender -> (-x,z,y)_canonical (skill fixed matrix)",
            "origin": model.origin_note,
        },
        "tris": model.tri_count,
        "part_count": len(parts),
        "parts": [p["group"] for p in parts],
        "part_info": parts,
        "materials": {
            k: {
                "hex": v["hex"],
                "rgb": list(v["rgb"]),
                "variant": v["variant"],
                "emissive": v["emissive"],
            }
            for k, v in sorted(model.materials.items())
        },
        "aabb_min": aabb[0] if aabb else None,
        "aabb_max": aabb[1] if aabb else None,
        "colliders": model.colliders,
        "placement": model.placement,
        "notes": model.notes,
    }
    path = out_dir / "asset.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(doc, indent=2, ensure_ascii=True) + "\n",
                    encoding="utf-8", newline="\n")
    return path


def parse_common_args(argv=None):
    if argv is None:
        argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--out-dir", default=str(Path(__file__).resolve().parent))
    ap.add_argument("--blend-out", default=None)
    args = ap.parse_args(argv)
    out_dir = Path(args.out_dir).resolve()
    if args.blend_out:
        blend_out = Path(args.blend_out).resolve()
    else:
        tmp = os.environ.get("TEMP") or os.environ.get("TMP") or "/tmp"
        blend_out = Path(tmp) / "bv3_build" / (out_dir.name + ".blend")
    return out_dir, blend_out


def finish(model: Model, out_dir: Path, blend_out: Path):
    write_blend(model, blend_out)
    write_asset_json(model, out_dir)
    report = {
        "ok": True,
        "code": "BV3-BUILD-OK",
        "id": model.asset_id,
        "tris": model.tri_count,
        "parts": len([p for p in model.parts if p.tri_count > 0]),
        "aabb": model.aabb(),
        "blend": str(blend_out),
    }
    print("BV3_BUILD_REPORT " + json.dumps(report, sort_keys=True, ensure_ascii=True))
    return report
