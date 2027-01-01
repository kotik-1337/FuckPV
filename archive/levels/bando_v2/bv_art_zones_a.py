# SPDX-License-Identifier: MIT
"""bv_art_zones_a.py - T-006b world geometry for zones Z01..Z07."""
from __future__ import annotations

import math

from bv_art_base import (GeoBuilder, merge_cc0, merge_container)

Z01 = "z01"
Z02 = "z02"
Z03 = "z03"
Z04 = "z04"
Z05 = "z05"
Z06 = "z06"
Z07 = "z07"


def z01(g: GeoBuilder):
    z = Z01
    # Club container with roof terrace and neon sign frame.
    g.box(z, "corr_teal", -20, 1.6, 58, 12.0, 3.2, 3.2)
    g.box(z, "roof_bitumen", -20, 3.35, 58, 12.6, 0.3, 3.8)
    for x in (-26.0, -23.0, -20.0, -17.0, -14.0):
        g.box(z, "flat_steel", x, 4.0, 59.3, 0.08, 1.0, 0.08)
    g.box(z, "flat_steel", -20, 4.5, 59.3, 12.2, 0.08, 0.08)
    for x in (-22.5, -17.5):
        g.box(z, "flat_steel", x, 3.9, 59.7, 0.12, 1.2, 0.12)
    g.box(z, "flat_steel", -22, 1.2, 59.62, 1.2, 2.2, 0.06)
    # Graffiti wall.
    g.box(z, "concrete_wall_b", 8, 2.0, 104, 12.0, 4.0, 0.4)
    # Fire circle: tyres ring around the fire barrel.
    for i in range(4):
        ang = math.radians(45 + i * 90)
        merge_cc0(g, z, "ph_old_tyre",
                  (1.25 * math.cos(ang), 0.0, 79.0 + 1.25 * math.sin(ang)),
                  yaw=45 + i * 90, scale=(1.25, 1.25, 1.25),
                  mat_map={"old_tyre": "flat_rubber"})
    # Storage + stacked containers.
    merge_container(g, z, (-38, 0, 74), color_mat="container_rust", fit=True)
    merge_container(g, z, (26, 0, 64), color_mat="container_teal", fit=True)
    merge_container(g, z, (26, 2.6, 64), color_mat="container_graphite", fit=True)


def z02(g: GeoBuilder):
    z = Z02
    # Hangar A shell (72 x 44 x 18, south gate 14x10, north gate 10x8,
    # east side door 2x2.4, roof hatch 14x10).
    g.box(z, "concrete_wall", -91.5, 9.0, -33, 29.0, 18.0, 0.8)
    g.box(z, "concrete_wall", -48.5, 9.0, -33, 29.0, 18.0, 0.8)
    g.box(z, "concrete_wall", -70, 14.0, -33, 14.0, 8.0, 0.8)
    g.box(z, "concrete_wall", -90.5, 9.0, -77, 31.0, 18.0, 0.8)
    g.box(z, "concrete_wall", -49.5, 9.0, -77, 31.0, 18.0, 0.8)
    g.box(z, "concrete_wall", -70, 13.0, -77, 10.0, 10.0, 0.8)
    g.box(z, "concrete_wall", -106, 9.0, -55, 0.8, 18.0, 43.2)
    g.box(z, "concrete_wall", -34, 9.0, -38.7, 0.8, 18.0, 10.6)
    g.box(z, "concrete_wall", -34, 9.0, -61.3, 0.8, 18.0, 30.6)
    g.box(z, "concrete_wall", -34, 10.2, -45, 0.8, 15.6, 2.0)
    g.box(z, "roof_bitumen", -91.5, 18.3, -55, 29.0, 0.6, 44.0)
    g.box(z, "roof_bitumen", -48.5, 18.3, -55, 29.0, 0.6, 44.0)
    g.box(z, "roof_bitumen", -70, 18.3, -68.5, 14.0, 0.6, 17.0)
    g.box(z, "roof_bitumen", -70, 18.3, -41.5, 14.0, 0.6, 17.0)
    # Interior floor and columns.
    g.quad_face(z, "concrete_floor", -70, 0.04, -55, 71.2, 43.2, "+y")
    for cx, cz in ((-95, -38), (-45, -38), (-95, -72), (-45, -72)):
        g.box(z, "concrete_wall", cx, 9.0, cz, 0.7, 18.0, 0.7)
    # Roof trusses and purlins.
    for tz in (-40, -48, -56, -64, -72):
        g.box(z, "flat_steel", -70, 17.4, tz, 71.2, 0.25, 0.25)
    for tx in (-88, -52):
        g.box(z, "flat_steel", tx, 17.7, -55, 0.25, 0.25, 43.2)
    # Cold strip lights under the trusses.
    for i, sx in enumerate((-92, -80, -68, -56, -44)):
        g.box(z, "em_cold", sx, 16.9, -46 if i % 2 == 0 else -62,
              2.0, 0.12, 0.16)
    # Hanging industrial lamps (CC0, merged copies).
    lamp_map = {"hanging_industrial_lamp": "flat_steel",
                "hanging_industrial_lamp_glass": "em_warm"}
    for lx, lz in ((-92, -42), (-70, -44), (-48, -42), (-86, -66)):
        merge_cc0(g, z, "ph_hanging_lamp", (lx, 16.2, lz),
                  mat_map=lamp_map)
    # Shelf rack with crates/barrels inside the existing collider box.
    for px in (-91.5, -84.5):
        for pz in (-66.8, -65.2):
            g.box(z, "flat_steel", px, 1.5, pz, 0.12, 3.0, 0.12)
    for sy in (1.15, 2.15, 2.95):
        g.box(z, "wood_old", -88, sy, -66, 7.4, 0.08, 1.7)
    crate_map = {"wooden_crate_01": "wood_old"}
    for cx, cz in ((-90.4, -66.3), (-86.8, -66.4)):
        merge_cc0(g, z, "ph_wooden_crate", (cx, 0, cz), yaw=12 * (cx % 3),
                  scale=(1.4, 1.4, 1.4), mat_map=crate_map)


