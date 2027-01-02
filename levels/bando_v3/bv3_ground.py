# SPDX-License-Identifier: MIT
"""bv3_ground.py - T-017 organic ground: relief, curvy roads, adaptive mesh.

Replaces the old flat rectangular ground partition:
  * interior terrain (fence rect x +-210, z +-170) has gentle hills everywhere
    in the open fields and smooth flat pads around every object, road and pad
    (occupancy grid built from low geometry / colliders / decals);
  * heights live on a 10 m node grid and every mesh (coarse 10 m cells and
    3x3 subdivided boundary cells) samples the same bilinear field, so there
    are no T-junction cracks;
  * roads and pads are organic noisy shapes (distance fields + edge noise)
    instead of axis-aligned rectangles;
  * materials are vertexlit ground_* materials (no planar lightmap chart
    could fit a non-planar heightfield), with smooth normals and a per-vertex
    ``ca`` macro modulation computed in build_art_assets.
"""
from __future__ import annotations

import math
from collections import deque

from bv3_art_base import MAT_SPECS, tile_of

FX0, FX1 = -210.0, 210.0
FZ0, FZ1 = -170.0, 170.0
COARSE = 10.0
NX = 42                      # (FX1-FX0)/COARSE
NZ = 34
GCELL = 2.0                  # occupancy grid cell
GNX, GNZ = 210, 170
BLEND_M = 8.0                # flat->hill blend around objects

_READY = False
_HN = None                   # coarse node heights [iz][ix], (NZ+1) x (NX+1)
_EXTRA_FLATS = []
# keep the five spawn spots flat at y=0 so fixed spawn heights stay valid
SPAWN_FLATS = [
    (0.0, 158.0, 5.0), (0.0, 150.0, 5.0), (-105.0, 155.0, 5.0),
    (160.0, -5.0, 5.0), (-50.0, -115.0, 5.0),
]

# --- organic shapes --------------------------------------------------------
# curved roads: (material, half_width_m, [(x,z)...])
ROADS = [
    ("gv_asphalt_old", 6.5, [(0.0, 172.0), (0.0, 150.0), (1.5, 128.0),
                             (0.0, 108.0), (3.0, 88.0), (10.0, 72.0),
                             (24.0, 58.0), (40.0, 46.0)]),
    ("gv_asphalt", 4.0, [(-2.0, 131.0), (-45.0, 129.0), (-95.0, 131.0),
                         (-145.0, 129.0), (-209.0, 131.0)]),
    ("gv_asphalt_old", 4.0, [(-124.0, 129.0), (-122.0, 106.0),
                             (-127.0, 84.0), (-124.0, 75.0), (-124.0, 52.0)]),
    ("gv_asphalt", 4.0, [(100.0, 4.0), (128.0, 2.0), (155.0, 6.0),
                         (182.0, 3.0), (209.0, 5.0)]),
    ("gv_asphalt_old", 4.0, [(164.0, 4.0), (161.0, -18.0), (166.0, -42.0),
                             (162.0, -70.0), (165.0, -95.0),
                             (164.0, -113.0)]),
    ("gv_asphalt_old", 4.0, [(40.0, -32.0), (37.0, -52.0), (43.0, -76.0),
                             (39.0, -96.0), (40.0, -113.0)]),
]
# pads: (material, cx, cz, hx, hz) rounded noisy blobs
PADS = [
    ("gv_concrete", -130.0, 49.0, 12.0, 5.0),
    ("gv_concrete", -148.0, 79.8, 20.0, 3.0),
    ("gv_concrete", 110.0, 19.0, 8.0, 9.0),
    ("gv_concrete", 145.0, 31.0, 27.0, 19.0),
    ("gv_concrete", -102.0, -103.0, 21.0, 7.5),
    ("gv_concrete", -165.0, -45.0, 11.0, 9.0),
    ("gv_gravel", 145.0, -72.0, 13.0, 20.0),
    ("gv_gravel", 176.0, -60.0, 4.0, 48.0),
    ("gv_gravel", -10.0, -124.0, 40.0, 12.0),
    ("gv_gravel", 19.0, -86.0, 15.0, 24.0),
    ("gv_asphalt_patch", -160.0, 142.0, 10.0, 8.0),
]
# large organic dirt/dry-grass patches (checked after roads/pads)
PATCHES = [
    ("gv_dirt", -70.0, 96.0, 22.0, 14.0),
    ("gv_dirt", 66.0, 92.0, 26.0, 16.0),
    ("gv_dirt", -160.0, -8.0, 20.0, 26.0),
    ("gv_dirt", 92.0, -58.0, 18.0, 20.0),
    ("gv_dirt", -40.0, -58.0, 24.0, 14.0),
    ("gv_grass_dry", 108.0, 66.0, 22.0, 14.0),
    ("gv_grass_dry", -8.0, 118.0, 18.0, 10.0),
    ("gv_grass_dry", -172.0, -128.0, 22.0, 16.0),
    ("gv_grass_dry", 6.0, -148.0, 26.0, 14.0),
]
# building floors (exact rectangles, no noisy edge): (mat, x0, z0, x1, z1)
FLOOR_RECTS = [
    ("gv_concrete", -20.25, -32.25, 100.25, 40.25),      # CEX No.1
    ("gv_concrete", -119.25, -126.25, -84.75, -107.75),  # boiler house
]


