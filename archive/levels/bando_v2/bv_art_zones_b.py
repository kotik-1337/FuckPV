# SPDX-License-Identifier: MIT
"""bv_art_zones_b.py - T-006b world geometry for zones Z08..Z14 and FX."""
from __future__ import annotations

import math

from bv_art_base import (GeoBuilder, merge_cc0, merge_container, yaw_rot)

Z07 = "z07"
Z08 = "z08"
Z09 = "z09"
Z10 = "z10"
Z11 = "z11"
Z12 = "z12"
Z13 = "z13"
Z14 = "z14"

TOWERS = (((-185.0, 0.0, -137.0), 126.5),
          ((185.0, 0.0, -137.0), -126.5),
          ((-185.0, 0.0, 137.0), 53.5),
          ((185.0, 0.0, 137.0), -53.5))

MASTS = (((-185.0, 0.0, 60.0), 0.0),
         ((185.0, 0.0, 60.0), 90.0),
         ((-185.0, 0.0, -60.0), 180.0),
         ((185.0, 0.0, -60.0), 270.0),
         ((40.0, 0.0, 130.0), 45.0),
         ((82.0, 0.0, -100.0), 20.0))

GATES = ((20.0, -100.0, 3.2, 3.0, "em_gate_amber"),
         (48.0, -108.0, 3.6, 4.0, "em_gate_cyan"),
         (30.0, -118.0, 4.0, 5.5, "em_gate_amber"),
         (60.0, -126.0, 3.4, 7.0, "em_gate_cyan"),
         (38.0, -136.0, 4.2, 9.0, "em_gate_amber"),
         (12.0, -126.0, 2.8, 6.5, "em_gate_cyan"),
         (68.0, -114.0, 3.8, 8.0, "em_gate_amber"))

Z13_CONTAINERS = (((120.0, 0.0, 102.0), "container_rust"),
                  ((116.0, 0.0, 116.0), "container_teal"),
                  ((124.0, 0.0, 128.0), "container_green"),
                  ((176.0, 0.0, 146.0), "container_bordeaux"))

FLUORESCENT = ((-140.0, 5.88, 100.0), (-120.0, 5.88, 100.0),
               (-100.0, 5.88, 100.0), (-130.0, 5.88, 120.0))


def _xf(local, pos, yaw):
    x, y, z = local
    rx, rz = yaw_rot(x, z, yaw)
    return (pos[0] + rx, pos[1] + y, pos[2] + rz)


def z08(g: GeoBuilder):
    z = Z08
    xs = (-162.0, -138.0)
    zs = (-100.0, -92.0, -84.0)
    for cx in xs:
        for cz in zs:
            g.box(z, "concrete_block", cx, 14.4, cz, 0.6, 28.8, 0.6)
    for y in (3.6, 7.2, 14.4, 21.6, 28.8):
        g.box(z, "concrete_floor", -158.5, y + 0.15, -92, 13.0, 0.3, 24.0)
        g.box(z, "concrete_floor", -141.5, y + 0.15, -92, 13.0, 0.3, 24.0)
    g.box(z, "corr_rust", -133.5, 14.0, -92, 1.4, 28.0, 24.0)
    # One scaffolding module in front of the metal wall (collider added in
    # build_level.py). Source CC0 model, merged as world geometry.
    merge_cc0(g, z, "g3d_scaffolding", (-130.0, 0.0, -98.0), yaw=90,
              scale=(1.2, 1.2, 1.2),
              mat_map={"scaffolding_body_pbr": "flat_steel_light"})
    merge_cc0(g, z, "g3d_concrete_pipes", (-172.0, 0.0, -88.0), yaw=0,
              scale=(1.2, 1.2, 1.2),
              mat_map={"concrete-pipe_body_pbr": "concrete_block"})
    for rx, ry, rz, sx, sy, sz in (
            (-150.0, 0.35, -80.0, 1.6, 0.7, 1.2),
            (-146.0, 0.25, -82.0, 1.0, 0.5, 0.9),
            (-154.0, 0.2, -102.0, 1.3, 0.4, 0.8)):
        g.box(z, "concrete_block", rx, ry, rz, sx, sy, sz)
    for cx, cz in ((-162.0, -100.0), (-138.0, -84.0)):
        g.box(z, "em_red", cx, 27.4, cz, 0.24, 0.30, 0.24)