def z03(g: GeoBuilder):
    z = Z03
    g.box(z, "corr_teal", 58, 7.5, -32, 22.0, 15.0, 0.8)
    g.box(z, "corr_teal", 92, 7.5, -32, 22.0, 15.0, 0.8)
    g.box(z, "corr_teal", 75, 12.0, -32, 12.0, 6.0, 0.8)
    g.box(z, "corr_teal", 58, 7.5, -68, 22.0, 15.0, 0.8)
    g.box(z, "corr_teal", 92, 7.5, -68, 22.0, 15.0, 0.8)
    g.box(z, "corr_teal", 75, 12.0, -68, 12.0, 6.0, 0.8)
    g.box(z, "concrete_wall_c", 47, 7.5, -39.95, 0.8, 15.0, 15.1)
    g.box(z, "concrete_wall_c", 47, 7.5, -60.05, 0.8, 15.0, 15.1)
    g.box(z, "concrete_wall_c", 47, 10.0, -50, 0.8, 10.0, 5.0)
    g.box(z, "concrete_wall_c", 103, 7.5, -50, 0.8, 15.0, 35.2)
    g.box(z, "roof_bitumen", 75, 15.25, -50, 56.0, 0.5, 36.0)
    g.quad_face(z, "concrete_floor", 75, 0.04, -50, 55.2, 35.2, "+y")
    for cx, cz in ((58, -42), (84, -42), (58, -62), (84, -62)):
        g.box(z, "concrete_wall_c", cx, 7.5, cz, 0.7, 15.0, 0.7)
    # Mezzanine at y5.2 and its supports.
    g.box(z, "metal_plate", 95, 5.2, -50, 13.0, 0.4, 32.0)
    for cx, cz in ((89.5, -62), (100.5, -62), (89.5, -38), (100.5, -38)):
        g.box(z, "flat_steel", cx, 2.5, cz, 0.5, 5.0, 0.5)
    # Ducts under the roof.
    g.box(z, "metal_plate", 75, 13.6, -40, 40.0, 0.8, 0.8)
    g.box(z, "metal_plate", 75, 14.1, -60, 40.0, 0.8, 0.8)
    # Tool cabinet matching the existing collider box.
    g.box(z, "metal_plate", 60, 0.8, -62, 2.0, 1.6, 1.2)
    # Hanging lamps and wall lamps.
    lamp_map = {"hanging_industrial_lamp": "flat_steel",
                "hanging_industrial_lamp_glass": "em_warm"}
    for lx, lz in ((62, -44), (75, -44), (88, -44)):
        merge_cc0(g, z, "ph_hanging_lamp", (lx, 12.0, lz),
                  mat_map=lamp_map)
    wall_map = {"industrial_wall_lamp": "flat_steel",
                "industrial_wall_lamp_glass": "em_warm"}
    for wx, wz, wy in ((47.7, -42, 6.4), (47.7, -58, 6.4)):
        merge_cc0(g, z, "ph_wall_lamp", (wx, wy, wz),
                  yaw=90, mat_map=wall_map)


def z04(g: GeoBuilder):
    z = Z04
    # Crane base slab under the concrete weights.
    g.box(z, "flat_concrete", 155, 0.10, -100, 10.2, 0.20, 10.2)
    # Block stack inside the existing 2.4x1.6x2.4 collider at (172,-84).
    g.box(z, "concrete_block", 172, 0.27, -84, 2.2, 0.54, 2.2)
    g.box(z, "concrete_block", 172, 0.81, -84, 2.0, 0.54, 2.0)
    g.box(z, "hazard", 172, 1.35, -84, 1.8, 0.50, 1.8)


def z05(g: GeoBuilder):
    z = Z05
    # Ground rails along Z under the gantry legs.
    for rx in (-170.0, -130.0):
        g.box(z, "flat_steel", rx, 0.08, 40.0, 0.16, 0.16, 64.0)
    merge_container(g, z, (-158, 0, 30), color_mat="container_rust", fit=True)
    merge_container(g, z, (-146, 0, 30), color_mat="container_teal", fit=True)
    merge_container(g, z, (-158, 0, 50), color_mat="container_graphite", fit=True)
    merge_cc0(g, z, "g3d_beam_stack", (-124, 0, 20), yaw=0,
              scale=(1.5, 1.4, 1.6),
              mat_map={"steel-beam-stack_body_pbr": "flat_steel"})