def _en(x, z):
    """Ragged-edge noise ~[-1.2, 1.2]."""
    return (0.60 * math.sin(x * 0.31 + 1.2) * math.cos(z * 0.27 - 0.4)
            + 0.40 * math.sin((x + z) * 0.19 + 0.7)
            + 0.22 * math.sin(x * 0.53 - z * 0.47 + 2.0))


# T-017 review: no axis-aligned rectangles/squircles on the ground. Every
# pad/patch is a union of rotated lobed ellipses with angular harmonics and
# world-space ragged noise, so the borders read as organic worn shapes.
_BLOB_LOBES = (
    (0.00, 0.00, 1.00, 1.00),
    (0.42, -0.28, 0.42, 0.46),
    (-0.38, 0.30, 0.40, 0.44),
)


def _blob_contains(x, z, cx, cz, hx, hz, idx, amp):
    dx = x - cx
    dz = z - cz
    lim = 1.95 + 0.35 * amp
    if abs(dx) > hx * lim + 3.0 or abs(dz) > hz * lim + 3.0:
        return False
    ang = ((idx * 53 + int(cx * 3.0) + int(cz * 5.0)) % 58 - 29) * (math.pi / 180.0)
    ca, sa = math.cos(ang), math.sin(ang)
    ux = (dx * ca + dz * sa) / hx
    uz = (-dx * sa + dz * ca) / hz
    for li, (ox, oz, sr, st) in enumerate(_BLOB_LOBES):
        lx = (ux - ox) / sr
        lz = (uz - oz) / st
        d = math.hypot(lx, lz)
        if d > 1.55:
            continue
        th = math.atan2(lz, lx)
        ph = idx * 1.73 + li * 2.17 + cx * 0.11 + cz * 0.07
        rad = (1.0
               + amp * (0.55 * math.sin(3.0 * th + ph)
                        + 0.30 * math.sin(5.0 * th + ph * 1.4)
                        + 0.15 * math.sin(8.0 * th + ph * 0.7))
               + 0.55 * amp * _en(x * 0.62 + ph, z * 0.62 - ph))
        if d <= rad:
            return True
    return False


def _base_patch(x, z):
    for i, (mat, cx, cz, hx, hz) in enumerate(PATCHES):
        if _blob_contains(x, z, cx, cz, hx, hz, 40 + i, 0.52):
            return mat
    return "gv_dirt_grass"


def _seg_dist2(px, pz, ax, az, bx, bz):
    dx, dz = bx - ax, bz - az
    l2 = dx * dx + dz * dz
    if l2 <= 1e-12:
        return (px - ax) ** 2 + (pz - az) ** 2
    t = ((px - ax) * dx + (pz - az) * dz) / l2
    t = 0.0 if t < 0.0 else (1.0 if t > 1.0 else t)
    qx, qz = ax + t * dx, az + t * dz
    return (px - qx) ** 2 + (pz - qz) ** 2


