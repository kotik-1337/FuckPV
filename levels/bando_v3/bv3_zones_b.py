# SPDX-License-Identifier: MIT
"""bv3_zones_b.py - bando_v3 zones Z08..Z13, perimeter towers and steppe clutter."""
from __future__ import annotations

import math

from bv3_art_base import GeoBuilder
from bv3_layout import Scene, street_lamp, heat_main_x, heat_main_z, \
    scatter_weeds, h01
from bv3_zones import (sign_at, puddle, crack_decal, ground_decal)


# --------------------------------------------------------------------------
# Z08 - ruins and rubble
# --------------------------------------------------------------------------

def build_z08(sc: Scene):
    g = sc.g
    sc.merge_model("z08", "bv3_ruins", (150.0, 0.0, 105.0), yaw=0.0,
                   skip_groups=("signs_white", "signs_yellow",
                                "sign_panels"),
                   surface="brick", prefix="ruins")
    # T-021: atlas plates on the ruin walls (model sign meshes/blank panels
    # skipped - keeps the 100k triangle budget and removes empty dark plates)
    sign_at(sc, 24, 157.5, 2.6, 115.28, 2.4, 1.2, "+z")
    sign_at(sc, 23, 143.0, 2.6, 115.28, 2.4, 1.2, "+z")
    sign_at(sc, 15, 134.72, 2.5, 104.0, 2.4, 1.2, "-x")
    sign_at(sc, 8, 158.0, 2.4, 94.72, 2.2, 1.1, "-z")
    # T-019: floating plate at (168.4, 118.0) removed (no building there).
    # debris field
    for i, (x, z, yw) in enumerate((
            (128.0, 98.0, 10.0), (132.0, 116.0, -20.0),
            (154.0, 128.0, 70.0))):
        sc.merge_model("z08", "bv3_slab_stack", (x, 0.0, z), yaw=yw,
                       surface="concrete", prefix="slab_%d" % i)
    for i, (x, z, yw) in enumerate(((136.0, 122.0, 15.0),
                                    (162.0, 90.0, 55.0))):
        sc.merge_model("z08", "bv3_slate_pile", (x, 0.0, z), yaw=yw,
                       surface="concrete", prefix="slate_%d" % i)
    for i, (x, z, yw) in enumerate(((156.0, 121.0, 25.0),
                                    (134.0, 107.0, 110.0))):
        sc.merge_model("z08", "bv3_brick_pile", (x, 0.0, z), yaw=yw,
                       surface="brick", prefix="brick_%d" % i)
    for i, (x, z, yw) in enumerate(((122.0, 112.0, 40.0),
                                    (176.5, 100.0, -15.0))):
        sc.merge_model("z08", "bv3_scrap_metal", (x, 0.0, z), yaw=yw,
                       surface="metal", prefix="scrap_%d" % i)
    for i, (x, z, yw) in enumerate(((165.0, 129.0, 65.0),)):
        sc.merge_model("z08", "bv3_concrete_rings", (x, 0.0, z), yaw=yw,
                       surface="concrete", prefix="rings_%d" % i)
    for i, (x, z, yw) in enumerate(((172.5, 86.0, 200.0),)):
        sc.merge_model("z08", "bv3_trash_pile", (x, 0.0, z), yaw=yw,
                       surface="dirt", prefix="trash_%d" % i)
    for i, (x, z, yw) in enumerate(((131.0, 106.0, 30.0),)):
        sc.merge_model("z08", "bv3_log", (x, 0.0, z), yaw=yw,
                       surface="wood", prefix="log_%d" % i)
    sc.cc0_prop("z08_car", "g3d_rusty_car", (161.0, 0.0, 118.0), yaw=15.0,
                surface="metal")
    sc.cc0_prop("z08_dumpster", "g3d_dumpster", (125.5, 0.0, 99.0),
                yaw=20.0, surface="metal")
    sc.cc0_prop("z08_pipes", "g3d_concrete_pipes", (176.0, 0.0, 124.0),
                yaw=35.0, mat_override="mat_concrete_barrier", surface="concrete")
    sc.cc0_prop("z08_tyre_a", "ph_old_tyre", (138.0, 0.0, 88.0), yaw=90.0)
    sc.cc0_prop("z08_tyre_b", "ph_old_tyre", (137.5, 0.0, 88.4), yaw=80.0)
    sc.cc0_prop("z08_pallet", "g3d_pallet", (144.0, 0.0, 122.0), yaw=10.0)
    sc.cc0_prop("z08_crate", "ph_wooden_crate", (122.5, 0.0, 116.5),
                yaw=45.0, scale=2.2)
    sc.cc0_prop("z08_barrel", "ph_barrel", (169.0, 0.0, 130.0), yaw=0.0)
    # light mast
    sc.custom_prop("z08_mast", "bv_light_mast", (177.0, 0.0, 138.0),
                   yaw=180.0, surface="metal", prio=3)
    g.halo("mat_glow_warm", 177.0, 20.3, 138.0, 3.0, 3.0)
    puddle(sc, 152.0, 123.0, 3.2, 2.2)
    crack_decal(sc, 141.0, 96.0, 3.0, 2.1)
    g.cyl("z08", "mat_concrete_dark", 126.0, 96.0, 0.0, 0.9, 0.6, 0.6,
          sides=10, caps=True)
    g.box("z08", "mat_concrete", 174.0, 0.22, 76.0, 1.6, 0.44, 0.9)
    g.box("z08", "mat_concrete", 174.1, 0.66, 76.1, 1.2, 0.44, 0.7)
    # T-023: PO-2 concrete fence remnants along the western approach
    for i, pz in enumerate((84.0, 86.5, 89.0, 91.5)):
        sc.merge_model("z08", "bv3_po2_section", (127.0, 0.0, pz),
                       yaw=90.0, surface="concrete", prefix="po2_%d" % i)
    # T-023: two concrete road slabs thrown on the debris field
    g.box("z08", "mat_concrete", 120.0, 0.085, 89.0, 3.0, 0.17, 1.75,
          tile=2.0)
    g.box("z08", "mat_concrete", 122.6, 0.085, 91.4, 3.0, 0.17, 1.75,
          tile=2.0)
    scatter_weeds(sc, [(106.0, 56.0, 192.0, 152.0)], 48, 801,
                  exclude=[(133.0, 93.0, 167.0, 117.0),
                           (112.0, 18.0, 172.0, 51.0),
                           (100.0, -2.0, 205.0, 10.0),
                           (160.0, -120.0, 168.0, 2.0)])