def z06(g: GeoBuilder):
    z = Z06
    L, H, D = 6.0, 2.6, 2.4
    rows = [
        (-20.0, [-86, -78, -70, -62], 1),
        (-12.0, [-82, -74, -66], 2),
        (3.0, [-92, -84, -76, -68, -60], 1),
        (9.0, [-92, -84, -76, -68, -60], 1),
        (18.0, [-86, -78, -70], 1),
    ]
    colors = ["container_rust", "container_teal", "container_bordeaux",
              "container_graphite", "container_ochre"]
    model_slots = {0, 1, 2, 3, 10}
    slot = 0
    k = 0
    for rz, xs, tiers in rows:
        for cx in xs:
            for t in range(tiers):
                cm = colors[(k + t) % len(colors)]
                if slot in model_slots:
                    merge_container(g, z, (cx, t * H, rz), color_mat=cm,
                                    fit=True)
                else:
                    g.box(z, cm, cx, H * 0.5 + t * H, rz, L, H, D, tile=6.0)
                slot += 1
            k += 1
    # Two pedestrian bridges above the rows.
    g.box(z, "metal_grate", -60, 5.5, -12, 2.2, 0.3, 12.0)
    g.box(z, "metal_grate", -70, 5.4, 18, 2.2, 0.3, 10.0)
    # Neon edge strips.
    g.box(z, "em_neon_cyan", -92, 2.75, 4.3, 2.0, 0.14, 0.14)
    g.box(z, "em_neon_magenta", -60, 2.75, 7.7, 2.0, 0.14, 0.14)
    g.box(z, "em_neon_magenta", -76, 2.75, 9.1, 2.0, 0.12, 0.12)
    g.box(z, "em_neon_cyan", -84, 2.75, 2.9, 2.0, 0.12, 0.12)
    g.box(z, "em_neon_cyan", -60, 5.68, -17.9, 2.2, 0.10, 0.10)
    g.box(z, "em_neon_magenta", -70, 5.58, 23.0, 2.2, 0.10, 0.10)


def z07(g: GeoBuilder):
    z = Z07
    silos = ((92, 34, 34.0), (106, 30, 38.0),
             (120, 34, 32.0), (134, 30, 36.0))
    for si, (sx, sz, h) in enumerate(silos):
        g.cyl(z, "metal_plate", sx, sz, 0.0, h, 4.3, 4.3, sides=16,
              caps=True, tile=3.0)
        g.cyl(z, "corr_rust", sx, sz, h, h + 1.4, 4.3, 1.2, sides=16,
              caps=True, tile=3.0)
        if si < 2:
            g.cyl(z, "metal_grate", sx, sz, h * 0.6, h * 0.6 + 0.25,
                  5.2, 5.2, sides=16, caps=True, tile=2.0)
    for tx in (92, 112, 132):
        g.cyl_x(z, "metal_plate", tx, 3.75, 80, 12.0, 1.75, sides=12,
                caps=True, tile=3.0)
    # Pipe racks: N-S and E-W with visible supports.
    for pz in (-26, -18, -10, -2, 6, 14):
        g.box(z, "concrete_block", 112.5, 4.0, pz, 0.5, 8.0, 0.5)
        g.box(z, "concrete_block", 115.5, 4.0, pz, 0.5, 8.0, 0.5)
    for px in (114, 122, 130, 138):
        g.box(z, "concrete_block", px, 4.0, 20, 0.5, 8.0, 0.5)
    g.cyl_z(z, "corr_rust", 113.2, 8.8, -5.0, 42.0, 0.40, sides=8,
            caps=True, tile=2.0)
    g.cyl_z(z, "metal_plate", 114.8, 9.4, -5.0, 42.0, 0.40, sides=8,
            caps=True, tile=2.0)
    g.cyl_x(z, "corr_rust", 126.0, 8.8, 20.0, 26.0, 0.40, sides=8,
            caps=True, tile=2.0)
    g.cyl(z, "corr_rust", 111.3, 30.0, 8.0, 20.0, 0.40, 0.40, sides=8,
          caps=True, tile=2.0)
    merge_cc0(g, z, "ph_barrel", (84, 0, 88), scale=(1.2, 1.2, 1.2),
              mat_map={"barrel_01": "corr_rust_b"})
    merge_cc0(g, z, "g3d_barrel_stack", (142, 0, 70),
              scale=(1.1, 0.58, 1.0),
              mat_map={"barrel-stack_body_pbr": "corr_rust_b"})
    pipe_map = {"modular_industrial_pipes_01_group01": "corr_rust",
                "modular_industrial_pipes_01_group02": "flat_steel"}
    merge_cc0(g, z, "ph_industrial_pipes", (99, 0, 36), yaw=15,
              mat_map=pipe_map)
