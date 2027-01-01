#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""build_level.py - T-006b deterministic final-art level generator for bando_v2.

Generates ``levels/bando_v2/level.json`` (schema 1.1) from explicit tables.
World geometry (merged zone meshes, halos, decals) and hero PROP entries come
from ``bv_art.py``; physics is the explicit ``colliders[]`` table below.
Colliders are authored edge-to-edge (touching faces, no >1 mm penetration) so
validator V-09 stays at zero errors. The OOB envelope and the free crane dive
well x[158,172] z[-108,-92] y[15,190] are preserved from T-006a.

Run:
    python levels/bando_v2/build_level.py            # (re)write level.json
    python levels/bando_v2/build_level.py --check    # also run local checks
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LEVEL_JSON = HERE / "level.json"
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import bv_art                     # noqa: E402
from bv_art_base import material, yaw_quat  # noqa: E402

GROUND_MESHES = [
    ("sg_ground_nw", "mesh://levels/bando_v2/ground_nw.mtmesh", "ground_dirt"),
    ("sg_ground_ne", "mesh://levels/bando_v2/ground_ne.mtmesh", "ground_asphalt"),
    ("sg_ground_sw", "mesh://levels/bando_v2/ground_sw.mtmesh", "ground_concrete"),
    ("sg_ground_se", "mesh://levels/bando_v2/ground_se.mtmesh", "ground_gravel"),
]

BMIN = [-210.0, -8.0, -160.0]
BMAX = [210.0, 260.0, 160.0]

COLLIDER_MAT = {
    "concrete": {"friction": 0.60, "restitution": 0.10, "surface": "concrete"},
    "metal":    {"friction": 0.42, "restitution": 0.12, "surface": "metal"},
    "wood":     {"friction": 0.55, "restitution": 0.10, "surface": "wood"},
    "dirt":     {"friction": 0.85, "restitution": 0.05, "surface": "dirt"},
}


class Builder:
    """Collider table builder (visuals live in bv_art)."""

    def __init__(self):
        self.colliders: list = []
        self._counter: dict[str, int] = {}
        self.aabbs: dict[str, tuple] = {}

    def _next(self, zone: str) -> int:
        n = self._counter.get(zone, 0) + 1
        self._counter[zone] = n
        return n

    def col(self, zone, cx, cy, cz, sx, sy, sz, *, surface="concrete",
            friction=None, restitution=None):
        n = self._next(zone)
        cid = f"col_{zone}_{n:03d}"
        cm = dict(COLLIDER_MAT.get(surface, COLLIDER_MAT["concrete"]))
        if friction is not None:
            cm["friction"] = friction
        if restitution is not None:
            cm["restitution"] = restitution
        self.colliders.append({
            "id": cid, "type": "box",
            "transform": {"position": [round(cx, 4), round(cy, 4),
                                       round(cz, 4)]},
            "half_extents": [round(sx * 0.5, 4), round(sy * 0.5, 4),
                             round(sz * 0.5, 4)],
            "material": cm, "flags": ["solid"],
        })
        self.aabbs[cid] = (
            [cx - sx * 0.5, cy - sy * 0.5, cz - sz * 0.5],
            [cx + sx * 0.5, cy + sy * 0.5, cz + sz * 0.5])

    def box(self, zone, cx, cz, sx, h, sz, base=0.0, **kw):
        self.col(zone, cx, base + h * 0.5, cz, sx, h, sz, **kw)

    def seg_column(self, zone, cx, cz, h, bands, width=0.6):
        cur = 0.0
        for y0, y1 in bands:
            if y0 - cur > 0.05:
                self.col(zone, cx, (cur + y0) * 0.5, cz,
                         width, y0 - cur, width)
            cur = y1
        if h - cur > 0.05:
            self.col(zone, cx, (cur + h) * 0.5, cz, width, h - cur, width)


def build_boundary(b: Builder):
    b.col("oob", 0.0, -0.5, 0.0, 420.0, 1.0, 320.0,
          surface="dirt", friction=0.85, restitution=0.05)
    for x in (-209.75, 209.75):
        b.col("oob", x, 130.0, 0.0, 0.5, 260.0, 320.0,
              friction=0.2, restitution=0.1)
    for z in (-159.75, 159.75):
        b.col("oob", 0.0, 130.0, z, 419.0, 260.0, 0.5,
              friction=0.2, restitution=0.1)
    b.col("oob", 0.0, 259.75, 0.0, 419.0, 0.5, 319.0,
          friction=0.2, restitution=0.1)