# --------------------------------------------------------------------------
# Z09 - fuel depot and rail siding
# --------------------------------------------------------------------------

def build_z09(sc: Scene):
    g = sc.g
    # 4 horizontal RGS tanks (2 rows x 2) via PROP (6 parts each)
    for i, (tx, tz) in enumerate(((140.0, -85.0), (152.0, -85.0),
                                  (140.0, -60.0), (152.0, -60.0))):
        sc.custom_prop("tank_%d" % i, "bv3_tank_rgs", (tx, 0.0, tz),
                       yaw=90.0,
                       skip_groups=("signs_yellow", "sign_panels"),
                       surface="metal", prio=2)
    sc.merge_model("z09", "bv3_rail_tank", (176.0, 0.0, -60.0), yaw=90.0,
                   surface="metal", prefix="railtank")
    sc.merge_model("z09", "bv3_gms", (182.0, 0.0, -36.0), yaw=0.0,
                   surface="brick", prefix="gms")
    sc.merge_model("z09", "bv3_guard_booth", (202.0, 0.0, -34.0), yaw=0.0,
                   surface="wood", prefix="guard")
    # rail track (rails + sleepers) along z at x=176
    for sx in (-0.72, 0.72):
        g.box("z09", "mat_metal_dark", 176.0 + sx, 0.49, -60.0,
              0.12, 0.14, 96.0, tile=2.0)
    for i in range(33):
        sz = -108.0 + i * 3.0
        g.box("z09", "mat_wood_dark", 176.0, 0.08, sz, 2.0, 0.12, 0.26)
    # bund wall around the tank pad (x[132,158] z[-92,-52], 0.8 m high)
    bund = [(-0.15, 0.42, -14.85), (145.0, 0.42, -92.15),
            (-0.15, 0.42, -72.15), (145.0, 0.42, -51.85)]
    g.box("z09", "mat_concrete", 132.0, 0.42, -72.0, 0.30, 0.84, 40.0)
    g.box("z09", "mat_concrete", 145.0, 0.42, -92.0, 26.0, 0.84, 0.30)
    g.box("z09", "mat_concrete", 145.0, 0.42, -52.0, 26.0, 0.84, 0.30)
    g.box("z09", "mat_concrete", 158.0, 0.42, -82.0, 0.30, 0.84, 20.0)
    sc.collider("z09_bund_w", 132.0, 0.42, -72.0, 0.15, 0.42, 20.0,
                surface="concrete", prio=3)
    sc.collider("z09_bund_n", 145.0, 0.42, -92.0, 13.0, 0.42, 0.15,
                surface="concrete", prio=3)
    sc.collider("z09_bund_s", 145.0, 0.42, -52.0, 13.0, 0.42, 0.15,
                surface="concrete", prio=3)
    sc.collider("z09_bund_e", 158.0, 0.42, -82.0, 0.15, 0.42, 10.0,
                surface="concrete", prio=3)
    # T-019: gms / rail tank / guard booth signs come from the models (wall
    # attached, no duplicates); removed the floating plates at x=196
    # («СКЛАД ГОРЮЧЕГО») and x=186 z=-51.95 («ГСМ»), and the backwards
    # guard-booth plate embedded in its wall (was mirrored, D-02).
    # T-021: guard booth signs are attached model meshes (no atlas overlay).
    # east perimeter fence inner face x=209.97
    sign_at(sc, 12, 209.905, 3.2, -28.0, 2.4, 1.2, "-x")          # РЕЖИМНЫЙ ОБЪЕКТ
    # props
    for i, (bx, bz, yw) in enumerate(((186.0, -31.0, 0.0),
                                      (187.0, -31.5, 30.0),
                                      (190.5, -30.6, 60.0))):
        sc.cc0_prop("z09_barrel_%d" % i, "ph_barrel", (bx, 0.0, bz),
                    yaw=yw, surface="metal")
    sc.cc0_prop("z09_bstack", "g3d_barrel_stack", (187.0, 0.0, -28.5),
                yaw=15.0, surface="metal")
    sc.cc0_prop("z09_barrier_a", "g3d_concrete_barrier",
                (172.0, 0.0, -36.0), yaw=90.0,
                mat_override="mat_concrete_barrier", surface="concrete")
    sc.cc0_prop("z09_barrier_b", "g3d_concrete_barrier",
                (172.0, 0.0, -44.0), yaw=90.0,
                mat_override="mat_concrete_barrier", surface="concrete")
    sc.cc0_prop("z09_tyre_a", "ph_old_tyre", (180.0, 0.0, -46.0), yaw=90.0)
    sc.cc0_prop("z09_tyre_b", "ph_old_tyre", (180.4, 0.0, -45.6), yaw=80.0)
    sc.cc0_prop("z09_crate", "ph_wooden_crate", (188.0, 0.0, -57.0),
                yaw=25.0, scale=2.2)
    sc.cc0_prop("z09_pipes", "g3d_concrete_pipes", (196.0, 0.0, -72.0),
                yaw=10.0, mat_override="mat_concrete_barrier", surface="concrete")
    # second light mast on the east side of the fuel yard
    sc.custom_prop("z09_mast", "bv_light_mast", (198.0, 0.0, -84.0),
                   yaw=0.0, surface="metal", prio=3)
    g.halo("mat_glow_warm", 198.0, 20.3, -84.0, 3.0, 3.0)
    # T-023: two-wing railway semaphore at the siding throat, KTPN-250 by the
    # fuel yard, PO-2 fence remnants behind the guard booth, GMS lamp halo
    sc.merge_model("z09", "bv3_semaphore", (173.2, 0.0, -18.0), yaw=0.0,
                   surface="metal", prefix="semaphore")
    sc.merge_model("z09", "bv3_ktp", (197.0, 0.0, -24.0), yaw=0.0,
                   surface="concrete", prefix="ktp")
    sign_at(sc, 10, 197.0, 1.65, -22.915, 1.30, 0.65, "+z")
    for i, pz in enumerate((-42.0, -44.5, -47.0)):
        sc.merge_model("z09", "bv3_po2_section", (205.0, 0.0, pz),
                       yaw=90.0, surface="concrete", prefix="po2_%d" % i)
    g.halo("mat_glow_cold", 183.0, 2.80, -35.72, 1.1, 1.1)
    street_lamp(sc, 170.0, -30.0, yaw=180.0, prefix="lp_z09a")
    street_lamp(sc, 170.0, -92.0, yaw=180.0, prefix="lp_z09b")
    puddle(sc, 165.0, -50.0, 3.0, 2.1, y=0.09)
    puddle(sc, 150.0, -73.0, 3.4, 2.2, y=0.09)
    crack_decal(sc, 165.0, -80.0, 3.0, 2.1, y=0.09)
    g.box("z09", "mat_concrete", 192.0, 0.22, -64.0, 1.4, 0.44, 0.9)
    g.box("z09", "mat_concrete", 192.1, 0.66, -64.1, 1.0, 0.44, 0.7)
    scatter_weeds(sc, [(122.0, -118.0, 208.0, -22.0)], 34, 901,
                  exclude=[(130.0, -93.0, 160.0, -50.0),
                           (160.0, -120.0, 168.0, 2.0),
                           (171.0, -110.0, 181.0, -10.0),
                           (178.0, -40.0, 207.0, -30.0),
                           (158.0, -16.0, 205.0, -2.0)])