def z09(g: GeoBuilder):
    z = Z09
    for i in range(4):
        g.box(z, "concrete_floor", -82.5 + i * 55.0, 6.0, 0.0, 55.0, 0.6, 8.0)
    for cx in (-100.0, -40.0, 40.0, 100.0):
        g.box(z, "concrete_floor", cx, 2.85, 0.0, 1.0, 5.7, 1.0)
    # Railings along both deck edges (visual only).
    for rz in (-4.0, 4.0):
        g.box(z, "flat_steel", 0.0, 7.32, rz, 220.0, 0.08, 0.08)
        for px in range(-100, 101, 20):
            g.box(z, "flat_steel", float(px), 6.8, rz, 0.08, 1.0, 0.08)
    steps = 4
    run = 24.0
    d = run / steps
    for i in range(steps):
        t = (i + 0.5) / steps
        rz = 4 + t * run
        g.box(z, "concrete_floor", 30.0, max(6.0 * (1 - t), 0.2) * 0.5, rz,
              8.0, max(6.0 * (1 - t), 0.2), d)
    for i in range(steps):
        t = (i + 0.5) / steps
        rz = -4 - t * 18.0
        g.box(z, "concrete_floor", -20.0, max(6.0 * (1 - t), 0.2) * 0.5, rz,
              8.0, max(6.0 * (1 - t), 0.2), 18.0 / steps)
    for lx in (-70.0, -20.0, 30.0, 80.0):
        g.box(z, "em_warm", lx, 7.38, 4.0, 0.30, 0.10, 0.10)
        g.box(z, "em_warm", lx, 7.38, -4.0, 0.30, 0.10, 0.10)


def z10(g: GeoBuilder):
    z = Z10
    g.box(z, "corr_rust_b", -196, 2.5, 0.0, 0.4, 5.0, 295.6)
    g.box(z, "corr_rust_b", 196, 2.5, 0.0, 0.4, 5.0, 295.6)
    g.box(z, "corr_rust_b", 0.0, 2.5, -148, 392.0, 5.0, 0.4)
    g.box(z, "corr_rust_b", -101.5, 2.5, 148, 189.0, 5.0, 0.4)
    g.box(z, "corr_rust_b", 101.5, 2.5, 148, 189.0, 5.0, 0.4)
    for rx in (-196.0, 196.0):
        g.box(z, "flat_steel", rx, 5.08, 0.0, 0.14, 0.10, 295.6)
    for rz in (-148.0, 148.0):
        g.box(z, "flat_steel", 0.0, 5.08, rz, 392.0, 0.10, 0.14)
    # Posts along the perimeter fence.
    for pz in range(-144, 145, 16):
        g.box(z, "flat_steel", -196.0, 2.6, float(pz), 0.14, 5.2, 0.14)
        g.box(z, "flat_steel", 196.0, 2.6, float(pz), 0.14, 5.2, 0.14)
    for px in range(-192, 193, 16):
        if abs(px) < 8:
            continue
        g.box(z, "flat_steel", float(px), 2.6, -148.0, 0.14, 5.2, 0.14)
        g.box(z, "flat_steel", float(px), 2.6, 148.0, 0.14, 5.2, 0.14)
    # Security booth and barrier.
    g.box(z, "corr_teal", 11, 1.3, 145, 3.0, 2.6, 2.6)
    g.box(z, "corr_teal", 11, 2.72, 145, 3.4, 0.24, 3.0)
    g.box(z, "em_warm", 11.6, 1.7, 143.66, 0.8, 0.55, 0.06)
    g.box(z, "corr_teal", 10.2, 1.1, 143.67, 0.8, 2.2, 0.05)
    g.box(z, "corr_rust_b", 0.0, 1.1, 148.0, 12.0, 0.25, 0.25)
    # Watchtowers (custom model, 4 merged copies).
    tower_map = {"mat_tower_steel": "flat_tower", "mat_wood_old": "flat_tower",
                 "mat_booth": "flat_tower", "mat_cab_glass": "flat_glass",
                 "mat_warm_lamp": "em_warm", "mat_red_beacon": "em_red"}
    for pos, yaw in TOWERS:
        merge_model_custom(g, z, "bv_watchtower", pos, yaw, tower_map)
    # Light masts (custom model, 6 merged copies).
    mast_map = {"mat_steel_dark": "flat_steel", "mat_concrete": "flat_steel",
                "mat_warm_lamp": "em_warm"}
    for pos, yaw in MASTS:
        merge_model_custom(g, z, "bv_light_mast", pos, yaw, mast_map)