def col_z01(b: Builder):
    z = "z01"
    b.box(z, -20, 58, 12.0, 3.2, 3.2)
    b.col(z, -20, 3.35, 58, 12.6, 0.3, 3.8)
    b.box(z, -38, 74, 6.0, 2.6, 2.6)
    b.box(z, 26, 64, 6.1, 2.6, 2.5)
    b.col(z, 26, 3.9, 64, 6.1, 2.6, 2.5)
    b.box(z, 8, 104, 12.0, 4.0, 0.4)
    b.box(z, 0, 79, 2.6, 0.9, 2.6)
    b.box(z, -8, 70, 2.2, 0.8, 0.9)
    b.box(z, 12, 76, 2.2, 0.8, 0.9)
    b.box(z, -30, 64, 0.7, 1.8, 0.7)
    b.box(z, -36, 66, 2.0, 1.0, 0.9)
    for fx, fz in ((10.0, 56.0), (-42.0, 88.0)):
        b.box(z, fx, fz, 0.4, 8.14, 0.4)
    for px in (-15.0, 3.0):
        b.box(z, px, 72, 0.3, 7.0, 0.3)
    b.box(z, 16, 94, 1.1, 1.0, 0.6)


def col_z02(b: Builder):
    z = "z02"
    b.box(z, -91.5, -33, 29.0, 18.0, 0.8)
    b.box(z, -48.5, -33, 29.0, 18.0, 0.8)
    b.col(z, -70, 14.0, -33, 14.0, 8.0, 0.8)
    b.box(z, -90.5, -77, 31.0, 18.0, 0.8)
    b.box(z, -49.5, -77, 31.0, 18.0, 0.8)
    b.col(z, -70, 13.0, -77, 10.0, 10.0, 0.8)
    b.box(z, -106, -55, 0.8, 18.0, 43.2)
    b.box(z, -34, -38.7, 0.8, 18.0, 10.6)
    b.box(z, -34, -61.3, 0.8, 18.0, 30.6)
    b.col(z, -34, 10.2, -45, 0.8, 15.6, 2.0)
    b.col(z, -91.5, 18.3, -55, 29.0, 0.6, 44.0)
    b.col(z, -48.5, 18.3, -55, 29.0, 0.6, 44.0)
    b.col(z, -70, 18.3, -68.5, 14.0, 0.6, 17.0)
    b.col(z, -70, 18.3, -41.5, 14.0, 0.6, 17.0)
    b.col(z, -70, 13.0, -55, 60.0, 1.2, 1.2)
    for cx, cz in ((-95, -38), (-45, -38), (-95, -72), (-45, -72)):
        b.box(z, cx, cz, 0.7, 18.0, 0.7)
    b.box(z, -88, -66, 8.0, 3.0, 2.0)


def col_z03(b: Builder):
    z = "z03"
    b.box(z, 58, -32, 22.0, 15.0, 0.8)
    b.box(z, 92, -32, 22.0, 15.0, 0.8)
    b.col(z, 75, 12.0, -32, 12.0, 6.0, 0.8)
    b.box(z, 58, -68, 22.0, 15.0, 0.8)
    b.box(z, 92, -68, 22.0, 15.0, 0.8)
    b.col(z, 75, 12.0, -68, 12.0, 6.0, 0.8)
    b.box(z, 47, -39.95, 0.8, 15.0, 15.1)
    b.box(z, 47, -60.05, 0.8, 15.0, 15.1)
    b.col(z, 47, 10.0, -50, 0.8, 10.0, 5.0)
    b.box(z, 103, -50, 0.8, 15.0, 35.2)
    b.col(z, 75, 15.25, -50, 56.0, 0.5, 36.0)
    for cx, cz in ((58, -42), (84, -42), (58, -62), (84, -62)):
        b.box(z, cx, cz, 0.7, 15.0, 0.7)
    b.col(z, 95, 5.2, -50, 13.0, 0.4, 32.0)
    for cx, cz in ((89.5, -62), (100.5, -62), (89.5, -38), (100.5, -38)):
        b.col(z, cx, 2.5, cz, 0.5, 5.0, 0.5, surface="metal")
    b.box(z, 60, -62, 2.0, 1.6, 1.2)