# --------------------------------------------------------------------------
# Z10 - warehouse yard, containers, shed, loading dock
# --------------------------------------------------------------------------

def build_z10(sc: Scene):
    g = sc.g
    sc.merge_model("z10", "bv3_shed", (140.0, 0.0, 44.0), yaw=0.0,
                   surface="metal", prefix="shed")
    sc.merge_model("z10", "bv3_unloading", (108.0, 0.0, 18.0), yaw=90.0,
                   surface="concrete", prefix="unload")
    sc.merge_model("z10", "g3d_trailer", (170.0, 0.0, 20.0), yaw=12.0,
                   kind="cc0",
                   mat_map={"truck-trailer_body_pbr": "mat_corr_teal_faded",
                            "truck-trailer_paint_bau_gelb_x": "flat_yellow",
                            "truck-trailer_paint_bau_gelb_x_001": "flat_yellow",
                            "truck-trailer_paint_bau_gelb_x_002": "flat_yellow",
                            "truck-trailer_paint_bau_gelb_x_003": "flat_yellow",
                            "truck-trailer_paint_bau_gelb_x_004": "flat_yellow",
                            "truck-trailer_paint_bau_gelb_x_005": "flat_yellow",
                            "truck-trailer_tire_x": "mat_rubber",
                            "truck-trailer_tire_x_001": "mat_rubber",
                            "truck-trailer_tire_x_002": "mat_rubber",
                            "truck-trailer_tire_x_003": "mat_rubber",
                            "truck-trailer_tire_x_004": "mat_rubber",
                            "truck-trailer_tire_x_005": "mat_rubber",
                            "truck-trailer_trim_white_x": "mat_plain_white",
                            "truck-trailer_trim_white_x_001": "mat_plain_white",
                            "truck-trailer_trim_white_x_002": "mat_plain_white",
                            "truck-trailer_trim_white_x_003": "mat_plain_white",
                            "truck-trailer_trim_white_x_004": "mat_plain_white",
                            "truck-trailer_trim_white_x_005": "mat_plain_white"},
                   colliders=False)
    sc.collider("z10_trailer", 170.0, 2.0, 20.0, 1.5, 2.0, 7.0,
                surface="metal", prio=2)
    # containers (8 PORCs, muted colours, one stack of two)
    cont_pos = [
        ("c0", 132.0, 0.0, 20.0, 90.0, "container_graphite"),
        ("c1", 132.0, 0.0, 30.0, 90.0, "container_rust"),
        ("c2", 132.0, 0.0, 40.0, 90.0, "container_ochre"),
        ("c3", 166.0, 0.0, 32.0, 0.0, "container_rust"),
        ("c4", 166.0, 2.60, 32.0, 0.0, "container_graphite"),
        ("c5", 160.0, 0.0, 36.0, 90.0, "container_green"),
        ("c6", 164.0, 0.0, 20.0, 0.0, "container_teal"),
        ("c7", 136.0, 0.0, 36.0, 0.0, "container_ochre"),
    ]
    for (tag, cx, cy, cz, yw, mk) in cont_pos:
        sc.cc0_prop("z10_%s" % tag, "g3d_container_20ft", (cx, cy, cz),
                    yaw=yw, mat_override=mk, surface="metal", prio=2)
    # T-019: signs come from the rebuilt shed / unloading models (attached
    # to the east wall / canopy fascia / back upstand); the old floating
    # decals at x=150.45, z=18 (above the canopy edge) and inside the
    # container at z=30.22 are removed (no duplicates).
    # props
    sc.cc0_prop("z10_pipes", "g3d_concrete_pipes", (154.0, 0.0, 14.0),
                yaw=0.0, mat_override="mat_concrete_barrier", surface="concrete")
    sc.cc0_prop("z10_bstack", "g3d_beam_stack", (126.0, 0.0, 46.0),
                yaw=0.0, surface="metal")
    sc.cc0_prop("z10_pallet_a", "g3d_pallet", (126.0, 0.0, 28.0), yaw=5.0)
    sc.cc0_prop("z10_pallet_b", "g3d_pallet", (126.0, 0.15, 28.0), yaw=2.0)
    sc.cc0_prop("z10_crate_a", "ph_wooden_crate", (127.0, 0.0, 29.0),
                yaw=15.0, scale=2.2)
    sc.cc0_prop("z10_barrel_a", "ph_barrel", (130.8, 0.0, 25.0), yaw=0.0)
    sc.cc0_prop("z10_dumpster", "g3d_dumpster", (124.0, 0.0, 42.0),
                yaw=10.0, surface="metal")
    sc.cc0_prop("z10_barrier_a", "g3d_concrete_barrier",
                (120.0, 0.0, 10.5), yaw=0.0,
                mat_override="mat_concrete_barrier", surface="concrete")
    # hanging lamps inside the shed (3 lamps, 2 parts each)
    for i, (lx, lz) in enumerate(((136.0, 43.0), (140.0, 43.0),
                                  (144.0, 43.0))):
        sc.cc0_prop("z10_lamp_%d" % i, "ph_hanging_lamp",
                    (lx, 3.55, lz), yaw=0.0, colliders=False)
        g.halo("mat_glow_cold", lx, 3.52, lz, 1.0, 1.0)
    street_lamp(sc, 118.0, 14.0, yaw=180.0, prefix="lp_z10a")
    street_lamp(sc, 166.0, 52.0, yaw=0.0, prefix="lp_z10b")
    # T-023: ShR cabinet by the shed east wall + two stacked road slabs
    sc.merge_model("z10", "bv3_shr_cabinet", (151.8, 0.0, 45.0), yaw=0.0,
                   surface="metal", prefix="shr")
    sign_at(sc, 10, 151.8, 1.10, 45.242, 0.50, 0.25, "+z")
    g.box("z10", "mat_concrete", 121.0, 0.085, 36.0, 3.0, 0.17, 1.75,
          tile=2.0)
    g.box("z10", "mat_concrete", 124.6, 0.085, 34.0, 3.0, 0.17, 1.75,
          tile=2.0)
    puddle(sc, 142.0, 28.0, 3.4, 2.2, y=0.09)
    puddle(sc, 160.0, 40.0, 3.0, 2.1, y=0.09)
    crack_decal(sc, 134.0, 18.0, 3.0, 2.1, y=0.09)
    scatter_weeds(sc, [(106.0, 16.0, 188.0, 54.0)], 24, 1001,
                  exclude=[(112.0, 16.0, 172.0, 50.0),
                           (102.0, 8.0, 116.0, 30.0)])