def _road_mat(x, z, edge):
    """Return road/pad/floor material or None."""
    for (mat, x0, z0, x1, z1) in FLOOR_RECTS:
        if x0 <= x <= x1 and z0 <= z <= z1:
            return mat
    for i, (mat, cx, cz, hx, hz) in enumerate(PADS):
        if _blob_contains(x, z, cx, cz, hx, hz, 10 + i, 0.36):
            return mat
    for (mat, hw, pts) in ROADS:
        # quick bbox reject
        xs = [p[0] for p in pts]
        zs = [p[1] for p in pts]
        if x < min(xs) - hw - 3.0 or x > max(xs) + hw + 3.0:
            continue
        if z < min(zs) - hw - 3.0 or z > max(zs) + hw + 3.0:
            continue
        d2 = 1e30
        for k in range(len(pts) - 1):
            d = _seg_dist2(x, z, pts[k][0], pts[k][1],
                           pts[k + 1][0], pts[k + 1][1])
            if d < d2:
                d2 = d
        lim = hw + 1.0 * edge
        if lim > 0.0 and d2 <= lim * lim:
            return mat
    return None


def material_at(x: float, z: float) -> str:
    m = _road_mat(x, z, _en(x, z))
    if m is not None:
        return m
    return _base_patch(x, z)


def road_or_pad_at(x: float, z: float) -> bool:
    return _road_mat(x, z, _en(x, z)) is not None


# --- height field ----------------------------------------------------------

def _hill(x, z):
    n = (0.44 * math.sin(x * 0.052 + 0.8) * math.cos(z * 0.043 - 0.4)
         + 0.26 * math.sin(x * 0.079 + z * 0.061 + 1.7)
         + 0.18 * math.sin((x - z) * 0.097 + 0.2)
         + 0.12 * math.sin(x * 0.17 + 0.4) * math.sin(z * 0.15 + 1.1))
    return 3.2 * (0.5 + 0.5 * n)           # 0..3.2 m gentle relief (T-017 review)


def note_flat(x: float, z: float, r: float) -> None:
    """Register a flat spot (decals) before configure()."""
    if not _READY:
        _EXTRA_FLATS.append((float(x), float(z), float(r)))


def _gidx(x, z):
    ix = int((x - FX0) / GCELL)
    iz = int((z - FZ0) / GCELL)
    if ix < 0:
        ix = 0
    elif ix >= GNX:
        ix = GNX - 1
    if iz < 0:
        iz = 0
    elif iz >= GNZ:
        iz = GNZ - 1
    return ix, iz