def merge_model_custom(g, mesh, asset_id, pos, yaw, mat_map):
    from bv_art_base import merge_custom
    merge_custom(g, mesh, asset_id, pos, yaw=yaw, mat_map=mat_map)


def z11(g: GeoBuilder):
    z = Z11
    g.box(z, "concrete_wall", -120, 6.3, 110, 78.0, 0.6, 48.0)
    for cx, cz in ((-150, 92), (-90, 92), (-150, 124), (-90, 124)):
        g.box(z, "concrete_wall", cx, 3.0, cz, 0.7, 6.0, 0.7)
    steps = 3
    d = 14.0 / steps
    for i in range(steps):
        t = (i + 0.5) / steps
        h = max(6.0 * t, 0.2)
        g.box(z, "concrete_floor", -84 - t * 14.0, h * 0.5, 120.0,
              d, h, 6.0)
    g.box(z, "concrete_wall", -132.7, 2.0, 87.0, 14.6, 4.0, 0.6)
    g.box(z, "concrete_wall", -110.5, 2.0, 87.0, 21.0, 4.0, 0.6)
    g.box(z, "concrete_wall", -123.2, 3.75, 87.0, 4.4, 0.5, 0.6)
    for cx, cz, cm in ((-145.0, 132.0, "container_rust"),
                       (-100.0, 132.0, "container_teal")):
        merge_container(g, z, (cx, 0.0, cz), color_mat=cm,
                        sx=6.13 * 0.7, sy=2.59 * 0.7, sz=2.44 * 0.7)
    # Ceiling strip fixtures under the roof slab (emissive glass).
    for fx, fy, fz in FLUORESCENT:
        g.box(z, "em_cold", fx, fy, fz, 1.4, 0.06, 0.9)


def z12(g: GeoBuilder):
    z = Z12
    for gx, gz, w, h, mat in GATES:
        post = 0.35
        g.box(z, mat, gx - w * 0.5, h * 0.5, gz, post, h, post)
        g.box(z, mat, gx + w * 0.5, h * 0.5, gz, post, h, post)
        g.box(z, mat, gx, h + post * 0.5, gz, w + post, post, post)
    # Freestanding zone sign plate.
    g.box(z, "flat_steel", 10.0, 1.2, -96.15, 0.15, 2.4, 0.15)
    g.box(z, "flat_steel", 10.0, 2.4, -96.0, 2.0, 2.0, 0.12)