def col_z04(b: Builder):
    z = "z04"
    b.col(z, 155, 52.0, -100, 3.4, 104.0, 3.4)
    b.box(z, 150.0, -100, 6.6, 1.4, 3.0)
    b.box(z, 160.0, -100, 6.6, 1.4, 3.0)
    b.box(z, 155, -104.0, 3.0, 1.4, 4.6)
    b.box(z, 155, -96.0, 3.0, 1.4, 4.6)
    b.col(z, 155, 106.0, -100, 4.0, 4.0, 3.6)
    b.col(z, 155, 110.0, -100, 2.0, 4.0, 2.0)
    seg = 64.0 / 6.0
    for i in range(6):
        cx = 89.0 + seg * (i + 0.5)
        b.col(z, cx, 106.0, -100, seg, 2.2, 2.4)
    b.col(z, 157.3, 105.2, -100, 0.6, 2.4, 2.4, surface="metal")
    b.box(z, 138, -86, 7.0, 3.0, 3.2)
    b.box(z, 172, -84, 2.4, 1.6, 2.4)
    b.col(z, 140, 0.605, -118, 1.2, 1.21, 1.2, surface="metal")


def col_z05(b: Builder):
    z = "z05"
    for lx in (-170.0, -130.0):
        for lz in (38.0, 46.0):
            b.col(z, lx, 10.0, lz, 1.4, 20.0, 1.4)
    # Side end beams joining leg pairs at each side.
    for lx in (-170.0, -130.0):
        b.col(z, lx, 20.45, 42.0, 1.4, 0.9, 9.4)
    b.col(z, -150.0, 22.1, 42.0, 44.0, 2.4, 2.8)
    b.col(z, -146.0, 20.3, 42.0, 2.8, 1.2, 2.4)
    for cx, cz in ((-158.0, 30.0), (-146.0, 30.0), (-158.0, 50.0)):
        b.box(z, cx, cz, 6.0, 2.6, 2.4)
    b.col(z, -124.0, 0.651, 20.0, 6.06, 1.302, 1.92)


def col_z06(b: Builder):
    z = "z06"
    L, H, D = 6.0, 2.6, 2.4
    rows = [
        (-20.0, [-86, -78, -70, -62], 1),
        (-12.0, [-82, -74, -66], 2),
        (3.0, [-92, -84, -76, -68, -60], 1),
        (9.0, [-92, -84, -76, -68, -60], 1),
        (18.0, [-86, -78, -70], 1),
    ]
    for rz, xs, tiers in rows:
        for cx in xs:
            for t in range(tiers):
                b.col(z, cx, H * 0.5 + t * H, rz, L, H, D)
    b.col(z, -60, 5.5, -12, 2.2, 0.3, 12.0, surface="metal")
    b.col(z, -70, 5.4, 18, 2.2, 0.3, 10.0, surface="metal")


def col_z07(b: Builder):
    z = "z07"
    for sx, sz, h in ((92, 34, 34.0), (106, 30, 38.0),
                      (120, 34, 32.0), (134, 30, 36.0)):
        b.box(z, sx, sz, 9.0, h, 9.0)
    for tx in (92, 112, 132):
        b.col(z, tx - 4, 1.0, 80, 0.8, 2.0, 2.4)
        b.col(z, tx + 4, 1.0, 80, 0.8, 2.0, 2.4)
        b.col(z, tx, 3.75, 80, 12.0, 3.5, 3.5)
    for pz in (-26, -18, -10, -2, 6, 14):
        b.col(z, 112.5, 4.0, pz, 0.5, 8.0, 0.5, surface="metal")
        b.col(z, 115.5, 4.0, pz, 0.5, 8.0, 0.5, surface="metal")
    b.col(z, 113.2, 8.8, -5, 0.8, 0.8, 42.0, surface="metal")
    b.col(z, 114.8, 9.4, -5, 0.8, 0.8, 42.0, surface="metal")
    for px in (114, 122, 130, 138):
        b.col(z, px, 4.0, 20, 0.5, 8.0, 0.5, surface="metal")
    b.col(z, 126, 8.8, 20, 26.0, 0.8, 0.8, surface="metal")
    b.col(z, 111.3, 14.0, 30, 0.8, 12.0, 0.8, surface="metal")
    b.box(z, 84, 88, 0.8, 1.1, 0.8)
    b.box(z, 142, 70, 1.4, 1.2, 1.2)