# --------------------------------------------------------------------------
# Z11 - wasteland, alley, pipe/heat mains, power line, TP, bus stop
# --------------------------------------------------------------------------

def build_z11(sc: Scene):
    g = sc.g
    sc.merge_model("z11", "bv3_tp", (30.0, 0.0, 85.0), yaw=0.0,
                   surface="brick", prefix="tp")
    sc.merge_model("z11", "bv3_bus_stop", (12.0, 0.0, 115.0), yaw=90.0,
                   surface="metal", prefix="busstop")
    # T-023: glass-block end screens of the bus stop shelter
    sc.merge_model("z11", "bv3_glass_block_section", (12.0, 0.15, 112.82),
                   yaw=0.0, surface="glass", prefix="gb_a")
    sc.merge_model("z11", "bv3_glass_block_section", (12.0, 0.15, 117.18),
                   yaw=0.0, surface="glass", prefix="gb_b")
    # T-023: cold halo of the TP ceiling lamp (model box at y 4.04)
    g.halo("mat_glow_cold", 30.0, 4.00, 85.55, 1.2, 1.1)
    # T-023: KTPN-250 next to the substation + brick heat distribution chamber
    sc.merge_model("z11", "bv3_ktp", (22.0, 0.0, 89.0), yaw=0.0,
                   surface="concrete", prefix="ktp")
    sign_at(sc, 10, 22.0, 1.65, 90.085, 1.30, 0.65, "+z")
    sc.merge_model("z11", "bv3_heat_node", (-34.0, 0.0, -30.8), yaw=0.0,
                   surface="brick", prefix="heatnode")
    sign_at(sc, 27, -35.755, 1.55, -30.8, 1.60, 0.80, "-x")  # ПАР — ОПАСНО
    # T-023: concrete SV 95-2 line poles + 2-wire 0.4 kV span along z=42
    for i, px in enumerate((-92.0, -72.0, -52.0, -32.0)):
        sc.merge_model("z11", "bv3_lv_pole", (px, 0.0, 42.0), yaw=0.0,
                       surface="concrete", prefix="lvpole_%d" % i)
    for i, sx in enumerate((-82.0, -62.0, -42.0)):
        g.box("z11", "mat_metal_dark", sx, 8.93, 42.65, 20.0, 0.045, 0.045,
              tile=2.0)
        g.box("z11", "mat_metal_dark", sx, 8.93, 41.35, 20.0, 0.045, 0.045,
              tile=2.0)
    g.box("z11", "mat_concrete", 12.0, 0.085, 138.0, 3.0, 0.17, 1.75,
          tile=2.0)
    g.box("z11", "mat_concrete", 16.0, 0.085, 136.5, 3.0, 0.17, 1.75,
          tile=2.0)
    # T-019: the TP and bus-stop models carry their own front-facing mesh
    # signs (one per facade); removed the duplicate TP atlas decals and the
    # backwards «ОСТАНОВКА» plate on the bus-stop rear wall (was mirrored
    # from outside, D-01).
    # brick remnant wall along z=100
    g.box("z11", "mat_brick", -38.0, 1.1, 100.0, 10.0, 2.2, 0.4)
    g.box("z11", "mat_brick", -22.0, 0.95, 100.0, 6.0, 1.9, 0.4)
    g.box("z11", "mat_brick", -29.8, 0.5, 100.0, 1.2, 1.0, 0.4)
    sc.collider("z11_wall_a", -38.0, 1.1, 100.0, 5.0, 1.1, 0.2,
                surface="concrete", prio=3)
    sc.collider("z11_wall_b", -22.0, 0.95, 100.0, 3.0, 0.95, 0.2,
                surface="concrete", prio=3)
    sc.collider("z11_wall_c", -29.8, 0.5, 100.0, 0.6, 0.5, 0.2,
                surface="concrete", prio=3)
    sign_at(sc, 23, -38.0, 1.25, 100.22, 2.2, 1.1, "+z")
    sign_at(sc, 11, -22.0, 1.25, 100.22, 1.6, 0.8, "+z")          # МЕДПУНКТ
    # heat main L-shape
    heat_main_x(sc, -100.0, -70.0, -28.0, "heat_a")
    heat_main_x(sc, -70.0, -40.0, -28.0, "heat_b")
    heat_main_x(sc, -40.0, -20.0, -28.0, "heat_c")
    heat_main_z(sc, -25.0, 5.0, -104.0, "heat_d")
    # power line (3 poles + 2 wire spans) along z=70 (merged into art)
    for i, px in enumerate((-40.0, 20.0, 80.0)):
        sc.merge_model("z11", "bv3_power_pole", (px, 0.0, 70.0),
                       yaw=90.0, surface="metal", prio=4,
                       prefix="pole_%d" % i)
    for i, wx in enumerate((-10.0, 50.0)):
        sc.merge_model("z11", "bv3_power_wire", (wx, 0.0, 70.0),
                       yaw=0.0, colliders=False, prefix="wire_%d" % i)
    # parking lines on the SE asphalt pad
    for i in range(14):
        lx = 36.0 + i * 3.6
        g.quad_face("z11", "mat_paint_white", lx, 0.055, 110.0,
                    0.14, 5.4, "+y", tile=2.0)
        g.quad_face("z11", "mat_paint_white", lx, 0.055, 126.0,
                    0.14, 5.4, "+y", tile=2.0)
    # debris
    sc.merge_model("z11", "bv3_slab_stack", (74.0, 0.0, 104.0), yaw=20.0,
                   surface="concrete", prefix="slab")
    sc.merge_model("z11", "bv3_trash_pile", (22.0, 0.0, 132.0), yaw=70.0,
                   surface="dirt", prefix="trash_a")
    sc.merge_model("z11", "bv3_scrap_metal", (-64.0, 0.0, 58.0), yaw=60.0,
                   surface="metal", prefix="scrap")
    # props
    sc.cc0_prop("z11_car", "g3d_rusty_car", (-84.0, 0.0, 44.0), yaw=-20.0,
                surface="metal")
    # T-020 review: this CC0 concrete barrier sat diagonally on the road next
    # to the entrance puddle and, with pale mat_concrete, read as a bright
    # white slab.  Dark weathered concrete + roadside position along the
    # right shoulder keeps the barrier but removes the white-plate artifact.
    sc.cc0_prop("z11_barrier_a", "g3d_concrete_barrier",
                (7.2, 0.0, 150.8), yaw=84.0,
                mat_override="mat_concrete_barrier", surface="concrete")
    sc.cc0_prop("z11_dumpster", "g3d_dumpster", (16.0, 0.0, 126.0),
                yaw=180.0, surface="metal")
    sc.cc0_prop("z11_tyre_a", "ph_old_tyre", (52.0, 0.0, 140.0), yaw=90.0)
    sc.cc0_prop("z11_tyre_b", "ph_old_tyre", (52.5, 0.0, 140.4), yaw=80.0)
    sc.cc0_prop("z11_tyre_c", "ph_old_tyre", (-70.0, 0.0, 90.0), yaw=40.0)
    sc.cc0_prop("z11_pallet_a", "g3d_pallet", (-76.0, 0.0, 66.0), yaw=10.0)
    sc.cc0_prop("z11_pallet_b", "g3d_pallet", (-76.2, 0.14, 66.1), yaw=20.0)
    sc.cc0_prop("z11_crate", "ph_wooden_crate", (56.0, 0.0, 102.0),
                yaw=30.0, scale=2.2)
    sc.cc0_prop("z11_barrel", "ph_barrel", (58.0, 0.0, 103.0), yaw=0.0)
    # lamps along the alley and wasteland
    street_lamp(sc, 9.4, 148.0, yaw=180.0, prefix="lp_z11a")
    street_lamp(sc, 9.4, 120.0, yaw=180.0, prefix="lp_z11b")
    street_lamp(sc, 9.4, 92.0, yaw=180.0, prefix="lp_z11c")
    street_lamp(sc, 9.4, 66.0, yaw=180.0, prefix="lp_z11d")
    street_lamp(sc, -9.4, 104.0, yaw=0.0, prefix="lp_z11e")
    # T-023: the lamp was 0.4 m from the enlarged 7.2x7.2 TP corner
    street_lamp(sc, 37.5, 91.0, yaw=0.0, prefix="lp_z11f")
    puddle(sc, 2.0, 134.0, 3.4, 2.2, y=0.09)
    puddle(sc, -3.0, 110.0, 2.8, 2.0, y=0.09)
    puddle(sc, -60.0, 70.0, 3.0, 2.1, y=0.09)
    crack_decal(sc, 56.0, 126.0, 3.2, 2.2, y=0.09)
    # low-poly clutter fills the wasteland between the zones
    g.mound("z11", "mat_dirt", -30.0, 120.0, 3.4, 0.8, sides=8, yaw=10.0)
    g.mound("z11", "mat_coal", 40.0, 112.0, 2.6, 0.5, sides=8, yaw=40.0)
    g.cyl("z11", "mat_concrete_dark", -90.0, 52.0, 0.0, 1.0, 0.7, 0.7,
          sides=10, caps=True)
    g.box("z11", "mat_brick", 44.0, 0.7, 68.0, 4.0, 1.4, 0.4)
    g.box("z11", "mat_brick", -52.0, 0.55, 132.0, 3.2, 1.1, 0.4)
    sc.collider("z11_wall_d", 44.0, 0.7, 68.0, 2.0, 0.7, 0.2,
                surface="concrete", prio=3)
    sc.collider("z11_wall_e", -52.0, 0.55, 132.0, 1.6, 0.55, 0.2,
                surface="concrete", prio=3)
    g.box("z11", "mat_concrete", 70.0, 0.22, 82.0, 1.6, 0.44, 0.9)
    g.box("z11", "mat_concrete", 70.1, 0.66, 82.1, 1.2, 0.44, 0.7)
    for (px, pz, pw, pd) in ((46.0, 70.0, 3.0, 2.0),):
        puddle(sc, px, pz, pw, pd, y=0.10)
    for (cx, cz, cw, cd) in ((-52.0, 50.0, 3.0, 2.0),):
        crack_decal(sc, cx, cz, cw, cd, y=0.10)
    scatter_weeds(sc, [(-102.0, -34.0, 120.0, 140.0)], 90, 1101,
                  exclude=[(-22.0, -34.0, 102.0, 42.0),
                           (-10.0, 52.0, 10.0, 168.0),
                           (-205.0, 122.0, -8.0, 138.0),
                           (130.0, 90.0, 170.0, 125.0)])


