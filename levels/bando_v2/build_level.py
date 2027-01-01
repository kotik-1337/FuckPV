#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""build_level.py - T-006a deterministic gray blockout generator for bando_v2.

Generates ``levels/bando_v2/level.json`` (schema 1.1) from explicit data tables
(zones, boxes, colliders, spawns, materials, cameras).  Stdlib only.

Blockout strategy (task T-006a; design:
docs/current_research/16_levels_stage5-nemotron-new-levels/bando_v2_design.md):

* One shared unit cube mesh (``gen/blockout_unit.mesh.gen.json``) is referenced
  by every visible block as a **prop** with per-instance position/scale.  The
  compiled SURF record for static_geometry carries no transform and MESD stores
  raw mesh vertices once per ref, so scaled cubes in static_geometry would all
  render as 1 m cubes at the origin; PROP records do carry pos/rot/scale, hence
  structures are props with ``collider.type = "none"``.
* Physics is a separate explicit top-level ``colliders[]`` table of axis-aligned
  boxes (the runtime skips trimesh colliders).  Simple blocks are emitted
  visual+collider together; repetitive frames use one full-height visual column
  plus segmented collider pieces so columns never penetrate floor slabs (the
  shipped bando level uses the same segmentation).  Supports/posts that do not
  need a distinct visual are collider-only.
* The only static_geometry surfaces are four world-space ground quads (tiled so
  each lightmap chart fits a 512 px page at 2 luxels/m), variant ``lightmap``.
* Colliders are authored edge-to-edge (touching faces, no >1 mm penetration) to
  keep validator V-09 at zero errors.  Perimeter walls run y[0,260] because the
  col_ground slab already seals y[-1,0]; ceiling/walls are inset/staggered at
  corners exactly like the shipped bando level.

Run:
    python levels/bando_v2/build_level.py            # (re)write level.json
    python levels/bando_v2/build_level.py --check    # also run local checks