def col_z08(b: Builder):
    z = "z08"
    xs = (-162.0, -138.0)
    zs = (-100.0, -92.0, -84.0)
    bands = [(7.2, 7.5), (14.4, 14.7), (21.6, 21.9), (28.5, 28.8)]
    for cx in xs:
        for cz in zs:
            b.seg_column(z, cx, cz, 28.8, bands)
    for y in (7.2, 14.4, 21.6, 28.8):
        b.col(z, -158.5, y + 0.15, -92, 13.0, 0.3, 24.0)
        b.col(z, -141.5, y + 0.15, -92, 13.0, 0.3, 24.0)
    b.col(z, -133.5, 14.0, -92, 1.6, 28.0, 24.0)
    b.col(z, -130.0, 3.15, -98.0, 1.4, 6.3, 6.6)
    b.col(z, -172.0, 1.2, -88.0, 2.8, 2.4, 3.4)


def col_z09(b: Builder):
    z = "z09"
    for i in range(4):
        b.col(z, -82.5 + i * 55.0, 6.0, 0.0, 55.0, 0.6, 8.0)
    for cx in (-100.0, -40.0, 40.0, 100.0):
        b.box(z, cx, 0.0, 1.0, 5.7, 1.0)
    steps = 4
    for i in range(steps):
        t = (i + 0.5) / steps
        b.box(z, 30.0, 4.0 + t * 24.0, 8.0, max(6.0 * (1 - t), 0.2), 6.0)
    for i in range(steps):
        t = (i + 0.5) / steps
        b.box(z, -20.0, -4.0 - t * 18.0, 8.0, max(6.0 * (1 - t), 0.2),
              18.0 / steps)


def col_z10(b: Builder):
    z = "z10"
    b.col(z, -196.0, 2.5, 0.0, 0.4, 5.0, 295.6)
    b.col(z, 196.0, 2.5, 0.0, 0.4, 5.0, 295.6)
    b.col(z, 0.0, 2.5, -148.0, 392.0, 5.0, 0.4)
    b.col(z, -101.5, 2.5, 148.0, 189.0, 5.0, 0.4)
    b.col(z, 101.5, 2.5, 148.0, 189.0, 5.0, 0.4)
    for tx in (-185.0, 185.0):
        for tz in (-137.0, 137.0):
            b.col(z, tx, 7.0, tz, 3.6, 14.0, 3.6)
            b.col(z, tx, 15.4, tz, 4.2, 2.8, 4.2)
    for mx, mz in ((-185.0, 60.0), (185.0, 60.0),
                   (-185.0, -60.0), (185.0, -60.0),
                   (40.0, 130.0), (82.0, -100.0)):
        b.col(z, mx, 10.15, mz, 0.5, 20.3, 0.5)
    b.box(z, 11, 145, 3.0, 2.6, 2.6)
    b.col(z, 0.0, 1.1, 148.0, 12.0, 0.25, 0.25)


def col_z11(b: Builder):
    z = "z11"
    b.col(z, -120, 6.3, 110, 78.0, 0.6, 48.0)
    for cx, cz in ((-150, 92), (-90, 92), (-150, 124), (-90, 124)):
        b.box(z, cx, cz, 0.7, 6.0, 0.7)
    steps = 3
    d = 14.0 / steps
    for i in range(steps):
        t = (i + 0.5) / steps
        b.box(z, -84 - t * 14.0, 120, d, max(6.0 * t, 0.2), 6.0)
    b.box(z, -132.7, 87, 14.6, 4.0, 0.6)
    b.box(z, -110.5, 87, 21.0, 4.0, 0.6)
    b.col(z, -123.2, 3.75, 87, 4.4, 0.5, 0.6)
    b.col(z, -123.2, 2.95, 87, 4.4, 1.1, 0.6)
    for cx, cz in ((-145, 132), (-100, 132)):
        b.col(z, cx, 0.9065, cz, 4.291, 1.813, 1.708)


