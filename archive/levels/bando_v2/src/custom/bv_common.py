"""bv_common.py - deterministic low-poly geometry + OBJ writer for bando_v2.

T-005b-nemotron-new-levels custom content.

This module is pure Python (no ``bpy`` import at module level) so its geometry
and winding can be unit-checked with the system interpreter.  The Blender
build scripts import it and only use ``bpy`` for font-curve text conversion.

Coordinate contract (authoring side):
    * Blender default frame: Z up, -Y forward, 1 unit = 1 metre.
    * Standing assets have their base at z = 0 and are centred on x = y = 0.
    * OBJ is exported in these raw Blender coordinates; ``mtool import-mesh``
      is run with ``--axes blender`` which maps (x, y, z)_b -> (-x, z, y)_c.

The OBJ writer emits only triangles and indexes positions/UVs deterministically.
Normals are intentionally omitted: the importer derives flat geometric normals
from winding, which gives the desired faceted retro look and keeps the files
small.  UVs are emitted for every corner (0,0 fallback for untextured parts and
full 0..1 for glow cards).
"""
from __future__ import annotations

import json
import math
from pathlib import Path

LICENSE = "CC0-1.0"
AUTHOR = "FuckPV content (T-005b-nemotron-new-levels)"
GENERATOR = "Blender 5.3 headless script (bv_common.py)"
TASK_REF = "T-005b-nemotron-new-levels"

# Hard budget from the task brief for ALL custom models combined.
TOTAL_TRI_BUDGET = 45000
MESH_PART_VERT_LIMIT = 60000

# --------------------------------------------------------------------------- #
# Small math helpers
# --------------------------------------------------------------------------- #


def f6(value) -> float:
    """Round to 6 decimals and collapse negative zero (stable serialisation)."""
    v = round(float(value), 6)
    if v == 0.0:
        return 0.0
    return v


def _v(op, a, b):
    if op == "add":
        return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
    if op == "sub":
        return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
    if op == "mul":
        return (a[0] * b, a[1] * b, a[2] * b)
    raise ValueError(op)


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
        return (0.0, 0.0, 1.0)
    return (a[0] / length, a[1] / length, a[2] / length)


def basis_from_axis(direction):
    """Return right-handed (ex, ey, ez) with ez along ``direction``."""
    ez = vnorm(direction)
    ref = (0.0, 0.0, 1.0) if abs(ez[2]) < 0.92 else (0.0, 1.0, 0.0)
    ex = vnorm(vcross(ref, ez))
    ey = vcross(ez, ex)
    return ex, ey, ez


def yaw_basis(yaw):
    """Right-handed basis for a rotation of ``yaw`` radians about +Z."""
    c, s = math.cos(yaw), math.sin(yaw)
    return (c, s, 0.0), (-s, c, 0.0), (0.0, 0.0, 1.0)


# --------------------------------------------------------------------------- #
# Model / part accumulator
# --------------------------------------------------------------------------- #


class Part:
    """One OBJ group + one material.  Holds triangles as corner records."""

    def __init__(self, name, material):
        self.name = str(name)
        self.material = str(material)
        # Each triangle: ((x,y,z,u,v), (..), (..))
        self.tris = []

    @property
    def tri_count(self):
        return len(self.tris)

    def add_tri(self, c0, c1, c2):
        self.tris.append((c0, c1, c2))

    def add_quad(self, q0, q1, q2, q3, uvs=((0, 0), (1, 0), (1, 1), (0, 1))):
        """Add a quad (4 world xyz points in winding order) as two tris."""
        c = [
            (q0[0], q0[1], q0[2], uvs[0][0], uvs[0][1]),
            (q1[0], q1[1], q1[2], uvs[1][0], uvs[1][1]),
            (q2[0], q2[1], q2[2], uvs[2][0], uvs[2][1]),
            (q3[0], q3[1], q3[2], uvs[3][0], uvs[3][1]),
        ]
        self.add_tri(c[0], c[1], c[2])
        self.add_tri(c[0], c[2], c[3])