def z13(g: GeoBuilder):
    z = Z13
    rows = ((156.0, 1.3, 104.0, 48.0, 2.6, 2.4, "container_rust"),
            (160.0, 2.6, 114.0, 48.0, 5.2, 2.4, "container_teal"),
            (156.0, 1.3, 126.0, 48.0, 2.6, 2.4, "container_graphite"),
            (160.0,1.3, 136.0, 40.0, 2.6, 2.4, "container_rust"),
            (120.0, 0.7, 138.0, 10.0, 1.4, 2.4, "container_graphite"),
            (120.0, 0.5, 140.2, 10.0, 1.0, 2.0, "container_rust"),
            (112.0, 0.8, 120.0, 3.0, 1.6, 1.8, "container_teal"),
            (182.0, 1.3, 132.0, 12.0, 2.6, 2.6, "container_graphite"))
    for cx, cy, cz, sx, sy, sz, cm in rows:
        g.box(z, cm, cx, cy, cz, sx, sy, sz, tile=6.0)
    for pos, cm in Z13_CONTAINERS:
        merge_container(g, z, pos, color_mat=cm)
    merge_cc0(g, z, "g3d_rusty_car", (170.0, 0.0, 120.0), yaw=0,
              mat_map={"rusty-car-overgrown_body_pbr": "flat_rust"})
    merge_cc0(g, z, "g3d_concrete_pipes", (110.0, 0.0, 146.0), yaw=0,
              mat_map={"concrete-pipe_body_pbr": "concrete_block"})
    merge_cc0(g, z, "g3d_beam_stack", (180.0, 0.0, 108.0), yaw=90,
              scale=(1.2, 1.2, 1.2),
              mat_map={"steel-beam-stack_body_pbr": "flat_steel"})
    for bx in (120.0, 126.2):
        merge_cc0(g, z, "g3d_concrete_barrier", (bx, 0.0, 90.0), yaw=0,
                  mat_map={"concrete-barrier_body_pbr": "concrete_block"})
    for i, (tx, tz) in enumerate(((114.0, 132.0), (115.0, 133.0),
                                  (113.2, 134.0))):
        merge_cc0(g, z, "ph_old_tyre", (tx, 0.0, tz),
                  yaw=20 * i, scale=(1.4, 1.4, 1.4),
                  mat_map={"old_tyre": "flat_rubber"})
    cone_map = {"cone_orange": "flat_rust", "cone_inside": "flat_rubber",
                "reflective_band": "flat_steel", "rubber_base": "flat_rubber"}
    for cx, cz in ((130.0, 120.0), (133.0, 121.5), (127.5, 122.0)):
        merge_cc0(g, z, "g3d_traffic_cone", (cx, 0.0, cz), yaw=0,
                  mat_map=cone_map)


def z14(g: GeoBuilder):
    z = Z14
    g.cyl(z, "brick_old", -60, -122, 0.0, 60.0, 2.75, 1.9, sides=16,
          caps=True, tile=3.0)
    for by in (20.0, 40.0):
        g.cyl(z, "concrete_block", -60, -122, by, by + 0.4, 2.95, 2.95,
              sides=16, caps=True, tile=2.0)
    g.box(z, "brick_old_b", -77.8, 3.5, -110.0, 11.6, 7.0, 0.8)
    g.box(z, "brick_old_b", -77.8, 2.5, -134.0, 11.6, 5.0, 0.8)
    g.box(z, "brick_old_b", -84.0, 3.0, -122.0, 0.8, 6.0, 24.0)
    g.box(z, "brick_old_b", -44.0, 3.0, -112.0, 10.0, 6.0, 0.8)
    g.box(z, "brick_old_b", -44.0, 2.0, -132.0, 10.0, 4.0, 0.8)
    g.box(z, "brick_old_b", -66.0, 0.7, -104.0, 4.0, 1.4, 3.0)
    g.cyl_z(z, "corr_rust", -40.0, 4.0, -100.0, 40.0, 0.40, sides=8,
            caps=True, tile=2.0)
    g.box(z, "flat_steel", -57.05, 30.0, -122.0, 0.18, 60.0, 0.18)
    g.box(z, "flat_steel", -57.0, 31.1, -122.0, 0.08, 1.0, 1.4)
    g.box(z, "em_red", -57.35, 30.2, -122.0, 0.22, 0.26, 0.22)
    g.box(z, "em_red", -57.6, 50.2, -122.0, 0.22, 0.26, 0.22)
    for bx, by, bz, sx, sy, sz in (
            (-50.0, 0.35, -108.0, 1.8, 0.7, 1.2),
            (-70.0, 0.25, -100.0, 1.2, 0.5, 1.0),
            (-74.0, 0.30, -130.0, 1.5, 0.6, 1.1)):
        g.box(z, "brick_old_b", bx, by, bz, sx, sy, sz)