def configure(sc) -> None:
    """Build the occupancy grid + coarse node heights from the scene."""
    global _READY, _HN
    occ = bytearray(GNX * GNZ)

    def mark_rect(x0, z0, x1, z1, pad=0.0):
        x0 -= pad; x1 += pad; z0 -= pad; z1 += pad
        i0, j0 = _gidx(x0, z0)
        i1, j1 = _gidx(x1, z1)
        for j in range(j0, j1 + 1):
            row = j * GNX
            for i in range(i0, i1 + 1):
                occ[row + i] = 1

    # fence border band (10 m) -> flat 0 at the perimeter/fence seam
    mark_rect(FX0, FZ0, FX0 + 10.0, FZ1)
    mark_rect(FX1 - 10.0, FZ0, FX1, FZ1)
    mark_rect(FX0, FZ0, FX1, FZ0 + 10.0)
    mark_rect(FX0, FZ1 - 10.0, FX1, FZ1)
    # colliders reaching near the ground
    for col in sc.colliders:
        if int(col.get("prio", 1)) == 0:
            continue
        cx, cy, cz = col["c"]
        hx, hy, hz = col["h"]
        if cy - hy > 3.0:
            continue
        mark_rect(cx - hx, cz - hz, cx + hx, cz + hz, 0.15)
    # low geometry triangles (buildings, props, debris, mounds, procedural)
    for (mesh, mat), tris in sc.g.buckets.items():
        sp = MAT_SPECS.get(mat, {})
        if sp.get("variant") in ("masked", "glow", "emissive"):
            continue
        if mesh.startswith("fx_"):
            continue
        for tri in tris:
            ymin = 1e9
            xmin = 1e9; xmax = -1e9; zmin = 1e9; zmax = -1e9
            for pos, _uv in tri:
                if pos[1] < ymin:
                    ymin = pos[1]
                if pos[0] < xmin: xmin = pos[0]
                if pos[0] > xmax: xmax = pos[0]
                if pos[2] < zmin: zmin = pos[2]
                if pos[2] > zmax: zmax = pos[2]
            if ymin > 1.2:
                continue
            if xmax < FX0 or xmin > FX1 or zmax < FZ0 or zmin > FZ1:
                continue
            mark_rect(xmin, zmin, xmax, zmax)
    # decal flat spots + spawn spots + baked boiler apron
    for (x, z, r) in _EXTRA_FLATS:
        mark_rect(x - r, z - r, x + r, z + r)
    for (x, z, r) in SPAWN_FLATS:
        mark_rect(x - r, z - r, x + r, z + r)
    mark_rect(BAKE_PAD_CENTER[0] - 26.0, BAKE_PAD_CENTER[1] - 9.5,
              BAKE_PAD_CENTER[0] + 26.0, BAKE_PAD_CENTER[1] + 9.5)
    # roads/pads/floors
    nxg, nzg = GNX, GNZ
    for j in range(nzg):
        z = FZ0 + (j + 0.5) * GCELL
        row = j * nxg
        for i in range(nxg):
            if occ[row + i]:
                continue
            x = FX0 + (i + 0.5) * GCELL
            if _road_mat(x, z, _en(x, z)) is not None:
                occ[row + i] = 1
    # BFS distance (in cells) to nearest occupied cell
    INF = 10000
    dist = [INF] * (GNX * GNZ)
    dq = deque()
    for idx in range(GNX * GNZ):
        if occ[idx]:
            dist[idx] = 0
            dq.append(idx)
    while dq:
        idx = dq.popleft()
        d = dist[idx] + 1
        i = idx % GNX
        j = idx // GNX
        if i > 0 and dist[idx - 1] > d:
            dist[idx - 1] = d; dq.append(idx - 1)
        if i + 1 < GNX and dist[idx + 1] > d:
            dist[idx + 1] = d; dq.append(idx + 1)
        if j > 0 and dist[idx - GNX] > d:
            dist[idx - GNX] = d; dq.append(idx - GNX)
        if j + 1 < GNZ and dist[idx + GNX] > d:
            dist[idx + GNX] = d; dq.append(idx + GNX)

    def fac_at(x, z):
        i, j = _gidx(x, z)
        d_m = dist[j * GNX + i] * GCELL
        t = (d_m - 0.5) / BLEND_M
        if t <= 0.0:
            return 0.0
        if t >= 1.0:
            return 1.0
        return t * t * (3.0 - 2.0 * t)

    hn = []
    for j in range(NZ + 1):
        z = FZ0 + j * COARSE
        row = []
        for i in range(NX + 1):
            x = FX0 + i * COARSE
            row.append(round(_hill(x, z) * fac_at(x, z), 4))
        hn.append(row)
    _HN = hn
    _READY = True


def height(x: float, z: float) -> float:
    if not _READY or _HN is None:
        return 0.0
    if x <= FX0 or x >= FX1 or z <= FZ0 or z >= FZ1:
        return 0.0
    u = (x - FX0) / COARSE
    v = (z - FZ0) / COARSE
    i = int(u)
    j = int(v)
    if i >= NX:
        i = NX - 1
    if j >= NZ:
        j = NZ - 1
    fu = u - i
    fv = v - j
    h00 = _HN[j][i]
    h10 = _HN[j][i + 1]
    h01 = _HN[j + 1][i]
    h11 = _HN[j + 1][i + 1]
    return ((h00 * (1.0 - fu) + h10 * fu) * (1.0 - fv)
            + (h01 * (1.0 - fu) + h11 * fu) * fv)


def normal(x, z):
    e = 1.2
    gx = (height(x + e, z) - height(x - e, z)) / (2.0 * e)
    gz = (height(x, z + e) - height(x, z - e)) / (2.0 * e)
    inv = 1.0 / math.sqrt(gx * gx + 1.0 + gz * gz)
    return (-gx * inv, inv, -gz * inv)