def col_z12(b: Builder):
    z = "z12"
    from bv_art_zones_b import GATES
    for gx, gz, w, h, _mat in GATES:
        post = 0.35
        b.box(z, gx - w * 0.5, gz, post, h, post)
        b.box(z, gx + w * 0.5, gz, post, h, post)
        b.col(z, gx, h + post * 0.5, gz, w + post, post, post)
    b.box(z, 10.0, -96.15, 0.15, 2.4, 0.15)
    b.col(z, 10.0, 2.4, -96.0, 2.0, 2.0, 0.12)


def col_z13(b: Builder):
    z = "z13"
    b.box(z, 156, 104, 48.0, 2.6, 2.4)
    b.box(z, 160, 114, 48.0, 5.2, 2.4)
    b.box(z, 156, 126, 48.0, 2.6, 2.4)
    b.box(z, 160, 136, 40.0, 2.6, 2.4)
    b.box(z, 120, 138, 10.0, 1.4, 2.4)
    b.box(z, 120, 140.2, 10.0, 1.0, 2.0)
    b.box(z, 112, 120, 3.0, 1.6, 1.8)
    b.box(z, 182, 132, 12.0, 2.6, 2.6)
    from bv_art_zones_b import Z13_CONTAINERS
    for pos, _cm in Z13_CONTAINERS:
        b.col(z, pos[0], 1.295, pos[2], 6.13, 2.59, 2.44)
    b.col(z, 170.0, 0.835, 120.0, 2.60, 1.67, 5.21)
    b.col(z, 110.0, 1.0, 146.0, 2.32, 2.0, 2.76)
    b.col(z, 180.0, 0.559, 108.0, 1.44, 1.118, 4.85)
    for bx in (120.0, 126.2):
        b.col(z, bx, 0.405, 90.0, 6.0, 0.81, 0.6)


def col_z14(b: Builder):
    z = "z14"
    b.col(z, -60, 15.0, -122, 5.5, 30.0, 5.5)
    b.col(z, -60, 45.0, -122, 3.8, 30.0, 3.8)
    b.box(z, -77.8, -110, 11.6, 7.0, 0.8)
    b.box(z, -77.8, -134, 11.6, 5.0, 0.8)
    b.box(z, -84, -122, 0.8, 6.0, 24.0)
    b.box(z, -44, -112, 10.0, 6.0, 0.8)
    b.box(z, -44, -132, 10.0, 4.0, 0.8)
    b.box(z, -66, -104, 4.0, 1.4, 3.0)


def build_spawns():
    rows = [
        ("sp_free_start", "freestyle", (0.0, 1.6, 96.0), 0.0),
        ("sp_respawn", "respawn", (0.0, 1.8, 88.0), 0.0),
        ("sp_west_yard", "freestyle", (-120.0, 1.8, 96.0), -20.0),
        ("sp_east_silos", "freestyle", (120.0, 1.8, 100.0), 25.0),
        ("sp_north_avenue", "freestyle", (6.0, 1.8, -86.0), 0.0),
    ]
    return [{
        "id": sid,
        "transform": {"position": list(pos), "rotation": yaw_quat(yaw)},
        "kind": kind,
        "drone_class": "5inch_freestyle",
        "clearance_check": True,
    } for sid, kind, pos, yaw in rows]


CAMERAS = [
    ("bv_01_sunset_overview", [120, 70, 180], -27.6, -9.8, 95),
    ("bv_02_club_neon", [26, 4.6, 88], -57.5, 0.7, 90),
    ("bv_03_crane_hero", [205, 22, 10], -25.7, 21.5, 95),
    ("bv_04_crane_dive", [168, 150, -58], -17.2, -65.2, 100),
    ("bv_05_hangar_a_int", [-70, 4.2, -30], 0.0, 6.5, 95),
    ("bv_06_hangar_hatch", [-38, 24, -8], -34.2, -12.1, 95),
    ("bv_07_hangar_b_tunnel", [75, 4.2, -28], 0.0, 5.4, 95),
    ("bv_08_container_maze", [-58, 13, 30], -5.4, -12.0, 100),
    ("bv_09_container_canyon", [-97, 3.2, 6], 90.0, 2.7, 95),
    ("bv_10_silo_pipes", [128, 15, 82], -36.0, 2.1, 95),
    ("bv_11_scaffold_wells", [-150, 32, -58], 0.0, -21.8, 100),
    ("bv_12_gantry_yard", [-150, 27, 82], 0.0, -15.5, 95),
    ("bv_13_watchtower_view", [202, 24, 152], -45.0, -13.8, 100),
    ("bv_14_crane_top_overview", [155, 118, -96], -116.1, -34.4, 105),
    ("bv_15_gate_park", [35, 6, -92], 0.0, -1.1, 95),
    ("bv_16_bunker_entrance", [-118, 4.5, 132], -3.6, -8.0, 90),
]


