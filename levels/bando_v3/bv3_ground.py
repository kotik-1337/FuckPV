# SPDX-License-Identifier: MIT
"""bv3_ground.py - T-020 organic ground: relief, curvy ragged coatings, adaptive mesh.

Replaces the T-017 2 m / 3.33 m stepped material grid (the "Minecraft"
staircase borders of the PO video review) with a qualitatively different
construction:
  * material field = layered organic masks (exact building floors, ragged
    concrete/gravel pads with worn dirt fringes, winding asphalt roads with
    variable width, ragged noise shoulders, organic repair patches/potholes
    inside the asphalt, large soft dirt/dry-grass patches) evaluated on
    continuous noise functions, not on cells;
  * an adaptive quadtree mesh (10 m -> 5 m -> 2.5 m -> 1.25 m) that only
    refines cells straddling a material boundary; every leaf triangle is
    assigned the material of its centroid, so the borders follow the noisy
    masks at ~1.25 m instead of 3.33 m blocks;
  * all vertices sample the same 10 m-node bilinear height field whose edges
    are linear in x/z, so T-junctions between coarse/fine cells never crack;
  * warped world-space UVs, larger tiles and multi-scale per-vertex ``ca``
    variation break the 9 m wallpaper lattice on every ground material.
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
MIN_SIZE = 5.0              # smallest quadtree leaf near a material border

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
# Same centre lines / nominal widths as before (access to every zone and
# spawn is preserved); borders are now ragged noise shoulders, not grid rows.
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
# pads: (material, cx, cz, hx, hz) ragged lobed blobs (same footprints as
# T-017 so buildings/props keep their flat aprons)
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
    ("gv_dirt", -70.0, 96.0, 24.0, 15.0),
    ("gv_dirt", 66.0, 92.0, 28.0, 17.0),
    ("gv_dirt", -160.0, -8.0, 22.0, 28.0),
    ("gv_dirt", 92.0, -58.0, 20.0, 22.0),
    ("gv_dirt", -40.0, -58.0, 26.0, 15.0),
    ("gv_grass_dry", 108.0, 66.0, 24.0, 15.0),
    ("gv_grass_dry", -8.0, 118.0, 20.0, 11.0),
    ("gv_grass_dry", -172.0, -128.0, 24.0, 17.0),
    ("gv_grass_dry", 6.0, -148.0, 28.0, 15.0),
]
# small organic road repair patches / mud potholes (material, cx, cz, rx, rz)
# elongated along the road, only a handful (no repeating decal stamps).
ROAD_PATCHES = [
    ("gv_asphalt_patch", 0.8, 140.0, 2.1, 4.6),
    ("gv_asphalt_patch", 3.6, 82.0, 2.0, 4.8),
    ("gv_asphalt_patch", 26.0, 56.0, 2.6, 3.6),
    ("gv_asphalt_patch", -70.0, 129.8, 4.5, 1.7),
    ("gv_asphalt_patch", -122.0, 129.4, 5.0, 1.6),
    ("gv_asphalt_patch", 150.0, 4.0, 5.2, 1.8),
    ("gv_asphalt_patch", 163.0, -30.0, 1.8, 4.8),
    ("gv_asphalt_patch", 164.2, -84.0, 1.8, 4.5),
    ("gv_asphalt_patch", 39.8, -64.0, 1.9, 4.8),
    ("gv_dirt", 1.9, 126.0, 1.4, 2.1),
    ("gv_dirt", 8.2, 74.0, 1.5, 1.9),
    ("gv_dirt", -110.0, 130.2, 2.1, 1.2),
    ("gv_dirt", 163.2, -52.0, 1.2, 1.9),
    ("gv_dirt", 40.2, -90.0, 1.3, 2.0),
]
# building floors (exact rectangles, no noisy edge): (mat, x0, z0, x1, z1)
FLOOR_RECTS = [
    ("gv_concrete", -20.25, -32.25, 100.25, 40.25),      # CEX No.1
    ("gv_concrete", -119.25, -126.25, -84.75, -107.75),  # boiler house
]

# T-021: footprints of all ground-standing buildings / large props
# (world x0, z0, x1, z1, yaw-aligned AABB).  The coarse height-field nodes
# covering these rectangles are forced to 0 so the terrain never rises into
# a building plinth / floor (D-17 «утопленное в склоне здание»), and the
# ground mesh under them is lowered 5 cm below the model floors to avoid
# coplanar z-fighting (double-floor audit).
BUILDING_RECTS = [
    (-20.25, -32.25, 100.25, 40.25),      # CEX No.1
    (-119.25, -126.25, -84.75, -107.75),  # boiler house
    (-122.9, -136.9, -117.1, -131.1),     # chimney base
    (-200.0, 106.25, -170.0, 117.75),     # panel 5 A
    (-165.0, 106.25, -135.0, 117.75),     # panel 5 B
    (-195.0, 152.25, -165.0, 163.75),     # panel 5 C (yaw 180)
    (-134.0, 144.0, -116.0, 156.0),       # panel 9 (yaw 180)
    (-80.25, 109.75, -43.75, 124.25),     # admin main block
    (-44.25, 118.25, -28.25, 128.75),     # admin canteen annex
    (-143.25, 31.75, -116.75, 44.25),     # autopark
    (-168.05, 82.65, -142.75, 89.15),     # garages row A (yaw 180)
    (-168.05, 70.45, -142.75, 76.95),     # garages row B
    (-171.65, 56.85, -169.35, 59.15),     # toilet z06
    (-140.15, 154.85, -137.85, 157.15),   # toilet z07
    (178.75, -38.25, 185.25, -33.75),     # fuel depot pump house (GMS)
    (200.4, -35.6, 203.6, -32.4),         # guard booth
    (26.75, 82.75, 33.25, 87.25),         # transformer substation TP
    (129.65, 38.85, 150.35, 49.15),       # storage shed
    (101.75, 13.75, 114.25, 22.25),       # loading dock
    (134.75, 94.75, 165.25, 115.25),      # ruins
    (-170.1, -47.1, -159.2, -42.9),       # water tower base + booth
    (9.0, 153.0, 19.0, 159.0),            # checkpoint + barrier/bollards
    (-15.2, 153.9, -6.8, 156.1),          # entrance stele pedestal
    (-17.4, 162.5, -14.6, 163.5),         # notice board
    (10.4, 112.6, 13.6, 117.4),           # bus stop (yaw 90)
    (-193.4, 143.7, -186.6, 148.3),       # greenhouse
]

# ground under building footprints is lowered 5 cm below the model floors
LOWER_RECTS = [(x0, z0, x1, z1) for (_m, x0, z0, x1, z1) in FLOOR_RECTS]
for (_x0, _z0, _x1, _z1) in BUILDING_RECTS:
    LOWER_RECTS.append((_x0, _z0, _x1, _z1))


def _smooth(a: float) -> float:
    """Smooth 1D pseudo-noise in [-1, 1]."""
    return (0.52 * math.sin(a)
            + 0.31 * math.sin(a * 2.17 + 1.3)
            + 0.17 * math.sin(a * 0.53 + 0.4))


def _edge_noise(x: float, z: float, s: float) -> float:
    """Multi-scale ragged border noise ~[-1, 1], wavelengths 10..80 m."""
    return (0.50 * math.sin(x * 0.089 + z * 0.061 + s)
            + 0.30 * math.sin(x * 0.211 - z * 0.167 + 2.1 + s * 1.3)
            + 0.14 * math.sin(x * 0.487 + z * 0.401 + 0.7 + s * 0.7))


def _blob_hit(x, z, cx, cz, hx, hz, seed, amp, rag=0.5, nscale=1.0):
    """Lobed rotated ellipse with harmonic + ragged noise contour.

    nscale < 1 stretches the border noise to longer wavelengths so a coarse
    5 m contour mesh follows a smooth organic curve without zigzag corners."""

    dx = x - cx
    dz = z - cz
    lim = 1.0 + amp * 1.15 + rag * 0.85
    if abs(dx) > hx * lim + 2.5 or abs(dz) > hz * lim + 2.5:
        return False
    ang = ((int(cx * 3.0 + cz * 5.0 + seed * 7.0)) % 360) * (math.pi / 180.0)
    ca, sa = math.cos(ang), math.sin(ang)
    ux = (dx * ca + dz * sa) / hx
    uz = (-dx * sa + dz * ca) / hz
    d = math.hypot(ux, uz)
    if d > lim:
        return False
    th = math.atan2(uz, ux)
    ph = seed * 1.37 + cx * 0.071 + cz * 0.113
    rad = (1.0
           + amp * (0.50 * math.sin(3.0 * th + ph)
                    + 0.27 * math.sin(5.0 * th + ph * 1.9)
                    + 0.13 * math.sin(7.0 * th + ph * 0.7))
           - rag * 0.58 * _edge_noise(x * nscale, z * nscale, ph))
    return d <= rad


def _road_info():
    """Precomputed cumulative lengths / bboxes for every road polyline."""
    out = []
    for (mat, hw, pts) in ROADS:
        cum = [0.0]
        segs = []
        for k in range(len(pts) - 1):
            ax, az = pts[k]
            bx, bz = pts[k + 1]
            dx, dz = bx - ax, bz - az
            l = math.hypot(dx, dz)
            segs.append((ax, az, dx, dz, max(l * l, 1e-12), l))
            cum.append(cum[-1] + l)
        xs = [p[0] for p in pts]
        zs = [p[1] for p in pts]
        out.append({
            "mat": mat, "hw": hw, "pts": pts, "segs": segs, "cum": cum,
            "x0": min(xs) - hw - 5.0, "x1": max(xs) + hw + 5.0,
            "z0": min(zs) - hw - 5.0, "z1": max(zs) + hw + 5.0,
        })
    return out


_ROADS = _road_info()


def _road_eval(x, z, i):
    """Return (road_mat or None, shoulder?) for point (x, z) against road i."""
    info = _ROADS[i]
    if x < info["x0"] or x > info["x1"] or z < info["z0"] or z > info["z1"]:
        return None, False
    hw = info["hw"]
    best = 1e30
    best_s = 0.0
    for k, (ax, az, dx, dz, l2, seg_len) in enumerate(info["segs"]):
        t = ((x - ax) * dx + (z - az) * dz) / l2
        if t < 0.0:
            t = 0.0
        elif t > 1.0:
            t = 1.0
        qx = ax + t * dx
        qz = az + t * dz
        d2 = (x - qx) ** 2 + (z - qz) ** 2
        if d2 < best:
            best = d2
            best_s = info["cum"][k] + t * seg_len
    d = math.sqrt(best)
    wfac = 0.90 + 0.17 * _smooth(best_s * 0.037 + i * 2.3)
    # ragged edges: low-frequency meander + short torn chunks
    edge = (1.35 * _edge_noise(x, z, i * 3.7 + 0.5)
            + 0.55 * _edge_noise(x * 1.7, z * 1.7, i * 1.1 + 4.0))
    body_lim = hw * wfac + edge
    if d <= body_lim:
        # repair patches / potholes inside the asphalt (organic blobs)
        for pi, (pmat, pcx, pcz, prx, prz) in enumerate(ROAD_PATCHES):
            if abs(x - pcx) > prx * 2.5 + 2.0 or abs(z - pcz) > prz * 2.5 + 2.0:
                continue
            if _blob_hit(x, z, pcx, pcz, prx, prz, 120 + pi, 0.42, 0.55):
                return pmat, False
        return info["mat"], False
    # ragged packed-dirt verge only along intermittent stretches (worn
    # edges come and go instead of a uniform halo around every road)
    if _smooth(best_s * 0.021 + i * 1.7) > 0.12:
        sh_lim = hw * wfac + 1.1 + 2.5 * max(0.0, _edge_noise(
            x * 0.83, z * 0.83, i * 2.9 + 7.0))
        if d <= sh_lim:
            return None, True
    return None, False


def _pad_hit(x, z, i):
    mat, cx, cz, hx, hz = PADS[i]
    return _blob_hit(x, z, cx, cz, hx, hz, 10 + i, 0.42, 0.64, 0.92)


def material_at(x: float, z: float) -> str:
    for (mat, x0, z0, x1, z1) in FLOOR_RECTS:
        if x0 <= x <= x1 and z0 <= z <= z1:
            return mat
    for i in range(len(PADS)):
        if _pad_hit(x, z, i):
            return PADS[i][0]
    shoulder = False
    for i in range(len(_ROADS)):
        rm, sh = _road_eval(x, z, i)
        if rm is not None:
            return rm
        if sh:
            shoulder = True
    if shoulder:
        return "gv_dirt"
    # ragged worn dirt fringe around concrete pads (soft transition)
    for i in range(len(PADS)):
        mat, cx, cz, hx, hz = PADS[i]
        if mat != "gv_concrete":
            continue
        if _blob_hit(x, z, cx, cz, hx + 1.5, hz + 1.5, 60 + i, 0.42, 0.64, 0.92):
            return "gv_dirt"
    for i, (mat, cx, cz, hx, hz) in enumerate(PATCHES):
        if _blob_hit(x, z, cx, cz, hx, hz, 40 + i, 0.52, 0.70, 0.66):
            return mat
    return "gv_dirt_grass"


def road_or_pad_at(x: float, z: float) -> bool:
    """True on building floors, pads and asphalt roads (flat terrain)."""
    for (_m, x0, z0, x1, z1) in FLOOR_RECTS:
        if x0 <= x <= x1 and z0 <= z <= z1:
            return True
    for i in range(len(PADS)):
        if _pad_hit(x, z, i):
            return True
    for i in range(len(_ROADS)):
        rm, sh = _road_eval(x, z, i)
        if rm is not None or sh:
            return True
    for i in range(len(PADS)):
        mat, cx, cz, hx, hz = PADS[i]
        if mat == "gv_concrete" and _blob_hit(x, z, cx, cz, hx + 1.5,
                                               hz + 1.5, 60 + i, 0.40, 0.75,
                                               0.55):
            return True
    return False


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
    # roads/pads/floors (their whole ragged apron stays flat under terrain)
    nxg, nzg = GNX, GNZ
    for j in range(nzg):
        z = FZ0 + (j + 0.5) * GCELL
        row = j * nxg
        for i in range(nxg):
            if occ[row + i]:
                continue
            x = FX0 + (i + 0.5) * GCELL
            if road_or_pad_at(x, z):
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
    # T-021: zero every coarse node whose 10 m cell can touch a building
    # footprint, so bilinear interpolation is exactly 0 inside it.  Without
    # this, terrain in the cell corner nodes rose up to 0.8 m into plinths
    # and lower floors (D-17).
    for (x0, z0, x1, z1) in BUILDING_RECTS:
        i0 = max(0, int(math.floor((x0 - FX0) / COARSE)))
        i1 = min(NX, int(math.ceil((x1 - FX0) / COARSE)))
        j0 = max(0, int(math.floor((z0 - FZ0) / COARSE)))
        j1 = min(NZ, int(math.ceil((z1 - FZ0) / COARSE)))
        for j in range(j0, j1 + 1):
            row = hn[j]
            for i in range(i0, i1 + 1):
                row[i] = 0.0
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
    """Multi-scale luminance modulation for ground vertex ``ca`` bytes.

    Breaks any residual texture periodicity on large fields with smooth
    ~30..170 m patches (0.78..1.0), bilinear-safe across the 10 m grid.
    """
    n = (0.50 * math.sin(x * 0.023 + 0.3) * math.cos(z * 0.021 - 0.8)
         + 0.32 * math.sin((x + z) * 0.035 + 2.0)
         + 0.20 * math.sin(x * 0.067 - z * 0.059 + 1.1)
         + 0.12 * math.sin((x - z) * 0.089 + 0.5))
    return max(0.78, min(1.0, 0.90 + 0.11 * n))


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


# T-017: the baked concrete apron in front of the boiler is an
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
        rad2 = 1.0 + 0.12 * _edge_noise(x * 0.7, z * 0.7, 0.5)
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


def _uv_warp(x, z):
    """Low-frequency domain warp (<= 2.4 m) hiding the world UV lattice."""
    wx = (2.0 * math.sin(z * 0.026 + 1.1) + 1.0 * math.sin((x + z) * 0.043 + 0.4)
          + 0.6 * math.sin((x - z) * 0.079 + 2.3))
    wz = (2.0 * math.sin(x * 0.023 - 0.3) + 1.0 * math.sin((x - z) * 0.048 + 1.7)
          + 0.6 * math.sin((x + z) * 0.071 + 0.9))
    return x + wx, z + wz


def _emit(g, mat, p0, p1, p2):
    t = tile_of(mat)
    cx = (p0[0] + p1[0] + p2[0]) / 3.0
    cz = (p0[2] + p1[2] + p2[2]) / 3.0
    mesh = _chunk(cx, cz)
    uvs = []
    for p in (p0, p1, p2):
        ux, uz = _uv_warp(p[0], p[2])
        uvs.append((ux / t, uz / t))
    g.tri(mesh, mat, p0, p1, p2, uvs[0], uvs[1], uvs[2])


def _hpt(x, z):
    h = height(x, z)
    # Keep the ground-floor mesh 5 cm below the building model floors
    # (which top out at y=0 and cover the exact same footprints): no
    # coplanar z-fighting inside CEX / boiler / every house (T-021 double
    # floor audit).
    for (x0, z0, x1, z1) in LOWER_RECTS:
        if x0 + 1e-6 < x < x1 - 1e-6 and z0 + 1e-6 < z < z1 - 1e-6:
            h -= 0.05
            break
    return (x, h, z)


def _emit_cell(g, x0, z0, size, mat):
    x1 = x0 + size
    z1 = z0 + size
    a = _hpt(x0, z0)
    b = _hpt(x1, z0)
    c = _hpt(x1, z1)
    d = _hpt(x0, z1)
    # CCW seen from above (+Y normal), same winding as before.
    _emit(g, mat, a, c, b)
    _emit(g, mat, a, d, c)


def _build_cell(g, x0, z0, size, cm, depth):
    """Quadtree cell: cm = materials at (x0,z0),(x1,z0),(x1,z1),(x0,z1)."""
    x1 = x0 + size
    z1 = z0 + size
    xm = x0 + size * 0.5
    zm = z0 + size * 0.5
    mc = material_at(xm, zm)
    mn = material_at(xm, z0)
    ms = material_at(xm, z1)
    mw = material_at(x0, zm)
    me = material_at(x1, zm)
    if (cm[0] == cm[1] == cm[2] == cm[3] == mc == mn == ms == mw == me):
        _emit_cell(g, x0, z0, size, mc)
        return
    if size > MIN_SIZE + 1e-9:
        allm = set(cm) | {mc, mn, ms, mw, me}
        if allm <= {"gv_dirt_grass", "gv_dirt", "gv_grass_dry"}:
            _clip_leaf(g, x0, z0, size, cm)
            return
    if size <= MIN_SIZE + 1e-9:
        if size > 2.5 + 1e-9:
            allm = set(cm) | {mc, mn, ms, mw, me}
            if any(m.startswith("gv_asphalt") for m in allm):
                half = size * 0.5
                _build_cell(g, x0, z0, half, (cm[0], mn, mc, mw), depth + 1)
                _build_cell(g, xm, z0, half, (mn, cm[1], me, mc), depth + 1)
                _build_cell(g, xm, zm, half, (mc, me, cm[2], ms), depth + 1)
                _build_cell(g, x0, zm, half, (mw, mc, ms, cm[3]), depth + 1)
                return
        _clip_leaf(g, x0, z0, size, cm)
        return
    half = size * 0.5
    # children corner material cache: corners + edge mids + center
    _build_cell(g, x0, z0, half, (cm[0], mn, mc, mw), depth + 1)
    _build_cell(g, xm, z0, half, (mn, cm[1], me, mc), depth + 1)
    _build_cell(g, xm, zm, half, (mc, me, cm[2], ms), depth + 1)
    _build_cell(g, x0, zm, half, (mw, mc, ms, cm[3]), depth + 1)



def _emit_poly(g, mat, pts2):
    """Emit a convex 2D (x,z) polygon with fan triangulation (+Y normal)."""
    n = len(pts2)
    if n < 3:
        return
    p0 = _hpt(pts2[0][0], pts2[0][1])
    for k in range(1, n - 1):
        p1 = _hpt(pts2[k][0], pts2[k][1])
        p2 = _hpt(pts2[k + 1][0], pts2[k + 1][1])
        dx1, dz1 = p1[0] - p0[0], p1[2] - p0[2]
        dx2, dz2 = p2[0] - p0[0], p2[2] - p0[2]
        cy = dz1 * dx2 - dx1 * dz2
        if abs(cy) < 1e-9:
            continue
        if cy < 0.0:
            _emit(g, mat, p0, p2, p1)
        else:
            _emit(g, mat, p0, p1, p2)


def _edge_cross(ax, az, bx, bz):
    """Canonical bisection crossing of the material contour on an edge.

    Canonical endpoint order guarantees the same point is computed from both
    neighbouring cells (no hairline cracks between clipped cells)."""
    if (ax, az) > (bx, bz):
        ax, az, bx, bz = bx, bz, ax, az
    ma = material_at(ax, az)
    mb = material_at(bx, bz)
    if ma == mb:
        return ((ax + bx) * 0.5, (az + bz) * 0.5, ma)
    for _ in range(10):
        mx = (ax + bx) * 0.5
        mz = (az + bz) * 0.5
        if material_at(mx, mz) == ma:
            ax, az = mx, mz
        else:
            bx, bz = mx, mz
    return ((ax + bx) * 0.5, (az + bz) * 0.5, ma)


def _emit_center_fan(g, x0, z0, size):
    """Fallback leaf for 3+ material junctions: 4 centroid-labelled tris."""
    x1 = x0 + size
    z1 = z0 + size
    cx = x0 + size * 0.5
    cz = z0 + size * 0.5
    corners = ((x0, z0), (x1, z0), (x1, z1), (x0, z1))
    for i in range(4):
        ax, az = corners[i]
        bx, bz = corners[(i + 1) % 4]
        tx = (ax + bx + cx) / 3.0
        tz = (az + bz + cz) / 3.0
        mat = material_at(tx, tz)
        p0 = _hpt(cx, cz)
        p1 = _hpt(ax, az)
        p2 = _hpt(bx, bz)
        dx1, dz1 = p1[0] - p0[0], p1[2] - p0[2]
        dx2, dz2 = p2[0] - p0[0], p2[2] - p0[2]
        if dz1 * dx2 - dx1 * dz2 < 0.0:
            _emit(g, mat, p0, p2, p1)
        else:
            _emit(g, mat, p0, p1, p2)


def _clip_leaf(g, x0, z0, size, cm):
    """Clip a mixed leaf cell along the material contour(s).

    Exact edge cross-points give smooth oblique borders instead of the
    axis-aligned staircase of per-cell material assignment, while keeping
    the triangle count low (5 m leaves + coarse uniform cells)."""
    x1 = x0 + size
    z1 = z0 + size
    cx = x0 + size * 0.5
    cz = z0 + size * 0.5
    mc = material_at(cx, cz)
    corners = ((x0, z0, cm[0]), (x1, z0, cm[1]),
               (x1, z1, cm[2]), (x0, z1, cm[3]))
    labels = set(c[2] for c in corners)
    if len(labels) == 1:
        _emit_cell(g, x0, z0, size, mc)
        return
    cross = [None, None, None, None]
    for i in range(4):
        a = corners[i]
        b = corners[(i + 1) % 4]
        if a[2] != b[2]:
            cross[i] = _edge_cross(a[0], a[1], b[0], b[1])
    present = [i for i in range(4) if cross[i] is not None]
    if len(labels) == 2 and len(present) == 2:
        if mc not in labels:
            _emit_center_fan(g, x0, z0, size)
            return
        e1, e2 = present

        def arc(s, e):
            pts = [(cross[s][0], cross[s][1])]
            i = (s + 1) % 4
            while True:
                pts.append((corners[i][0], corners[i][1]))
                if i == e:
                    break
                i = (i + 1) % 4
            pts.append((cross[e][0], cross[e][1]))
            return pts, corners[(s + 1) % 4][2]

        p1, m1 = arc(e1, e2)
        p2, m2 = arc(e2, e1)
        _emit_poly(g, m1, p1)
        _emit_poly(g, m2, p2)
        return
    if len(labels) == 2 and len(present) == 4:
        # checkerboard: cut off every corner triangle + centre quad
        for i in range(4):
            prev_e = (i + 3) % 4
            pts = [(cross[prev_e][0], cross[prev_e][1]),
                   (corners[i][0], corners[i][1]),
                   (cross[i][0], cross[i][1])]
            _emit_poly(g, corners[i][2], pts)
        centre = [(cross[0][0], cross[0][1]), (cross[1][0], cross[1][1]),
                  (cross[2][0], cross[2][1]), (cross[3][0], cross[3][1])]
        _emit_poly(g, mc, centre)
        return
    _emit_center_fan(g, x0, z0, size)

_GROUND_TRIS = None


def build_ground(g) -> None:
    """Emit the interior ground mesh into builder g (after configure())."""
    global _GROUND_TRIS
    if not _READY:
        raise RuntimeError("bv3_ground.configure() was not called")
    n_tri = 0
    for iz in range(NZ):
        z0 = FZ0 + iz * COARSE
        z1 = z0 + COARSE
        for ix in range(NX):
            x0 = FX0 + ix * COARSE
            x1 = x0 + COARSE
            cm = (material_at(x0, z0), material_at(x1, z0),
                  material_at(x1, z1), material_at(x0, z1))
            before = g.tri_count()
            _build_cell(g, x0, z0, COARSE, cm, 0)
            n_tri += g.tri_count() - before
    _GROUND_TRIS = n_tri


def mesh_stats():
    """Count coarse/fine cells and estimated triangles."""
    tri = _GROUND_TRIS
    return {"tris": tri if tri is not None else 0,
            "min_leaf_m": MIN_SIZE, "nodes": (NX + 1) * (NZ + 1)}