def ca(x, z):
    n = (0.5 * math.sin(x * 0.061 + 0.3) * math.cos(z * 0.053 - 0.8)
         + 0.5 * math.sin((x + z) * 0.037 + 2.0))
    return max(0.78, min(1.0, 0.90 + 0.10 * n))


def height_stats():
    """Report min/max/mean interior heights on the fine sampling grid."""
    if not _READY or _HN is None:
        return {}
    vals = []
    open_vals = []
    for j in range(0, 171):
        z = FZ0 + j * 2.0
        for i in range(0, 211):
            x = FX0 + i * 2.0
            h = height(x, z)
            vals.append(h)
            if h > 0.05:
                open_vals.append(h)
    n = len(vals)
    return {
        "min": round(min(vals), 3), "max": round(max(vals), 3),
        "mean": round(sum(vals) / n, 3),
        "open_min": round(min(open_vals), 3) if open_vals else 0.0,
        "open_max": round(max(open_vals), 3) if open_vals else 0.0,
        "open_share_pct": round(100.0 * len(open_vals) / n, 1),
    }


# --- adaptive mesh ---------------------------------------------------------

def _chunk(x, z):
    i = int((x - FX0) / ((FX1 - FX0) / 4.0))
    j = int((z - FZ0) / ((FZ1 - FZ0) / 3.0))
    i = 0 if i < 0 else (3 if i > 3 else i)
    j = 0 if j < 0 else (2 if j > 2 else j)
    return "gnd_%d_%d" % (j, i)


# T-017 review: the baked concrete apron in front of the boiler is an
# organic ragged polygon mesh (authored in build_art_assets.py directly via
# MeshBuilder, planar uv1 chart for the baker) lifted 6 cm above the flat
# terrain; no rectangular hole/clip in the terrain is needed anymore.
BAKE_PAD_CENTER = (-102.0, -103.0)
BAKE_PAD_RX, BAKE_PAD_RZ = 15.2, 5.0
BAKE_PAD_Y = 0.06
BAKE_RECTS = []


def bake_pad_ring(n=56):
    """Organic ragged outline of the baked boiler apron (CCW from +Y)."""
    cx, cz = BAKE_PAD_CENTER
    pts = []
    for i in range(n):
        th = 2.0 * math.pi * i / n
        rad = (1.0 + 0.14 * math.sin(3.0 * th + 0.9)
               + 0.08 * math.sin(5.0 * th + 2.2)
               + 0.04 * math.sin(9.0 * th + 0.4))
        x = cx + BAKE_PAD_RX * rad * math.cos(th)
        z = cz + BAKE_PAD_RZ * rad * math.sin(th)
        rad2 = 1.0 + 0.12 * _en(x * 0.7, z * 0.7)
        pts.append((cx + (x - cx) * rad2, cz + (z - cz) * rad2))
    area = 0.0
    for i in range(n):
        x1, z1 = pts[i]
        x2, z2 = pts[(i + 1) % n]
        area += x1 * z2 - x2 * z1
    if area < 0.0:
        pts.reverse()
    return pts


def _clip_half(poly, axis, bound, keep_le):
    out = []
    n = len(poly)
    for i in range(n):
        p = poly[i]
        q = poly[(i + 1) % n]
        if keep_le:
            pin = p[axis] <= bound + 1e-9
            qin = q[axis] <= bound + 1e-9
        else:
            pin = p[axis] >= bound - 1e-9
            qin = q[axis] >= bound - 1e-9
        if pin:
            out.append(p)
        if pin != qin:
            den = q[axis] - p[axis]
            t = (bound - p[axis]) / den if abs(den) > 1e-12 else 0.0
            out.append((p[0] + t * (q[0] - p[0]),
                        p[1] + t * (q[1] - p[1]),
                        p[2] + t * (q[2] - p[2])))
    return out