# --------------------------------------------------------------------------
# Z12 - perimeter watchtowers and steppe clutter
# --------------------------------------------------------------------------

def build_z12(sc: Scene):
    from bv3_art import steppe_height
    g = sc.g
    tower_skip = ("sign_panels", "signs_yellow")
    for i, (tx, tz, yw) in enumerate(((-200.0, 160.0, 0.0),
                                      (200.0, 160.0, 90.0),
                                      (200.0, -160.0, 180.0),
                                      (-200.0, -160.0, 270.0))):
        sc.custom_prop("tower_%d" % i, "bv3_watchtower", (tx, 0.0, tz),
                       yaw=yw, skip_groups=tower_skip,
                       surface="metal", prio=2)
        # searchlight (warm) halo only; red beacons are dead (PO T-016)
        from bv3_art_base import rot_canonical
        sx, sz = rot_canonical(1.55, 1.55, yw)
        g.halo("mat_glow_warm", tx + sx, 16.62, tz + sz, 1.5, 1.5)
    # steppe clutter: dry bushes / weeds on the hills from the fence out to
    # +120 m beyond bounds (terrain continues to +580 m / fog horizon)
    for i in range(90):
        if i < 60:
            side = i % 4
            if side == 0:
                x = -236.0 + 472.0 * h01(i, 1201)
                z = -198.0 + 26.0 * h01(i, 1202)
            elif side == 1:
                x = -236.0 + 472.0 * h01(i, 1203)
                z = 172.0 + 26.0 * h01(i, 1204)
            elif side == 2:
                x = -238.0 + 26.0 * h01(i, 1205)
                z = -198.0 + 396.0 * h01(i, 1206)
            else:
                x = 212.0 + 26.0 * h01(i, 1207)
                z = -198.0 + 396.0 * h01(i, 1208)
        else:
            side = (i - 60) % 4
            if side == 0:
                x = -340.0 + 680.0 * h01(i, 1221)
                z = -330.0 + 125.0 * h01(i, 1222)
            elif side == 1:
                x = -340.0 + 680.0 * h01(i, 1223)
                z = 205.0 + 125.0 * h01(i, 1224)
            elif side == 2:
                x = -420.0 + 170.0 * h01(i, 1225)
                z = -330.0 + 660.0 * h01(i, 1226)
            else:
                x = 250.0 + 170.0 * h01(i, 1227)
                z = -330.0 + 660.0 * h01(i, 1228)
        y = steppe_height(x, z)
        cell = int(h01(i, 1209) * 8)
        w = 2.2 + 1.8 * h01(i, 1210)
        h = 1.6 + 1.3 * h01(i, 1211)
        g.card("mat_weed_card_b", x, y - 0.05, z, w, h, cell, 4, 4,
               yaw=360.0 * h01(i, 1212))
    # two distant poles on the steppe ridge (silhouette, merged)
    for i, (px, pz) in enumerate(((-226.0, 70.0), (-226.0, 130.0))):
        py = steppe_height(px, pz)
        sc.merge_model("z12", "bv3_power_pole", (px, py, pz),
                       yaw=90.0, colliders=False, prefix="pole_far_%d" % i)
    # weeds along the inside of the perimeter
    scatter_weeds(sc, [(-208.0, -168.0, 208.0, 168.0)], 64, 1211,
                  exclude=[(-204.0, -168.0, 204.0, -160.0),
                           (-204.0, 160.0, 204.0, 168.0),
                           (-208.0, -168.0, -200.0, 168.0),
                           (200.0, -168.0, 208.0, 168.0)])