def camera_pose(pos, yaw, pitch, fov):
    return {"position": [float(v) for v in pos], "yaw_deg": float(yaw),
            "pitch_deg": float(pitch), "fov_h_deg": float(fov),
            "cam_tilt_deg": 0.0}


def build_cameras():
    bookmarks = [{"name": n, "pose": camera_pose(p, y, pi, f)}
                 for n, p, y, pi, f in CAMERAS]
    preview = camera_pose([120, 70, 150], -27.6, -9.8, 95)
    return bookmarks, preview


def build_world():
    return {
        "bounds": {"min": list(BMIN), "max": list(BMAX)},
        "geometry_mode": "grid",
        "grid": {"cell_size_m": 24.0, "pvs_mode": "heightfield",
                 "pvs_eye_height_m": 1.5, "pvs_compress": "rle"},
        "sky": {
            "kind": "gradient",
            "zenith_color": [0.085, 0.095, 0.235],
            "horizon_color": [0.98, 0.43, 0.22],
            "ground_color": [0.15, 0.095, 0.085],
            "sun": {"direction": [-0.619, 0.160, -0.769],
                    "color": [1.0, 0.52, 0.27], "intensity": 2.8,
                    "angular_radius_deg": 1.4, "disc": True},
            "clouds": {"coverage": 0.35, "scale": 1.4, "speed_m_s": 1.5,
                       "height_m": 900.0},
            "stars": False,
        },
        "fog": {"mode": "linear", "start_m": 110.0, "end_m": 400.0,
                "color": [0.47, 0.29, 0.31], "density": 0.0035,
                "height_falloff": 0.15, "ground_z": 0.0},
        "ambient": {"color": [0.15, 0.17, 0.30], "intensity": 1.55},
        "lightmap": {"page_size": 512, "format": "rgb565", "max_pages": 8,
                     "default_luxels_per_meter": 4.0,
                     "overbright_scale": 2.0, "bounce": 1},
        "detail_props": {"enabled": False},
        "wind_volumes": [],
        "out_of_bounds": {"enabled": True, "hard_wall": True,
                          "warning_distance_m": 8.0, "respawn_after_s": 7.0,
                          "respawn_point": "sp_respawn",
                          "warning_message_key": "oob.return_to_bounds"},
    }


def build_ground_static():
    out = []
    for sid, mesh, mat_key in GROUND_MESHES:
        m = material(mat_key)
        out.append({
            "id": sid, "mesh": mesh, "material": m,
            "transform": {"position": [0.0, 0.0, 0.0]},
            "lightmap": {"mode": "bake", "luxels_per_meter": 2.0,
                         "cast_shadow": True, "receive_shadow": True},
            "collision": "none", "flags": [],
        })
    return out