def _subtract_rect(poly, x0, z0, x1, z1):
    xs = [p[0] for p in poly]
    zs = [p[2] for p in poly]
    if max(xs) <= x0 or min(xs) >= x1 or max(zs) <= z0 or min(zs) >= z1:
        return [poly]
    pieces = []
    left = _clip_half(poly, 0, x0, True)
    if len(left) >= 3:
        pieces.append(left)
    right = _clip_half(poly, 0, x1, False)
    if len(right) >= 3:
        pieces.append(right)
    mid = _clip_half(_clip_half(poly, 0, x0, False), 0, x1, True)
    if len(mid) >= 3:
        below = _clip_half(mid, 2, z0, True)
        if len(below) >= 3:
            pieces.append(below)
        above = _clip_half(mid, 2, z1, False)
        if len(above) >= 3:
            pieces.append(above)
    return pieces


def _emit_clipped(g, mat, p0, p1, p2):
    pieces = [[p0, p1, p2]]
    for (x0, z0, x1, z1) in BAKE_RECTS:
        nxt = []
        for poly in pieces:
            nxt.extend(_subtract_rect(poly, x0, z0, x1, z1))
        pieces = nxt
        if not pieces:
            return
    for poly in pieces:
        for k in range(1, len(poly) - 1):
            _emit(g, mat, poly[0], poly[k], poly[k + 1])


def _emit(g, mat, p0, p1, p2):
    t = tile_of(mat)
    cx = (p0[0] + p1[0] + p2[0]) / 3.0
    cz = (p0[2] + p1[2] + p2[2]) / 3.0
    mesh = _chunk(cx, cz)
    g.tri(mesh, mat, p0, p1, p2,
          (p0[0] / t, p0[2] / t),
          (p1[0] / t, p1[2] / t),
          (p2[0] / t, p2[2] / t))


def _is_fine(cx0, cz0):
    keys = set()
    for iu in (0.15, 0.5, 0.85):
        x = cx0 + COARSE * iu
        for iv in (0.15, 0.5, 0.85):
            z = cz0 + COARSE * iv
            keys.add(material_at(x, z))
            if len(keys) > 1:
                return True
    return False


def build_ground(g) -> None:
    """Emit the interior ground mesh into builder g (after configure())."""
    if not _READY:
        raise RuntimeError("bv3_ground.configure() was not called")
    for iz in range(NZ):
        z0 = FZ0 + iz * COARSE
        z1 = z0 + COARSE
        for ix in range(NX):
            x0 = FX0 + ix * COARSE
            x1 = x0 + COARSE
            if _is_fine(x0, z0):
                # 3x3 sub-grid; every vertex samples the same bilinear field
                n = 3
                pts = [[(x0 + (x1 - x0) * u / n, height(x0 + (x1 - x0) * u / n,
                                                       z0 + (z1 - z0) * v / n),
                         z0 + (z1 - z0) * v / n)
                        for u in range(n + 1)] for v in range(n + 1)]
                for v in range(n):
                    for u in range(n):
                        mx = x0 + (x1 - x0) * (u + 0.5) / n
                        mz = z0 + (z1 - z0) * (v + 0.5) / n
                        mat = material_at(mx, mz)
                        a = pts[v][u]
                        b = pts[v + 1][u]
                        c = pts[v + 1][u + 1]
                        d = pts[v][u + 1]
                        _emit_clipped(g, mat, a, b, c)
                        _emit_clipped(g, mat, a, c, d)
            else:
                mat = material_at(x0 + COARSE * 0.5, z0 + COARSE * 0.5)
                p00 = (x0, height(x0, z0), z0)
                p10 = (x1, height(x1, z0), z0)
                p11 = (x1, height(x1, z1), z1)
                p01 = (x0, height(x0, z1), z1)
                # CCW seen from above (+Y normal), same winding as fine
                # cells: reverse-wound ground was backface-culled in GL.
                _emit_clipped(g, mat, p00, p11, p10)
                _emit_clipped(g, mat, p00, p01, p11)


def mesh_stats():
    """Count coarse/fine cells and estimated triangles."""
    fine = 0
    for iz in range(NZ):
        for ix in range(NX):
            if _is_fine(FX0 + ix * COARSE, FZ0 + iz * COARSE):
                fine += 1
    coarse = NX * NZ - fine
    return {"coarse": coarse, "fine": fine,
            "tris": coarse * 2 + fine * 18,
            "nodes": (NX + 1) * (NZ + 1)}