# --------------------------------------------------------------------------
# Z13 - northern yard: gantry crane, pipe rack, coal, mine carts
# --------------------------------------------------------------------------

def build_z13(sc: Scene):
    g = sc.g
    sc.merge_model("z13", "bv_gantry_crane", (40.0, 0.0, -85.0), yaw=0.0,
                   surface="metal", prefix="gantry", colliders=False)
    for i, (lx, lz) in enumerate(((20.0, -81.0), (20.0, -89.0),
                                  (60.0, -81.0), (60.0, -89.0))):
        sc.collider("gantry_leg_%d" % i, lx, 10.2, lz, 0.85, 10.2, 0.85,
                    surface="metal", prio=2)
    sc.collider("gantry_girder", 40.0, 22.0, -85.0, 22.2, 1.3, 1.5,
                surface="metal", prio=2)
    # pipe rack from the boiler towards CEX No.1 (diagonal)
    sc.merge_model("z13", "bv3_pipe_rack", (-58.0, 0.0, -72.0), yaw=42.8,
                   skip_groups=("sign_panels", "signs_yellow"),
                   surface="concrete", prefix="piperack")
    # coal heaps and narrow-gauge track with mine carts
    for i, (mx, mz, r, h) in enumerate(((-14.0, -124.0, 6.0, 1.8),
                                        (0.0, -132.0, 4.2, 1.25),
                                        (-26.0, -130.0, 3.6, 1.0))):
        g.mound("z13", "mat_coal", mx, mz, r, h, sides=9, yaw=17.0 * i)
    sc.collider("coal_a", -14.0, 0.7, -124.0, 2.6, 0.7, 2.6,
                surface="dirt", prio=4)
    sc.collider("coal_b", 0.0, 0.5, -132.0, 2.8, 0.5, 2.8,
                surface="dirt", prio=4)
    for sz in (-0.30, 0.30):
        g.box("z13", "mat_metal_dark", 18.0, 0.11, -130.0 + sz,
              36.0, 0.12, 0.08, tile=2.0)
    for i, (cx, cz) in enumerate(((8.0, -130.0), (12.0, -130.0))):
        sc.custom_prop("cart_%d" % i, "bv3_mine_cart", (cx, 0.0, cz),
                       yaw=0.0, surface="metal", prio=4)
    # debris
    sc.merge_model("z13", "bv3_slab_stack", (76.0, 0.0, -128.0), yaw=15.0,
                   surface="concrete", prefix="slab_a")
    sc.merge_model("z13", "bv3_slate_pile", (90.0, 0.0, -52.0), yaw=35.0,
                   surface="concrete", prefix="slate")
    sc.merge_model("z13", "bv3_scrap_metal", (-42.0, 0.0, -112.0), yaw=50.0,
                   surface="metal", prefix="scrap_a")
    sc.merge_model("z13", "bv3_trash_pile", (-34.0, 0.0, -96.0), yaw=30.0,
                   surface="dirt", prefix="trash")
    sc.cc0_prop("z13_pipes", "g3d_concrete_pipes", (70.0, 0.0, -124.0),
                yaw=15.0, mat_override="mat_concrete_barrier", surface="concrete")
    sc.cc0_prop("z13_beam_a", "g3d_beam_stack", (-70.0, 0.0, -132.0),
                yaw=15.0, surface="metal")
    sc.cc0_prop("z13_beam_b", "g3d_beam_stack", (96.0, 0.0, -116.0),
                yaw=75.0, surface="metal")
    sc.cc0_prop("z13_barrier", "g3d_concrete_barrier", (-30.0, 0.0, -44.0),
                yaw=85.0, mat_override="mat_concrete_barrier", surface="concrete")
    sc.cc0_prop("z13_tyre_a", "ph_old_tyre", (-40.0, 0.0, -92.0), yaw=90.0)
    sc.cc0_prop("z13_tyre_b", "ph_old_tyre", (-48.0, 0.0, -70.0), yaw=50.0)
    sc.cc0_prop("z13_barrel_a", "ph_barrel", (96.0, 0.0, -42.0), yaw=0.0)
    sc.cc0_prop("z13_barrel_b", "ph_barrel", (96.8, 0.0, -42.6), yaw=30.0)
    sc.cc0_prop("z13_pallet", "g3d_pallet", (66.0, 0.0, -102.0), yaw=20.0)
    sc.cc0_prop("z13_crate", "ph_wooden_crate", (67.0, 0.0, -101.4),
                yaw=40.0, scale=2.2)
    # brick wall remnant with "опасная зона"
    g.box("z13", "mat_brick", -62.0, 1.15, -54.0, 8.0, 2.3, 0.4)
    sc.collider("z13_wall", -62.0, 1.15, -54.0, 4.0, 1.15, 0.2,
                surface="concrete", prio=3)
    sign_at(sc, 24, -62.0, 1.35, -53.78, 2.2, 1.1, "+z")
    street_lamp(sc, 44.0, -108.0, yaw=0.0, prefix="lp_z13a")
    street_lamp(sc, 36.0, -54.0, yaw=0.0, prefix="lp_z13b")
    puddle(sc, 40.0, -124.0, 3.0, 2.1, y=0.09)
    crack_decal(sc, 40.0, -60.0, 3.0, 2.1, y=0.09)
    g.cyl("z13", "mat_concrete_dark", 10.0, -58.0, 0.0, 1.0, 0.7, 0.7,
          sides=10, caps=True)
    g.cyl("z13", "mat_concrete_dark", 92.0, -64.0, 0.0, 1.0, 0.6, 0.6,
          sides=10, caps=True)
    g.mound("z13", "mat_dirt", -80.0, -96.0, 3.2, 0.9, sides=8, yaw=25.0)
    g.mound("z13", "mat_coal", 110.0, -112.0, 4.2, 1.2, sides=8, yaw=5.0)
    g.box("z13", "mat_concrete", 66.0, 0.22, -116.0, 1.6, 0.44, 1.0)
    g.box("z13", "mat_concrete", 66.1, 0.66, -116.1, 1.2, 0.44, 0.8)
    g.box("z13", "mat_brick", 6.0, 0.55, -50.0, 3.4, 1.1, 0.4)
    sc.collider("z13_wall_b", 6.0, 0.55, -50.0, 1.7, 0.55, 0.2,
                surface="concrete", prio=3)
    # T-023: broken elevated pipe-line segment on three T-shaped supports
    for i, sx in enumerate((10.0, 18.0, 26.0)):
        sc.merge_model("z13", "bv3_pipe_support", (sx, 0.0, -42.0),
                       yaw=90.0, surface="concrete", prefix="psup_%d" % i)
    g.cyl_x("z13", "mat_rust", 18.0, 5.42, -42.45, 20.4, 0.18, sides=6,
            caps=True)
    g.cyl_x("z13", "mat_rust", 18.0, 5.42, -41.55, 20.4, 0.18, sides=6,
            caps=True)
    sc.collider("z13_pipe_a", 18.0, 5.42, -42.45, 10.2, 0.20, 0.20,
                surface="metal", prio=3)
    sc.collider("z13_pipe_b", 18.0, 5.42, -41.55, 10.2, 0.20, 0.20,
                surface="metal", prio=3)
    # T-023: KTPN-250 at the coal-yard road, PO-2 sections and flat slabs
    sc.merge_model("z13", "bv3_ktp", (48.0, 0.0, -48.0), yaw=0.0,
                   surface="concrete", prefix="ktp")
    sign_at(sc, 10, 48.0, 1.65, -46.915, 1.30, 0.65, "+z")
    for i, px in enumerate((8.75, 11.25)):
        sc.merge_model("z13", "bv3_po2_section", (px, 0.0, -76.0),
                       yaw=0.0, surface="concrete", prefix="po2_%d" % i)
    g.box("z13", "mat_concrete", 62.0, 0.085, -58.0, 3.0, 0.17, 1.75,
          tile=2.0)
    g.box("z13", "mat_concrete", 64.5, 0.085, -56.5, 3.0, 0.17, 1.75,
          tile=2.0)
    scatter_weeds(sc, [(-68.0, -146.0, 122.0, -34.0)], 66, 1301,
                  exclude=[(-22.0, -34.0, 102.0, 42.0),
                           (34.0, -112.0, 46.0, -32.0),
                           (-122.0, -128.0, -82.0, -96.0),
                           (-100.0, -146.0, 100.0, -108.0)])