def build_level():
    b = Builder()
    build_boundary(b)
    col_z01(b); col_z02(b); col_z03(b); col_z04(b); col_z05(b)
    col_z06(b); col_z07(b); col_z08(b); col_z09(b); col_z10(b)
    col_z11(b); col_z12(b); col_z13(b); col_z14(b)
    bookmarks, preview = build_cameras()
    geo = bv_art.build_geo()
    static = build_ground_static() + bv_art.world_entries(geo)
    props = bv_art.build_props()
    level = {
        "format_version": "1.1",
        "meta": {
            "id": "bando_v2",
            "name": "Bando V2: North Node",
            "mode": "freestyle",
            "author": "Dev-H/Dev-D content team",
            "license": "CC0-1.0",
            "description": (
                "Abandoned North Node industrial complex converted by the FPV "
                "community for sunset flying: tower and gantry cranes, two "
                "hangars, container maze, silo farm and pipe racks, scaffold "
                "wells, causeway, perimeter towers and masts, parking, gate "
                "park, stack yard and chimney with neon and string lights."
            ),
            "created": "2027-01-01",
            "modified": "2027-01-01",
            # Difficulty 3 (not design's 4): keeps scan order
            # race_ring(2) -> bando(3) -> bando_v2(3, id tie-break).
            "difficulty": 3,
            "tags": ["freestyle", "bando", "industrial", "sunset",
                     "night-lights", "large", "nemotron"],
            "class": "5inch_freestyle",
            "preview_camera": preview,
            "build": {"lightmap_quality": "normal", "bake_bounce": 1,
                      "detail_props": False, "merge_static_props": False},
        },
        "world": build_world(),
        "static_geometry": static,
        "props": props,
        "gates": [],
        "checkpoints": [],
        "spawn_points": build_spawns(),
        "triggers": [],
        "colliders": b.colliders,
        "audio_emitters": [],
        "race": {},
        "editor_hints": {"grid_m": 2.0, "snap_m": 0.25,
                         "camera_bookmarks": bookmarks},
    }
    return level, b, geo


def self_check(b: Builder):
    problems = []
    items = list(b.aabbs.items())
    overlaps = 0
    for i in range(len(items)):
        ida, (la, ha) = items[i]
        for j in range(i + 1, len(items)):
            idb, (lb, hb) = items[j]
            dx = min(ha[0], hb[0]) - max(la[0], lb[0])
            dy = min(ha[1], hb[1]) - max(la[1], lb[1])
            dz = min(ha[2], hb[2]) - max(la[2], lb[2])
            if dx > 0.001 and dy > 0.001 and dz > 0.001:
                overlaps += 1
                if overlaps <= 40:
                    problems.append(
                        f"OVERLAP {ida} <-> {idb} depths="
                        f"({dx:.3f},{dy:.3f},{dz:.3f})")
    for sp in build_spawns():
        p = sp["transform"]["position"]
        for cid, (lo, hi) in b.aabbs.items():
            d2 = 0.0
            for k in range(3):
                if p[k] < lo[k]:
                    d2 += (lo[k] - p[k]) ** 2
                elif p[k] > hi[k]:
                    d2 += (p[k] - hi[k]) ** 2
            if math.sqrt(d2) <= 0.16 + 1e-6:
                problems.append(f"SPAWN {sp['id']} intersects {cid}")
    for cid, (lo, hi) in b.aabbs.items():
        for k in range(3):
            if lo[k] < BMIN[k] - 8 - 1e-6 or hi[k] > BMAX[k] + 8 + 1e-6:
                problems.append(f"BOUNDS {cid} axis{k} "
                                f"{lo[k]:.2f}..{hi[k]:.2f}")

    def hits(lo, hi):
        return [cid for cid, (clo, chi) in b.aabbs.items()
                if all(clo[k] < hi[k] and chi[k] > lo[k] for k in range(3))]

    dive = hits([158, 15, -108], [172, 190, -92])
    if dive:
        problems.append(f"DIVE WELL colliders: {dive}")
    return problems, overlaps, dive


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", default=str(LEVEL_JSON))
    args = ap.parse_args()
    level, b, geo = build_level()
    Path(args.out).write_text(
        json.dumps(level, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8")
    print(f"build_level: wrote {args.out}")
    print(f"  props={len(level['props'])} colliders={len(level['colliders'])} "
          f"static={len(level['static_geometry'])} "
          f"cameras={len(level['editor_hints']['camera_bookmarks'])} "
          f"world_buckets={len(geo.buckets)} "
          f"world_tris={geo.tri_count()}")
    if args.check:
        problems, overlaps, dive = self_check(b)
        print(f"  self-check: overlap_pairs={overlaps} dive_hits={len(dive)}")
        if problems:
            print("  SELF-CHECK PROBLEMS:")
            for p in problems:
                print("   ", p)
            raise SystemExit(1)
        print("  self-check: OK")


if __name__ == "__main__":
    main()