"""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path

HERE = Path(__file__).resolve().parent
LEVEL_JSON = HERE / "level.json"

UNIT_MESH = "mesh://levels/bando_v2/blockout_unit.mtmesh"
GROUND_MESHES = [
    "mesh://levels/bando_v2/ground_nw.mtmesh",
    "mesh://levels/bando_v2/ground_ne.mtmesh",
    "mesh://levels/bando_v2/ground_sw.mtmesh",
    "mesh://levels/bando_v2/ground_se.mtmesh",
]

BMIN = [-210.0, -8.0, -160.0]
BMAX = [210.0, 260.0, 160.0]

# id suffix -> (linear RGB tint, emissive)
PALETTE = {
    "concrete":    ([0.55, 0.56, 0.61], 0.0),
    "concrete_dk": ([0.33, 0.34, 0.40], 0.0),
    "metal":       ([0.43, 0.48, 0.55], 0.0),
    "rust":        ([0.60, 0.31, 0.18], 0.0),
    "teal":        ([0.18, 0.48, 0.51], 0.0),
    "graphite":    ([0.15, 0.17, 0.22], 0.0),
    "sand":        ([0.62, 0.55, 0.42], 0.0),
    "ochre":       ([0.78, 0.60, 0.22], 0.0),
    "neon_cyan":   ([0.20, 0.85, 1.00], 2.2),
    "neon_mag":    ([1.00, 0.22, 0.58], 2.2),
}
# White-ish: the baker already multiplies the tint as bake albedo and the
# lightmap shader multiplies material tint again, so a dark tint is squared.
# A near-white tint keeps the baked sunset lighting readable on the ground.
GROUND_TINT = [0.92, 0.90, 0.95, 1.0]

COLLIDER_MAT = {
    "concrete": {"friction": 0.60, "restitution": 0.10, "surface": "concrete"},
    "metal":    {"friction": 0.42, "restitution": 0.12, "surface": "metal"},
    "wood":     {"friction": 0.55, "restitution": 0.10, "surface": "wood"},
    "dirt":     {"friction": 0.85, "restitution": 0.05, "surface": "dirt"},
}


def yaw_quat(yaw_deg: float) -> list:
    """Design/camera yaw (0 = -Z, positive toward +X) -> Y quaternion.

    Standard quaternion rotation sends (0,0,-1) to (-sin a,0,-cos a) for
    q=[0,sin(a/2),0,cos(a/2)], hence a = -yaw.
    """
    a = math.radians(-yaw_deg) * 0.5
    return [0.0, round(math.sin(a), 7), 0.0, round(math.cos(a), 7)]


class Builder:
    def __init__(self):
        self.props: list = []
        self.colliders: list = []
        self._counter: dict[str, int] = {}
        self.aabbs: dict[str, tuple] = {}

    def _next(self, zone: str) -> int:
        n = self._counter.get(zone, 0) + 1
        self._counter[zone] = n
        return n

    def material(self, mat: str, emissive=None) -> dict:
        rgb, em = PALETTE[mat]
        if emissive is not None:
            em = emissive
        m = {
            "id": f"mat://bv2/{mat}",
            "variant": "vertexlit",
            "tint": [rgb[0], rgb[1], rgb[2], 1.0],
        }
        if em and em > 0:
            m["emissive"] = em
        return m

    def add(self, zone, cx, cy, cz, sx, sy, sz, mat="concrete", *,
            collide=True, visual=True, surface="concrete",
            friction=None, restitution=None, emissive=None):
        """One block; (cx,cy,cz) centre; sizes are full extents."""
        n = self._next(zone)
        if visual:
            self.props.append({
                "id": f"pr_{zone}_{n:03d}",
                "mesh": UNIT_MESH,
                "material": self.material(mat, emissive),
                "transform": {
                    "position": [round(cx, 4), round(cy, 4), round(cz, 4)],
                    "scale": [round(sx, 4), round(sy, 4), round(sz, 4)],
                },
                "static": True,
                "shadow": "none",
                "collider": {"type": "none"},
            })
        if collide:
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

    def box(self, zone, cx, cz, sx, h, sz, mat="concrete", base=0.0, **kw):
        """Ground-standing block with base y=`base`."""
        self.add(zone, cx, base + h * 0.5, cz, sx, h, sz, mat, **kw)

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
            "transform": {"position": [cx, cy, cz]},
            "half_extents": [sx * 0.5, sy * 0.5, sz * 0.5],
            "material": cm, "flags": ["solid"],
        })
        self.aabbs[cid] = (
            [cx - sx * 0.5, cy - sy * 0.5, cz - sz * 0.5],
            [cx + sx * 0.5, cy + sy * 0.5, cz + sz * 0.5])

    def seg_column(self, zone, cx, cz, h, bands, width=0.6, mat="concrete"):
        """Full-height visual column (no collider) + collider segments in the
        vertical gaps between slab bands (bands = sorted [(y0,y1), ...])."""
        self.add(zone, cx, h * 0.5, cz, width, h, width, mat, collide=False)
        cur = 0.0
        for y0, y1 in bands:
            if y0 - cur > 0.05:
                self.col(zone, cx, (cur + y0) * 0.5, cz,
                         width, y0 - cur, width)
            cur = y1
        if h - cur > 0.05:
            self.col(zone, cx, (cur + h) * 0.5, cz, width, h - cur, width)

    def gate(self, zone, cx, cz, width, height, mat="ochre", post=0.35):
        self.box(zone, cx - width * 0.5, cz, post, height, post, mat)
        self.box(zone, cx + width * 0.5, cz, post, height, post, mat)
        self.add(zone, cx, height + post * 0.5, cz,
                 width + post, post, post, mat)


# ---------------------------------------------------------------------------
# Boundary: ground + OOB walls/ceiling (collider only).
# ---------------------------------------------------------------------------
def build_boundary(b: Builder):
    b.col("oob", 0.0, -0.5, 0.0, 420.0, 1.0, 320.0,
          surface="dirt", friction=0.85, restitution=0.05)
    for x in (-209.75, 209.75):  # X walls own full Z
        b.col("oob", x, 130.0, 0.0, 0.5, 260.0, 320.0,
              friction=0.2, restitution=0.1)
    for z in (-159.75, 159.75):  # Z walls inset in X (corner stagger)
        b.col("oob", 0.0, 130.0, z, 419.0, 260.0, 0.5,
              friction=0.2, restitution=0.1)
    b.col("oob", 0.0, 259.75, 0.0, 419.0, 0.5, 319.0,
          friction=0.2, restitution=0.1)


# Z01 Club Yard -------------------------------------------------------------
def z01(b: Builder):
    z = "z01"
    b.box(z, -20, 58, 12.0, 3.2, 3.2, "teal")
    b.add(z, -20, 3.35, 58, 12.6, 0.3, 3.8, "graphite")
    b.add(z, -24, 11.5, 58, 0.25, 16.0, 0.25, "metal")
    b.add(z, -20, 5.2, 59.66, 6.0, 1.6, 0.12, "neon_mag", collide=False)
    b.box(z, -38, 74, 6.0, 2.6, 2.6, "rust")
    b.box(z, 26, 64, 6.1, 2.6, 2.5, "metal")
    b.add(z, 26, 3.9, 64, 6.1, 2.6, 2.5, "teal")
    b.box(z, 8, 104, 12.0, 4.0, 0.4, "concrete_dk")
    b.add(z, 8, 2.2, 103.78, 10.5, 2.6, 0.06, "neon_cyan", collide=False)
    b.box(z, 0, 79, 3.4, 0.5, 3.4, "concrete_dk")
    b.box(z, -8, 70, 2.2, 0.8, 0.9, "graphite")
    b.box(z, 12, 76, 2.2, 0.8, 0.9, "rust")
    b.box(z, -30, 64, 0.8, 1.1, 0.8, "rust")
    for px in (-8, 10):
        b.add(z, px, 3.5, 52, 0.22, 7.0, 0.22, "metal")
    b.add(z, 1, 6.6, 52, 18.4, 0.08, 0.08, "graphite", collide=False)


# Z02 Hangar A --------------------------------------------------------------
def z02(b: Builder):
    z = "z02"
    b.box(z, -91.5, -33, 29.0, 18.0, 0.8, "concrete")
    b.box(z, -48.5, -33, 29.0, 18.0, 0.8, "concrete")
    b.add(z, -70, 14.0, -33, 14.0, 8.0, 0.8, "concrete")
    b.box(z, -90.5, -77, 31.0, 18.0, 0.8, "concrete")
    b.box(z, -49.5, -77, 31.0, 18.0, 0.8, "concrete")
    b.add(z, -70, 13.0, -77, 10.0, 10.0, 0.8, "concrete")
    b.box(z, -106, -55, 0.8, 18.0, 43.2, "concrete")
    b.box(z, -34, -38.7, 0.8, 18.0, 10.6, "concrete")
    b.box(z, -34, -61.3, 0.8, 18.0, 30.6, "concrete")
    b.add(z, -34, 10.2, -45, 0.8, 15.6, 2.0, "concrete")
    b.add(z, -91.5, 18.3, -55, 29.0, 0.6, 44.0, "graphite")
    b.add(z, -48.5, 18.3, -55, 29.0, 0.6, 44.0, "graphite")
    b.add(z, -70, 18.3, -68.5, 14.0, 0.6, 17.0, "graphite")
    b.add(z, -70, 18.3, -41.5, 14.0, 0.6, 17.0, "graphite")
    b.add(z, -70, 13.0, -55, 60.0, 1.2, 1.2, "ochre")
    for cx, cz in ((-95, -38), (-45, -38), (-95, -72), (-45, -72)):
        b.box(z, cx, cz, 0.7, 18.0, 0.7, "concrete_dk")
    b.box(z, -88, -66, 8.0, 3.0, 2.0, "rust")


# Z03 Hangar B --------------------------------------------------------------
def z03(b: Builder):
    z = "z03"
    b.box(z, 58, -32, 22.0, 15.0, 0.8, "teal")
    b.box(z, 92, -32, 22.0, 15.0, 0.8, "teal")
    b.add(z, 75, 12.0, -32, 12.0, 6.0, 0.8, "teal")
    b.box(z, 58, -68, 22.0, 15.0, 0.8, "teal")
    b.box(z, 92, -68, 22.0, 15.0, 0.8, "teal")
    b.add(z, 75, 12.0, -68, 12.0, 6.0, 0.8, "teal")
    b.box(z, 47, -39.95, 0.8, 15.0, 15.1, "concrete")
    b.box(z, 47, -60.05, 0.8, 15.0, 15.1, "concrete")
    b.add(z, 47, 10.0, -50, 0.8, 10.0, 5.0, "concrete")
    b.box(z, 103, -50, 0.8, 15.0, 35.2, "concrete")
    b.add(z, 75, 15.25, -50, 56.0, 0.5, 36.0, "graphite")
    for cx, cz in ((58, -42), (84, -42), (58, -62), (84, -62)):
        b.box(z, cx, cz, 0.7, 15.0, 0.7, "concrete_dk")
    b.add(z, 95, 5.2, -50, 13.0, 0.4, 32.0, "metal")       # mezzanine
    for cx, cz in ((89.5, -62), (100.5, -62), (89.5, -38), (100.5, -38)):
        b.col(z, cx, 2.5, cz, 0.5, 5.0, 0.5, surface="metal")  # supports
    b.box(z, 60, -62, 2.0, 1.6, 1.2, "rust")


# Z04 Tower Crane -----------------------------------------------------------
def z04(b: Builder):
    z = "z04"
    b.add(z, 155, 52.0, -100, 3.4, 104.0, 3.4, "ochre")
    b.box(z, 150.0, -100, 6.6, 1.4, 3.0, "concrete_dk")
    b.box(z, 160.0, -100, 6.6, 1.4, 3.0, "concrete_dk")
    b.box(z, 155, -104.0, 3.0, 1.4, 4.6, "concrete_dk")
    b.box(z, 155, -96.0, 3.0, 1.4, 4.6, "concrete_dk")
    b.add(z, 155, 106.0, -100, 4.0, 4.0, 3.6, "graphite")   # cab y104-108
    b.add(z, 156.4, 106.2, -98.7, 1.6, 1.6, 1.4, "teal", collide=False)
    b.add(z, 155, 110.0, -100, 2.0, 4.0, 2.0, "ochre")      # apex 108-112
    # 5 jib segments x[93,153], first touches cab west face x153.
    for i in range(5):
        b.add(z, 147.0 - i * 12.0, 105.5, -100, 12.0, 2.0, 2.0, "ochre")
    b.add(z, 155.5, 105.5, -100, 5.0, 1.8, 2.2, "ochre", collide=False)
    b.col(z, 157.3, 105.2, -100, 0.6, 2.4, 2.4, surface="metal")
    b.box(z, 138, -86, 7.0, 3.0, 3.2, "teal")
    b.box(z, 172, -84, 2.4, 1.6, 2.4, "rust")
    b.box(z, 140, -118, 6.0, 1.2, 1.6, "metal")


# Z05 Gantry ----------------------------------------------------------------
def z05(b: Builder):
    z = "z05"
    for lx in (-169, -131):
        for lz in (12, 72):
            b.box(z, lx, lz, 1.2, 22.0, 1.2, "rust")
    b.add(z, -150, 23.0, 42, 44.0, 2.0, 2.0, "ochre")      # beam y22-24
    b.add(z, -150, 20.8, 42, 3.0, 1.4, 2.4, "graphite")     # trolley below
    for cx, cz, mat in ((-158, 30, "teal"), (-146, 30, "rust"),
                        (-158, 50, "metal")):
        b.box(z, cx, cz, 6.0, 2.6, 2.4, mat)
    b.box(z, -124, 20, 8.0, 1.2, 2.0, "metal")


# Z06 Containers ------------------------------------------------------------
def z06(b: Builder):
    z = "z06"
    L, H, D = 6.0, 2.6, 2.4
    rows = [
        (-20.0, [-86, -78, -70, -62], 1),
        (-12.0, [-82, -74, -66], 2),
        (3.0,   [-92, -84, -76, -68, -60], 1),              # canyon S wall
        (9.0,   [-92, -84, -76, -68, -60], 1),              # canyon N wall
        (18.0,  [-86, -78, -70], 1),
    ]
    mats = ["rust", "teal", "metal", "graphite", "ochre"]
    k = 0
    for rz, xs, tiers in rows:
        for cx in xs:
            for t in range(tiers):
                b.add(z, cx, H * 0.5 + t * H, rz, L, H, D,
                      mats[(k + t) % len(mats)])
            k += 1
    b.add(z, -60, 5.5, -12, 2.2, 0.3, 12.0, "metal")        # bridge over row
    b.add(z, -70, 5.4, 18, 2.2, 0.3, 10.0, "metal")
    b.add(z, -92, 2.7, 4.3, 2.0, 0.12, 0.12, "neon_cyan", collide=False)
    b.add(z, -60, 2.7, 7.7, 2.0, 0.12, 0.12, "neon_mag", collide=False)


# Z07 Silos / pipes ---------------------------------------------------------
def z07(b: Builder):
    z = "z07"
    for si, (sx, sz, h) in enumerate(((92, 34, 34.0), (106, 30, 38.0),
                                      (120, 34, 32.0), (134, 30, 36.0))):
        b.box(z, sx, sz, 9.0, h, 9.0, "metal")
        if si < 2:  # ring platforms on the two hero silos only
            b.add(z, sx, h * 0.6, sz, 10.4, 0.3, 10.4, "graphite",
                  collide=False)
    for tx in (92, 112, 132):                                # tanks
        b.col(z, tx - 4, 1.0, 80, 0.8, 2.0, 2.4)
        b.col(z, tx + 4, 1.0, 80, 0.8, 2.0, 2.4)
        b.add(z, tx, 3.75, 80, 12.0, 3.5, 3.5, "metal")
    # N-S rack shifted to x=114 to clear the Z09 deck (ends x110).
    for pz in (-26, -18, -10, -2, 6, 14):
        b.col(z, 112.5, 4.0, pz, 0.5, 8.0, 0.5, surface="metal")
        b.col(z, 115.5, 4.0, pz, 0.5, 8.0, 0.5, surface="metal")
    b.add(z, 113.2, 8.8, -5, 0.8, 0.8, 42.0, "rust")
    b.add(z, 114.8, 9.4, -5, 0.8, 0.8, 42.0, "metal")
    for px in (114, 122, 130, 138):                          # E-W rack z20
        b.col(z, px, 4.0, 20, 0.5, 8.0, 0.5, surface="metal")
    b.add(z, 126, 8.8, 20, 26.0, 0.8, 0.8, "rust")
    b.add(z, 111.3, 14.0, 30, 0.8, 12.0, 0.8, "rust")       # riser
    b.box(z, 84, 88, 0.8, 1.1, 0.8, "rust")
    b.box(z, 142, 70, 1.4, 1.2, 1.2, "sand")


# Z08 Scaffold / wells ------------------------------------------------------
def z08(b: Builder):
    z = "z08"
    xs = (-162, -138)
    zs = (-100, -92, -84)
    bands = [(7.2, 7.5), (14.4, 14.7), (21.6, 21.9), (28.5, 28.8)]
    for cx in xs:
        for cz in zs:
            b.seg_column(z, cx, cz, 28.8, bands)
    for y, coll in ((3.6, False), (7.2, True), (14.4, True),
                    (21.6, True), (28.8, True)):
        b.add(z, -158.5, y + 0.15, -92, 13.0, 0.3, 24.0, "concrete_dk",
              collide=coll)
        b.add(z, -141.5, y + 0.15, -92, 13.0, 0.3, 24.0, "concrete_dk",
              collide=coll)
    b.add(z, -133.5, 14.0, -92, 1.4, 28.0, 24.0, "metal", collide=False)
    b.col(z, -133.5, 14.0, -92, 1.6, 28.0, 24.0)


# Z09 Causeway --------------------------------------------------------------
def z09(b: Builder):
    z = "z09"
    for i in range(4):                                       # deck y5.7-6.3
        cx = -82.5 + i * 55.0
        b.add(z, cx, 6.0, 0.0, 55.0, 0.6, 8.0, "concrete")
    for cx in (-100, -40, 40, 100):
        b.box(z, cx, 0, 1.0, 5.7, 1.0, "concrete_dk")
    steps = 4
    run = 24.0
    d = run / steps
    for i in range(steps):                                   # south ramp
        t = (i + 0.5) / steps
        rz = 4 + t * run
        b.box(z, 30, rz, 8.0, max(6.0 * (1 - t), 0.2), d, "concrete")
    for i in range(steps):                                   # north ramp
        t = (i + 0.5) / steps
        rz = -4 - t * 18.0
        b.box(z, -20, rz, 8.0, max(6.0 * (1 - t), 0.2), 18.0 / steps,
              "concrete")


# Z10 Perimeter -------------------------------------------------------------
def z10(b: Builder):
    z = "z10"
    # X fences end at the N/S fence inner faces (z +-147.8) -> corner touch.
    b.box(z, -196, 0, 0.4, 5.0, 295.6, "metal")             # west fence
    b.box(z, 196, 0, 0.4, 5.0, 295.6, "metal")               # east fence
    b.box(z, 0, -148, 392.0, 5.0, 0.4, "metal")              # north fence
    b.box(z, -101.5, 148, 189.0, 5.0, 0.4, "metal")          # south W
    b.box(z, 101.5, 148, 189.0, 5.0, 0.4, "metal")           # south E
    for tx in (-185, 185):                                   # towers
        for tz in (-137, 137):
            # Merged shaft is the tower collider (4-leg look is T-006b art).
            b.add(z, tx, 7.0, tz, 3.6, 14.0, 3.6, "concrete_dk")  # shaft
            b.add(z, tx, 14.3, tz, 4.4, 0.4, 4.4, "sand")         # platform
            b.add(z, tx, 17.5, tz, 4.6, 0.3, 4.6, "graphite")     # roof
    for mx, mz, h in ((-190, 60, 20), (190, 60, 22),
                      (-190, -60, 24), (190, -60, 20)):
        b.add(z, mx, h * 0.5, mz, 0.4, h, 0.4, "metal")
    b.box(z, 11, 145, 3.0, 2.6, 2.6, "teal")
    b.add(z, 0, 1.1, 148, 12.0, 0.25, 0.25, "ochre")


# Z11 Parking ---------------------------------------------------------------
def z11(b: Builder):
    z = "z11"
    b.add(z, -120, 6.3, 110, 78.0, 0.6, 48.0, "concrete")
    for cx, cz in ((-150, 92), (-90, 92), (-150, 124), (-90, 124)):
        b.box(z, cx, cz, 0.7, 6.0, 0.7, "concrete_dk")
    steps = 3
    d = 14.0 / steps
    for i in range(steps):
        t = (i + 0.5) / steps
        b.box(z, -84 - t * 14.0, 120, d, max(6.0 * t, 0.2), 6.0, "concrete")
    # North back wall z=87 with a 4.4 m roller-door opening centred on the
    # sp_west_yard forward ray (x~-123.2 at z=87); lintel above the opening.
    b.box(z, -132.7, 87, 14.6, 4.0, 0.6, "metal")   # x[-140,-125.4]
    b.box(z, -110.5, 87, 21.0, 4.0, 0.6, "metal")   # x[-121,-100]
    b.add(z, -123.2, 3.75, 87, 4.4, 0.5, 0.6, "graphite")
    for cx, cz, mat in ((-145, 132, "rust"), (-100, 132, "teal")):
        b.box(z, cx, cz, 4.2, 1.4, 1.9, mat)


# Z12 Gate Park -------------------------------------------------------------
def z12(b: Builder):
    z = "z12"
    for gx, gz, w, h, mat in (
            (20, -100, 3.2, 3.0, "ochre"),
            (48, -108, 3.6, 4.0, "teal"),
            (30, -118, 4.0, 5.5, "ochre"),
            (60, -126, 3.4, 7.0, "teal"),
            (38, -136, 4.2, 9.0, "ochre")):
        b.gate(z, gx, gz, w, h, mat)
    b.add(z, 82, 6.0, -100, 0.35, 12.0, 0.35, "metal")


# Z13 Stack Yard ------------------------------------------------------------
def z13(b: Builder):
    z = "z13"
    # Merged row stacks (long boxes); double row is one tall block.
    b.box(z, 156, 104, 48.0, 2.6, 2.4, "rust")
    b.box(z, 160, 114, 48.0, 5.2, 2.4, "teal")
    b.box(z, 156, 126, 48.0, 2.6, 2.4, "graphite")
    b.box(z, 160, 136, 40.0, 2.6, 2.4, "rust")
    b.box(z, 120, 138, 10.0, 1.4, 2.4, "metal")
    b.box(z, 120, 140.2, 10.0, 1.0, 2.0, "rust")
    b.box(z, 112, 120, 3.0, 1.6, 1.8, "teal")
    b.box(z, 182, 132, 12.0, 2.6, 2.6, "graphite")


# Z14 Chimney ---------------------------------------------------------------
def z14(b: Builder):
    z = "z14"
    b.add(z, -60, 15.0, -122, 5.5, 30.0, 5.5, "rust")
    b.add(z, -60, 45.0, -122, 3.8, 30.0, 3.8, "rust")
    b.add(z, -56.9, 15.0, -122, 0.3, 30.0, 0.3, "metal")
    # West wall x=-84; end walls start at its inner face x=-83.6 (no corner
    # overlap): centre -77.8, width 11.6.
    b.box(z, -77.8, -110, 11.6, 7.0, 0.8, "concrete_dk")
    b.box(z, -77.8, -134, 11.6, 5.0, 0.8, "concrete_dk")
    b.box(z, -84, -122, 0.8, 6.0, 24.0, "concrete")
    b.box(z, -44, -112, 10.0, 6.0, 0.8, "rust")
    b.box(z, -44, -132, 10.0, 4.0, 0.8, "concrete_dk")
    b.add(z, -40, 4.0, -100, 0.8, 0.8, 40.0, "rust", collide=False)
    b.box(z, -66, -104, 4.0, 1.4, 3.0, "rust")


# Spawns / cameras / world --------------------------------------------------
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
    ("bv_13_watchtower_view", [186, 17, 138], -44.5, -2.6, 100),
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
        "ambient": {"color": [0.15, 0.17, 0.30], "intensity": 1.15},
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
    tiles = [("sg_ground_nw", GROUND_MESHES[0]),
             ("sg_ground_ne", GROUND_MESHES[1]),
             ("sg_ground_sw", GROUND_MESHES[2]),
             ("sg_ground_se", GROUND_MESHES[3])]
    return [{
        "id": sid, "mesh": mesh,
        "material": {"id": "mat://bv2/ground", "variant": "lightmap",
                    "tint": GROUND_TINT},
        "transform": {"position": [0.0, 0.0, 0.0]},
        "lightmap": {"mode": "bake", "luxels_per_meter": 2.0,
                     "cast_shadow": True, "receive_shadow": True},
        "collision": "none", "flags": [],
    } for sid, mesh in tiles]


def build_level():
    b = Builder()
    build_boundary(b)
    z01(b); z02(b); z03(b); z04(b); z05(b); z06(b); z07(b)
    z08(b); z09(b); z10(b); z11(b); z12(b); z13(b); z14(b)
    bookmarks, preview = build_cameras()
    level = {
        "format_version": "1.1",
        "meta": {
            "id": "bando_v2",
            "name": "Bando V2: North Node",
            "mode": "freestyle",
            "author": "Dev-H/Dev-D content team",
            "license": "CC0-1.0",
            "description": (
                "Gray blockout of the North Node industrial complex for FPV "
                "freestyle: tower and gantry cranes, two hangars, container "
                "maze, silo farm and pipe rack, scaffold wells, causeways, "
                "perimeter towers, parking, gate park, stack yard and chimney. "
                "Layout/colliders/spawns only; final art and lighting in T-006b."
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
        "static_geometry": build_ground_static(),
        "props": b.props,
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
    return level, b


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
    level, b = build_level()
    Path(args.out).write_text(
        json.dumps(level, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8")
    print(f"build_level: wrote {args.out}")
    print(f"  props={len(b.props)} colliders={len(b.colliders)} "
          f"static={len(level['static_geometry'])} "
          f"cameras={len(level['editor_hints']['camera_bookmarks'])}")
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