def build_hills(sc: Scene):
    """Small grass humps in a few open fields (PO T-016 item 4: not everywhere).

    Low-poly rounded mounds with a flat crown; two nested collider boxes
    stay just under the visible surface so the drone neither hovers above
    nor clips through the core of a hill.
    """
    g = sc.g
    hills = (
        ("hill_w1", -190.0, 10.0, 7.0, 0.9, 12.0),
        ("hill_e1", 195.0, 95.0, 8.0, 1.1, 33.0),
        ("hill_n1", -60.0, -155.0, 7.0, 0.8, 55.0),
        ("hill_ne1", 150.0, -155.0, 8.0, 1.0, 12.0),
        ("hill_s1", 60.0, 62.0, 8.0, 0.9, 200.0),
    )
    for (hid, hx, hz, r, h, yaw) in hills:
        g.hill("z_hills", "mat_grass_dry", hx, hz, r, h, sides=10,
               yaw=yaw)
        sc.collider(hid + "_a", hx, h * 0.485, hz, r * 0.16, h * 0.485,
                    r * 0.16, surface="grass", prio=4)
        sc.collider(hid + "_b", hx, h * 0.36, hz, r * 0.30, h * 0.36,
                    r * 0.30, surface="grass", prio=4)


def build_all(sc: Scene):
    from bv3_zones import (build_fence, build_z01, build_z02, build_z03,
                           build_z04, build_z05, build_z06, build_z07)
    build_fence(sc)
    build_z01(sc)
    build_z02(sc)
    build_z03(sc)
    build_z04(sc)
    build_z05(sc)
    build_z06(sc)
    build_z07(sc)
    build_z08(sc)
    build_z09(sc)
    build_z10(sc)
    build_z11(sc)
    build_z12(sc)
    build_z13(sc)
    # T-017: the 5 isolated hills were replaced by the continuous
    # interior relief built by bv3_ground (see bv3_art.scene).