class Model:
    def __init__(self, asset_id, title, materials):
        self.asset_id = asset_id
        self.title = title
        # materials: ordered dict-like {name: (r,g,b)}; plain dict preserves order.
        self.materials = dict(materials)
        self.parts = []
        self._part_index = {}
        # Optional metadata for asset.json.
        self.origin_note = "base z=0, x/y centred on 0"
        self.axis_note = (
            "Blender Z-up source; import with --axes blender "
            "(x,y,z)_b -> (-x,z,y)_c"
        )
        self.extra = {}

    def part(self, name, material):
        if name in self._part_index:
            p = self.parts[self._part_index[name]]
            if p.material != material:
                raise ValueError(
                    f"part {name!r} reused with different material "
                    f"{material!r} != {p.material!r}; use a separate group"
                )
            return p
        if material not in self.materials:
            raise ValueError(
                f"part {name!r} uses undeclared material {material!r}; "
                "register it in the materials palette"
            )
        p = Part(name, material)
        self._part_index[name] = len(self.parts)
        self.parts.append(p)
        return p

    @property
    def tri_count(self):
        return sum(p.tri_count for p in self.parts)

    # -- primitive helpers -------------------------------------------------- #

    def box(self, part, center, size, yaw=0.0):
        """Axis/oriented box.  ``size`` = (sx, sy, sz) full lengths."""
        cx, cy, cz = center
        hx, hy, hz = size[0] * 0.5, size[1] * 0.5, size[2] * 0.5
        ex, ey, ez = yaw_basis(yaw)

        def w(lx, ly, lz):
            return (
                cx + ex[0] * lx + ey[0] * ly + ez[0] * lz,
                cy + ex[1] * lx + ey[1] * ly + ez[1] * lz,
                cz + ex[2] * lx + ey[2] * ly + ez[2] * lz,
            )

        # Outward CCW faces in local coordinates (winding verified in T-002).
        faces = (
            ((-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz), (hx, -hy, -hz)),
            ((-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)),
            ((-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz), (-hx, -hy, hz)),
            ((hx, hy, -hz), (-hx, hy, -hz), (-hx, hy, hz), (hx, hy, hz)),
            ((-hx, hy, -hz), (-hx, -hy, -hz), (-hx, -hy, hz), (-hx, hy, hz)),
            ((hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz), (hx, -hy, hz)),
        )
        for face in faces:
            q = [w(*v) for v in face]
            part.add_quad(q[0], q[1], q[2], q[3])

    def box_oriented(self, part, center, size, ex, ey, ez):
        """Box with an explicit right-handed orthonormal basis and full sizes."""
        hx, hy, hz = size[0] * 0.5, size[1] * 0.5, size[2] * 0.5
        cx, cy, cz = center

        def w(lx, ly, lz):
            return (
                cx + ex[0] * lx + ey[0] * ly + ez[0] * lz,
                cy + ex[1] * lx + ey[1] * ly + ez[1] * lz,
                cz + ex[2] * lx + ey[2] * ly + ez[2] * lz,
            )

        faces = (
            ((-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz), (hx, -hy, -hz)),
            ((-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)),
            ((-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz), (-hx, -hy, hz)),
            ((hx, hy, -hz), (-hx, hy, -hz), (-hx, hy, hz), (hx, hy, hz)),
            ((-hx, hy, -hz), (-hx, -hy, -hz), (-hx, -hy, hz), (-hx, hy, hz)),
            ((hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz), (hx, -hy, hz)),
        )
        for face in faces:
            q = [w(*v) for v in face]
            part.add_quad(q[0], q[1], q[2], q[3])

    def flood_head(self, housing_part, lens_part, center, aim,
                   width=0.5, height=0.32, depth=0.4):
        """A tilted floodlight housing + emissive front lens quad.

        ``aim`` is the outward light direction (unit-ish vector, may point
        down).  The housing depth axis follows ``aim``; the lens sits on its
        front face with full 0..1 UVs.
        """
        ez = vnorm(aim)
        ex, ey, ez = basis_from_axis(ez)
        self.box_oriented(housing_part, center, (width, height, depth),
                          ex, ey, ez)
        hw, hh, hd = width * 0.5, height * 0.5, depth * 0.5
        c = center
        eps = 0.012
        corners = [
            (c[0] - ex[0] * hw - ey[0] * hh + ez[0] * (hd + eps),
             c[1] - ex[1] * hw - ey[1] * hh + ez[1] * (hd + eps),
             c[2] - ex[2] * hw - ey[2] * hh + ez[2] * (hd + eps)),
            (c[0] + ex[0] * hw - ey[0] * hh + ez[0] * (hd + eps),
             c[1] + ex[1] * hw - ey[1] * hh + ez[1] * (hd + eps),
             c[2] + ex[2] * hw - ey[2] * hh + ez[2] * (hd + eps)),
            (c[0] + ex[0] * hw + ey[0] * hh + ez[0] * (hd + eps),
             c[1] + ex[1] * hw + ey[1] * hh + ez[1] * (hd + eps),
             c[2] + ex[2] * hw + ey[2] * hh + ez[2] * (hd + eps)),
            (c[0] - ex[0] * hw + ey[0] * hh + ez[0] * (hd + eps),
             c[1] - ex[1] * hw + ey[1] * hh + ez[1] * (hd + eps),
             c[2] - ex[2] * hw + ey[2] * hh + ez[2] * (hd + eps)),
        ]
        lens_part.add_quad(corners[0], corners[1], corners[2], corners[3])

    def beam(self, part, a, b, width, depth=None):
        """Thin oriented box spanning points a->b.

        ``width`` is the cross-section along the local X axis and ``depth``
        along local Y (defaults to width, i.e. a square beam).
        """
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
        hx, hy, hz = width * 0.5, depth * 0.5, length * 0.5

        def w(lx, ly, lz):
            return (
                mid[0] + ex[0] * lx + ey[0] * ly + ez[0] * lz,
                mid[1] + ex[1] * lx + ey[1] * ly + ez[1] * lz,
                mid[2] + ex[2] * lx + ey[2] * ly + ez[2] * lz,
            )

        faces = (
            ((-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz), (hx, -hy, -hz)),
            ((-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)),
            ((-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz), (-hx, -hy, hz)),
            ((hx, hy, -hz), (-hx, hy, -hz), (-hx, hy, hz), (hx, hy, hz)),
            ((-hx, hy, -hz), (-hx, -hy, -hz), (-hx, -hy, hz), (-hx, hy, hz)),
            ((hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz), (hx, -hy, hz)),
        )
        for face in faces:
            q = [w(*v) for v in face]
            part.add_quad(q[0], q[1], q[2], q[3])

    def cylinder(self, part, a, b, radius, radius2=None, seg=8, caps=True):
        """Low-poly cylinder/frustum between a and b."""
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
        for j in range(seg):
            jn = (j + 1) % seg
            u0, u1 = j / seg, (j + 1) / seg
            # Outward winding: (bottom_j, bottom_jn, top_jn, top_j).
            q0 = (r0[j][0], r0[j][1], r0[j][2], u0, 0.0)
            q1 = (r0[jn][0], r0[jn][1], r0[jn][2], u1, 0.0)
            q2 = (r1[jn][0], r1[jn][1], r1[jn][2], u1, 1.0)
            q3 = (r1[j][0], r1[j][1], r1[j][2], u0, 1.0)
            part.add_tri(q0, q1, q2)
            part.add_tri(q0, q2, q3)
        if caps:
            ca = (a[0], a[1], a[2])
            cb = (b[0], b[1], b[2])
            for j in range(seg):
                jn = (j + 1) % seg
                # Bottom cap outward -ez: (center, ring_jn, ring_j).
                part.add_tri(
                    (ca[0], ca[1], ca[2], 0.5, 0.5),
                    (r0[jn][0], r0[jn][1], r0[jn][2], 0.0, 0.0),
                    (r0[j][0], r0[j][1], r0[j][2], 1.0, 0.0),
                )
                # Top cap outward +ez: (center, ring_j, ring_jn).
                part.add_tri(
                    (cb[0], cb[1], cb[2], 0.5, 0.5),
                    (r1[j][0], r1[j][1], r1[j][2], 0.0, 1.0),
                    (r1[jn][0], r1[jn][1], r1[jn][2], 1.0, 1.0),
                )

    def sphere(self, part, center, radius, seg=8, rings=5):
        """Deterministic UV sphere (duplicated pole verts, faceted normals)."""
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
                    cy + radius * st * math.sin(phi),
                    cz + radius * ct,
                ))
            grid.append(row)
        for i in range(rings):
            for j in range(seg):
                jn = (j + 1) % seg
                u0, u1 = j / seg, (j + 1) / seg
                v0, v1 = 1.0 - i / rings, 1.0 - (i + 1) / rings
                a = grid[i][j]
                b = grid[i + 1][j]
                c = grid[i + 1][jn]
                d = grid[i][jn]
                if i == 0:
                    part.add_tri(
                        (a[0], a[1], a[2], u0, v0),
                        (b[0], b[1], b[2], u0, v1),
                        (c[0], c[1], c[2], u1, v1),
                    )
                elif i == rings - 1:
                    part.add_tri(
                        (a[0], a[1], a[2], u0, v0),
                        (b[0], b[1], b[2], u0, v1),
                        (d[0], d[1], d[2], u1, v0),
                    )
                else:
                    part.add_quad(
                        (a[0], a[1], a[2]),
                        (b[0], b[1], b[2]),
                        (c[0], c[1], c[2]),
                        (d[0], d[1], d[2]),
                        ((u0, v0), (u0, v1), (u1, v1), (u1, v0)),
                    )

    def tube(self, part, points, radius, seg=4, caps=False):
        """Sweep a low-poly ring along a polyline (parallel-transport frames)."""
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
        # Initial normal perpendicular to first tangent.
        t0 = tangents[0]
        ref = (0.0, 0.0, 1.0) if abs(t0[2]) < 0.92 else (0.0, 1.0, 0.0)
        normal = vnorm(vcross(ref, t0))
        normals = [normal]
        for i in range(1, len(pts)):
            t = tangents[i]
            n = vsub(normals[-1], vmul(t, vdot(normals[-1], t)))
            if vlen(n) < 1e-8:
                ref = (0.0, 0.0, 1.0) if abs(t[2]) < 0.92 else (0.0, 1.0, 0.0)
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
        for i in range(len(pts) - 1):
            r0, r1 = rings[i], rings[i + 1]
            for j in range(seg):
                jn = (j + 1) % seg
                u0, u1 = j / seg, (j + 1) / seg
                q0 = (r0[j][0], r0[j][1], r0[j][2], u0, 0.0)
                q1 = (r0[jn][0], r0[jn][1], r0[jn][2], u1, 0.0)
                q2 = (r1[jn][0], r1[jn][1], r1[jn][2], u1, 1.0)
                q3 = (r1[j][0], r1[j][1], r1[j][2], u0, 1.0)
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
                            (ring[jn][0], ring[jn][1], ring[jn][2], 1, 1),
                        )
                    else:
                        part.add_tri(
                            (center[0], center[1], center[2], 0.5, 0.5),
                            (ring[jn][0], ring[jn][1], ring[jn][2], 1, 0),
                            (ring[j][0], ring[j][1], ring[j][2], 0, 0),
                        )

    def cross_card(self, part, center, size, yaw=0.0):
        """Two crossed vertical quads (full 0..1 UVs) centred at ``center``."""
        h = size * 0.5

        def plane(angle):
            ex, ey, ez = yaw_basis(angle)
            # Local quad in XZ plane (normal -Y locally), matching create_quad.
            local = ((-h, 0.0, -h), (h, 0.0, -h),
                     (h, 0.0, h), (-h, 0.0, h))
            q = []
            for lx, ly, lz in local:
                q.append((
                    center[0] + ex[0] * lx + ey[0] * ly + ez[0] * lz,
                    center[1] + ex[1] * lx + ey[1] * ly + ez[1] * lz,
                    center[2] + ex[2] * lx + ey[2] * ly + ez[2] * lz,
                ))
            part.add_quad(q[0], q[1], q[2], q[3])

        plane(yaw)
        plane(yaw + math.pi * 0.5)

    def add_text(self, part, body, center, max_width, max_height,
                 extrude=0.018, resolution=3, spacing=1.0):
        """Convert ASCII text (built-in Bfont) to triangles in ``part``.

        The font curve lives in local XY (glyph up = +Y, extrusion = +Z); it is
        mapped into the Blender Z-up sign plane XZ by the proper rotation
        (x, y, z) -> (x, -z, y), i.e. +90 deg about X.  The glyph block is
        uniformly scaled to fit ``max_width`` x ``max_height`` and centred on
        ``center`` (the sign plane point at mid glyph height).
        """
        import bpy  # local import: keeps the module importable without bpy

        cu = bpy.data.curves.new("bv_text_curve", type="FONT")
        cu.body = str(body)
        cu.align_x = "CENTER"
        cu.align_y = "CENTER"
        cu.size = 1.0
        cu.extrude = float(extrude)
        cu.resolution_u = int(resolution)
        cu.space_character = float(spacing)
        cu.fill_mode = "BOTH"
        ob = bpy.data.objects.new("bv_text_obj", cu)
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
                raise ValueError(f"text {body!r} produced no geometry")
            minx, maxx = min(xs), max(xs)
            miny, maxy = min(ys), max(ys)
            minz, maxz = min(zs), max(zs)
            bw, bh = maxx - minx, maxy - miny
            bx, by, bz = (minx + maxx) * 0.5, (miny + maxy) * 0.5, (minz + maxz) * 0.5
            scale = min(max_width / max(bw, 1e-6),
                        max_height / max(bh, 1e-6))
            cx, cy, cz = center
            for tri in me.loop_triangles:
                corners = []
                for vi in tri.vertices:
                    co = me.vertices[vi].co
                    lx = (co.x - bx) * scale
                    ly = (co.y - by) * scale
                    lz = (co.z - bz) * scale
                    # Rx(+90): (x, y, z) -> (x, -z, y); depth centred on cy.
                    wx = cx + lx
                    wy = cy - lz
                    wz = cz + ly
                    corners.append((wx, wy, wz, 0.0, 0.0))
                part.add_tri(corners[0], corners[1], corners[2])
            ev.to_mesh_clear()
        finally:
            bpy.data.objects.remove(ob, do_unlink=True)
            bpy.data.curves.remove(cu)

    # -- output ------------------------------------------------------------- #

    def write_obj(self, obj_path, mtl_name=None):
        obj_path = Path(obj_path)
        obj_path.parent.mkdir(parents=True, exist_ok=True)
        if mtl_name is None:
            mtl_name = obj_path.with_suffix(".mtl").name
        lines = [
            "# FuckPV bando_v2 custom asset (T-005b-nemotron-new-levels)",
            f"# asset: {self.asset_id} - {self.title}",
            "# procedural original geometry, CC0-1.0",
            "# frame: Blender Z-up metres; import with --axes blender",
            "# mapping: (x,y,z)_b -> (-x,z,y)_c",
            f"mtllib {mtl_name}",
            f"o {self.asset_id}",
        ]
        v_lines = []
        vt_lines = []
        v_map = {}
        vt_map = {}

        def v_index(p):
            key = (f6(p[0]), f6(p[1]), f6(p[2]))
            idx = v_map.get(key)
            if idx is None:
                idx = len(v_lines) + 1
                v_map[key] = idx
                v_lines.append(f"v {key[0]:.6f} {key[1]:.6f} {key[2]:.6f}")
            return idx

        def vt_index(uv):
            key = (f6(uv[0]), f6(uv[1]))
            idx = vt_map.get(key)
            if idx is None:
                idx = len(vt_lines) + 1
                vt_map[key] = idx
                vt_lines.append(f"vt {key[0]:.6f} {key[1]:.6f}")
            return idx

        face_lines = []
        for part in self.parts:
            if part.tri_count == 0:
                continue
            face_lines.append(f"g {part.name}")
            face_lines.append(f"usemtl {part.material}")
            for tri in part.tris:
                refs = []
                for corner in tri:
                    vi = v_index(corner)
                    ti = vt_index((corner[3], corner[4]))
                    refs.append(f"{vi}/{ti}")
                face_lines.append("f " + " ".join(refs))

        text = "\n".join(lines + v_lines + vt_lines + face_lines) + "\n"
        obj_path.write_text(text, encoding="utf-8", newline="\n")
        return obj_path

    def write_mtl(self, mtl_path):
        mtl_path = Path(mtl_path)
        lines = [
            "# FuckPV bando_v2 custom materials (T-005b), CC0-1.0",
            "# MTL is documentation/preview only; mtool reads material names",
            "# but not this file. T-006 assigns variant/emissive/tint in level.",
        ]
        for name, rgb in self.materials.items():
            r, g, b = (max(0.0, min(1.0, float(c))) for c in rgb)
            lines.append(f"newmtl {name}")
            lines.append(f"Kd {r:.4f} {g:.4f} {b:.4f}")
            lines.append("Ka 0.0000 0.0000 0.0000")
            lines.append("d 1.0000")
            lines.append("illum 2")
        mtl_path.write_text("\n".join(lines) + "\n",
                            encoding="utf-8", newline="\n")
        return mtl_path

    def asset_json(self, path, *, part_info, tris=None, extra=None):
        """Write the T-005b asset manifest.

        ``part_info`` is an ordered list of dicts (one per OBJ group) with at
        least name/material.  Triangle counts are filled from the model.
        """
        path = Path(path)
        if tris is None:
            tris = self.tri_count
        info_by_name = {p["name"]: dict(p) for p in part_info}
        detailed = []
        for part in self.parts:
            info = info_by_name.get(part.name, {})
            entry = {
                "name": part.name,
                "material": part.material,
                "triangles": part.tri_count,
            }
            # Caller-supplied hints (variant, collider, note, ...) win.
            for k, v in info.items():
                if k == "name":
                    continue
                entry[k] = v
            detailed.append(entry)
        doc = {
            "id": self.asset_id,
            "title": "original procedural",
            "display_name": self.title,
            "author": AUTHOR,
            "license": LICENSE,
            "generator": GENERATOR,
            "task": TASK_REF,
            "obj": f"{self.asset_id}.obj",
            "mtl": f"{self.asset_id}.mtl",
            "axis": {
                "source": "Blender default frame, Z up, metres",
                "import": "mtool import-mesh --axes blender --vertex-format prop",
                "canonical_mapping": "(x,y,z)_b -> (-x,z,y)_c",
                "origin": self.origin_note,
                "note": self.axis_note,
            },
            "tris": int(tris),
            "part_count": len(self.parts),
            "parts": [p.name for p in self.parts],
            "part_info": detailed,
            "materials": {k: list(v) for k, v in self.materials.items()},
        }
        if self.extra:
            doc["placement"] = self.extra
        if extra:
            doc.update(extra)
        path.write_text(
            json.dumps(doc, indent=2, ensure_ascii=True, sort_keys=False) + "\n",
            encoding="utf-8", newline="\n",
        )
        return path


def write_build_report(asset_dir, asset_id, model, obj_path, mtl_path,
                       extra=None):
    """Print a stable JSON summary for the Blender run log."""
    import hashlib

    obj_bytes = Path(obj_path).read_bytes()
    report = {
        "ok": True,
        "code": "BV-BUILD-OK",
        "id": asset_id,
        "obj": Path(obj_path).name,
        "mtl": Path(mtl_path).name,
        "tris": model.tri_count,
        "part_count": len(model.parts),
        "parts": [
            {"name": p.name, "material": p.material, "tris": p.tri_count}
            for p in model.parts
        ],
        "obj_sha256": hashlib.sha256(obj_bytes).hexdigest(),
    }
    if extra:
        report.update(extra)
    print("BV_BUILD_REPORT " + json.dumps(report, sort_keys=True))
    return report