def fx(g: GeoBuilder):
    """All additive glow halos and alpha-tested decals."""
    # --- extra Z07 work lamps on the pipe rack ---------------------------
    for pz in (-18.0, 2.0, 14.0):
        g.box(Z07, "em_warm", 112.5, 7.75, pz, 0.16, 0.16, 0.30)
        g.halo("glow_warm", 112.5, 7.6, pz, 1.6, 1.6)
    g.box(Z07, "em_warm", 126.0, 8.35, 20.0, 0.30, 0.16, 0.16)
    g.halo("glow_warm", 126.0, 8.2, 20.0, 1.6, 1.6)

    # --- warm halos ------------------------------------------------------
    g.halo("glow_warm", -22.0, 2.4, 60.25, 1.7, 1.7)
    for lx, lz in ((-92, -42), (-70, -44), (-48, -42), (-86, -66)):
        g.halo("glow_warm", lx, 16.05, lz, 2.2, 2.2)
    for lx, lz in ((62, -44), (75, -44), (88, -44)):
        g.halo("glow_warm", lx, 11.85, lz, 2.0, 2.0)
    for wx, wz, yy in ((48.0, -42.0, 6.3), (48.0, -58.0, 6.3)):
        g.halo("glow_warm", wx, yy, wz, 1.5, 1.5)
    for lx in (-70.0, -20.0, 30.0, 80.0):
        g.halo("glow_warm", lx, 7.35, 4.0, 1.6, 1.6)
        g.halo("glow_warm", lx, 7.35, -4.0, 1.6, 1.6)
    for pos, _yaw in MASTS:
        g.halo("glow_warm", pos[0], 20.0, pos[2], 3.2, 3.2)
    for pos, yaw in TOWERS:
        lens = _xf((-1.724, 14.46, 1.724), pos, yaw)
        g.halo("glow_warm", lens[0], lens[1], lens[2], 1.9, 1.9)
        bcn = _xf((0.0, 16.72, 0.35), pos, yaw)
        g.halo("glow_red", bcn[0], bcn[1], bcn[2], 1.2, 1.2)
    # --- cold halos ------------------------------------------------------
    for i, sx in enumerate((-92, -80, -68, -56, -44)):
        g.halo("glow_cold", sx, 16.7, -46 if i % 2 == 0 else -62, 2.4, 2.4)
    for fx_, fy_, fz_ in FLUORESCENT:
        g.halo("glow_cold", fx_, 5.7, fz_, 1.7, 1.7)
    # --- red / amber / neon halos ---------------------------------------
    for cx, cz in ((-162.0, -100.0), (-138.0, -84.0)):
        g.halo("glow_red", cx, 27.4, cz, 1.4, 1.4)
    g.halo("glow_red", -57.25, 30.2, -122.0, 1.4, 1.4)
    g.halo("glow_red", -57.5, 50.2, -122.0, 1.4, 1.4)
    g.halo("glow_warm", 0.0, 0.75, 79.0, 2.2, 2.2)
    g.halo("glow_warm", 30.0, 5.6, -118.0, 2.0, 2.0)
    for gx, gz, w, h, mat in GATES:
        hm = "glow_cyan" if mat == "em_gate_cyan" else "glow_warm"
        g.halo(hm, gx, h + 0.35, gz, 2.2, 1.6)
    g.halo("glow_magenta", -20.0, 5.2, 60.1, 6.8, 2.9)
    g.halo("glow_cyan", 75.0, 11.0, -31.3, 4.4, 1.9)
    g.halo("glow_warm", -22.0, 2.95, 59.85, 1.9, 1.0)
    for hx, hy, hz in ((-92, 2.75, 4.3), (-84, 2.75, 2.9),
                       (-60, 5.68, -17.9)):
        g.halo("glow_cyan", hx, hy, hz, 2.4, 1.6)
    for hx, hy, hz in ((-60, 2.75, 7.7), (-76, 2.75, 9.1),
                       (-70, 5.58, 23.0)):
        g.halo("glow_magenta", hx, hy, hz, 2.4, 1.6)

    # --- alpha-tested decals (graffiti 2x4, zone signs 4x4) --------------
    d = g.decal
    # graffiti cells: 0 big9, 1 NO NODE, 2 skull, 3 gear, 4 RUST, 5 chevrons,
    # 6 X marker, 7 crown.
    d("decal_graffiti", -19.2, 1.55, 59.63, 2.4, 1.2, "+z", 0, 2, 4)
    d("decal_graffiti", 8.0, 2.1, 104.21, 3.0, 1.5, "+z", 1, 2, 4)
    d("decal_graffiti", 5.0, 1.8, 103.79, 3.0, 1.5, "-z", 4, 2, 4)
    d("decal_graffiti", 25.5, 1.5, 65.21, 2.4, 1.2, "+z", 2, 2, 4)
    d("decal_graffiti", -82.93, 1.3, -20.0, 2.0, 1.0, "+x", 3, 2, 4)
    d("decal_graffiti", -80.0, 1.6, -109.58, 2.6, 1.3, "+z", 5, 2, 4)
    d("decal_graffiti", 102.58, 2.0, -55.0, 2.4, 1.2, "-x", 6, 2, 4)
    d("decal_graffiti", 150.0, 1.5, 105.22, 2.6, 1.3, "+z", 7, 2, 4)
    # zone signs cells: 0 CLUB, 1 HGR A, 2 HGR B, 3 CRANE, 4 GANTRY, 5 MAZE,
    # 6 SILO, 7 SCAF, 8 WAY, 9 FENCE, 10 BUNK, 11 GATES, 12 JUNK, 13 STACK.
    d("decal_zone", -24.5, 2.75, 59.63, 1.1, 1.1, "+z", 0, 4, 4)
    d("decal_zone", -70.0, 12.4, -32.58, 2.2, 2.2, "+z", 1, 4, 4)
    d("decal_zone", 75.0, 10.8, -31.58, 2.0, 2.0, "+z", 2, 4, 4)
    d("decal_zone", 138.0, 1.8, -84.33, 1.4, 1.4, "+z", 3, 4, 4)
    d("decal_zone", -146.0, 1.8, 31.23, 1.8, 1.8, "+z", 4, 4, 4)
    d("decal_zone", -95.02, 1.9, 3.0, 1.8, 1.8, "-x", 5, 4, 4)
    d("decal_zone", 115.78, 3.0, 14.5, 1.4, 1.4, "+x", 6, 4, 4)
    d("decal_zone", -132.78, 3.2, -95.0, 2.0, 2.0, "+x", 7, 4, 4)
    d("decal_zone", -40.0, 5.6, 4.03, 1.8, 1.8, "+z", 8, 4, 4)
    d("decal_zone", -40.0, 3.0, 147.78, 1.6, 1.6, "-z", 9, 4, 4)
    d("decal_zone", -135.0, 2.2, 87.32, 1.6, 1.6, "+z", 10, 4, 4)
    d("decal_zone", 10.0, 2.4, -95.93, 1.8, 1.8, "+z", 11, 4, 4)
    d("decal_zone", 165.0, 1.8, 137.22, 1.8, 1.8, "+z", 12, 4, 4)
    d("decal_zone", -77.0, 2.4, -133.58, 1.8, 1.8, "+z", 13, 4, 4)

    # --- ground route arrows (rotated quads facing +y) --------------------
    def arrow(mat, x, z, size, yaw):
        hw = size * 0.5
        local = ((-hw, hw, 0.0, 1.0), (hw, hw, 1.0, 1.0),
                 (hw, -hw, 1.0, 0.0), (-hw, -hw, 0.0, 0.0))
        pts = []
        uvs = []
        for lx, lz, u, v in local:
            rx, rz = yaw_rot(lx, lz, yaw)
            pts.append((x + rx, 0.05, z + rz))
            uvs.append((u, v))
        g.quad("fx_decal", mat, pts, uvs)

    for x, z, yw in ((0.0, 92.0, 0.0), (0.0, 72.0, 0.0),
                     (-60.0, 36.0, 0.0), (75.0, -22.0, 0.0),
                     (6.0, -80.0, 0.0)):
        arrow("decal_arrow", x, z, 2.4, yw)
    arrow("decal_arrow", -120.0, 92.0, 2.4, -20.0)
    arrow("decal_arrow", 120.0, 94.0, 2.4, 25.0)
    for x, z, yw in ((-70.0, -26.0, 0.0), (-70.0, -44.0, 0.0),
                     (92.0, -50.0, 90.0), (35.0, -108.0, 0.0),
                     (155.0, 96.0, 0.0), (-118.0, 100.0, 0.0)):
        arrow("decal_arrow_mag", x, z, 2.4, yw)
