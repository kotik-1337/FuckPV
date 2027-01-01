"""Build bv_tower_crane_112: hero lattice tower crane for Z04 (T-005b).

Blender Z-up local frame, base z=0, centred on x=y=0:
  * cruciform base 9x9 with 4 concrete weights + 4 pads;
  * square lattice mast 3.4x3.4, z 0.9..104 (chords, sparse belts, X braces);
  * slewing ring/platform + cab z 104..108;
  * apex head ~112;
  * main jib 66 m along -X (triangular lattice), counter-jib 18 m along +X;
  * trolley, separate cable_hook part (no collider for T-006);
  * 3 red beacons (apex + both jib tips).

Geometry is merged by material into a few OBJ groups to keep draw calls low;
the importer emits one .mtmesh per group.  Collider boxes are authored by
T-006 from the ``collider_zones`` block in asset.json, not from these meshes.

Axis note: after ``--axes blender`` the Blender -X main jib maps to canonical
+X (x_c = -x_b); T-006 applies the placement yaw that aims the jib west.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

import bv_common as B  # noqa: E402

ASSET_ID = "bv_tower_crane_112"

MATERIALS = {
    "mat_crane_yellow": (0.93, 0.58, 0.10),
    "mat_steel_dark": (0.21, 0.23, 0.26),
    "mat_concrete": (0.52, 0.51, 0.47),
    "mat_cab_glass": (0.07, 0.15, 0.21),
    "mat_red_beacon": (1.0, 0.05, 0.04),
    "mat_cable_hook": (0.10, 0.10, 0.11),
}

# Mast dimensions.
H = 1.7                 # mast half width (3.4 x 3.4)
MAST_Z0 = 0.9
MAST_TOP = 104.0
BAY = 8.0

# Jib dimensions (Blender frame).
JIB_ZT = 107.8          # top chord height
JIB_ZB = 105.7          # bottom chord height
JIB_HY = 0.75           # bottom chord half spacing in Y
MAIN_LEN = 66.0
COUNTER_LEN = 18.0


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    out_dir = HERE
    i = 0
    while i < len(argv):
        if argv[i] == "--out-dir" and i + 1 < len(argv):
            out_dir = Path(argv[i + 1]).resolve()
            i += 2
        else:
            i += 1
    return out_dir


def build_base(model, yellow, concrete):
    # Cruciform base 9x9.
    model.box(yellow, (0, 0, 0.55), (9.0, 0.9, 0.7))
    model.box(yellow, (0, 0, 0.55), (0.9, 9.0, 0.7))
    # Outrigger pads.
    for sx in (-4.5, 4.5):
        model.box(concrete, (sx, 0, 0.12), (1.15, 1.15, 0.24))
    for sy in (-4.5, 4.5):
        model.box(concrete, (0, sy, 0.12), (1.15, 1.15, 0.24))
    # Four concrete counterweights sitting on the cross arms.
    for sx in (-3.1, 3.1):
        model.box(concrete, (sx, 0, 1.45), (1.5, 1.25, 1.1))
    for sy in (-3.1, 3.1):
        model.box(concrete, (0, sy, 1.45), (1.25, 1.5, 1.1))


def build_mast(model, yellow):
    # Four corner chords.
    chord_h = MAST_TOP - MAST_Z0
    for sx in (-H, H):
        for sy in (-H, H):
            model.box(yellow, (sx, sy, MAST_Z0 + chord_h * 0.5),
                      (0.28, 0.28, chord_h))
    # Belt levels: 1.0 .. 97.0 every 8 m, plus the 104 top belt.
    levels = [1.0 + BAY * k for k in range(13)] + [MAST_TOP]
    for z in levels:
        model.beam(yellow, (-H, -H, z), (H, -H, z), 0.17)
        model.beam(yellow, (-H, H, z), (H, H, z), 0.17)
        model.beam(yellow, (-H, -H, z), (-H, H, z), 0.17)
        model.beam(yellow, (H, -H, z), (H, H, z), 0.17)
    # X bracing on all four faces, one X per 8 m bay.
    for k in range(13):
        z0 = 1.0 + BAY * k
        z1 = z0 + BAY
        # Y faces.
        for y in (-H, H):
            model.beam(yellow, (-H, y, z0), (H, y, z1), 0.12)
            model.beam(yellow, (H, y, z0), (-H, y, z1), 0.12)
        # X faces.
        for x in (-H, H):
            model.beam(yellow, (x, -H, z0), (x, H, z1), 0.12)
            model.beam(yellow, (x, H, z0), (x, -H, z1), 0.12)


def build_slew_cab_apex(model, yellow, steel, glass):
    # Slewing ring + platform.
    model.cylinder(steel, (0, 0, 104.0), (0, 0, 104.55), 2.05, seg=12)
    model.box(yellow, (0, 0, 104.95), (4.8, 4.8, 0.4))
    # Simple perimeter railing (8 posts + 4 top rails).
    r = 2.25
    for sx in (-r, r):
        for sy in (-r, r):
            model.box(yellow, (sx, sy, 105.65), (0.09, 0.09, 1.1))
    for sx in (-r, r):
        model.box(yellow, (sx, 0, 106.15), (0.09, 2 * r, 0.09))
    for sy in (-r, r):
        model.box(yellow, (0, sy, 106.15), (2 * r, 0.09, 0.09))
    # Machinery deck box.
    model.box(yellow, (1.25, 0.85, 105.85), (2.1, 1.7, 1.3))
    model.box(steel, (1.25, 0.85, 106.6), (1.5, 1.2, 0.25))
    # Operator cab (front faces -X / -Y).
    model.box(yellow, (-1.35, -1.35, 106.35), (2.1, 1.7, 2.4))
    model.box(glass, (-2.42, -1.35, 106.75), (0.06, 1.25, 0.85))
    model.box(glass, (-1.35, -2.23, 106.75), (1.35, 0.06, 0.8))
    model.box(glass, (-1.35, -0.47, 106.75), (1.1, 0.05, 0.7))
    # Apex head: four sloped posts + two belts + cap.
    low = 1.1
    high = 0.35
    zlo, zhi = 105.15, 111.6
    for sx in (-1, 1):
        for sy in (-1, 1):
            model.beam(yellow, (sx * low, sy * low, zlo),
                       (sx * high, sy * high, zhi), 0.2)
    for z, half in ((107.6, 0.86), (109.8, 0.6)):
        model.beam(yellow, (-half, -half, z), (half, -half, z), 0.14)
        model.beam(yellow, (-half, half, z), (half, half, z), 0.14)
        model.beam(yellow, (-half, -half, z), (-half, half, z), 0.14)
        model.beam(yellow, (half, -half, z), (half, half, z), 0.14)
    model.box(yellow, (0, 0, 111.75), (0.9, 0.9, 0.35))


def jib_stations(length, step, extra_tip=True):
    ds = [step * k for k in range(int(length // step) + 1)]
    if extra_tip and abs(ds[-1] - length) > 0.01:
        ds.append(length)
    return ds


def build_jib(model, yellow, steel, concrete):
    # ---- main jib along -X ----
    ds = jib_stations(MAIN_LEN, 4.0)
    # Chords.
    model.beam(yellow, (0, 0, JIB_ZT), (-MAIN_LEN, 0, JIB_ZT), 0.22)
    for sy in (-JIB_HY, JIB_HY):
        model.beam(yellow, (0, sy, JIB_ZB), (-MAIN_LEN, sy, JIB_ZB), 0.2)
    # Root hinge block.
    model.box(yellow, (-0.35, 0, 106.5), (1.5, 1.9, 2.5))
    # Stations + web members.
    for d in ds:
        x = -d
        model.beam(yellow, (x, -JIB_HY, JIB_ZB), (x, JIB_HY, JIB_ZB), 0.14)
        model.beam(yellow, (x, -JIB_HY, JIB_ZB), (x, 0, JIB_ZT), 0.12)
        model.beam(yellow, (x, JIB_HY, JIB_ZB), (x, 0, JIB_ZT), 0.12)
    # Alternating side diagonals per bay.
    for i in range(len(ds) - 1):
        d0, d1 = ds[i], ds[i + 1]
        for sy in (-JIB_HY, JIB_HY):
            if i % 2 == 0:
                a = (-d0, sy, JIB_ZB)
                b = (-d1, 0, JIB_ZT)
            else:
                a = (-d0, 0, JIB_ZT)
                b = (-d1, sy, JIB_ZB)
            model.beam(yellow, a, b, 0.11)
    # Pendant ties from apex to two jib points.
    for d in (24.0, 58.0):
        model.cylinder(yellow, (0, 0, 111.4), (-d, 0, JIB_ZT + 0.05),
                       0.055, seg=6)

    # ---- counter-jib along +X ----
    cds = jib_stations(COUNTER_LEN, 3.0)
    chy = 0.65
    czt, czb = 107.5, 105.8
    model.beam(yellow, (0, 0, czt), (COUNTER_LEN, 0, czt), 0.22)
    for sy in (-chy, chy):
        model.beam(yellow, (0, sy, czb), (COUNTER_LEN, sy, czb), 0.2)
    model.box(yellow, (0.35, 0, 106.5), (1.5, 1.7, 2.3))
    for d in cds:
        model.beam(yellow, (d, -chy, czb), (d, chy, czb), 0.13)
        model.beam(yellow, (d, -chy, czb), (d, 0, czt), 0.11)
        model.beam(yellow, (d, chy, czb), (d, 0, czt), 0.11)
    for i in range(len(cds) - 1):
        d0, d1 = cds[i], cds[i + 1]
        for sy in (-chy, chy):
            if i % 2 == 0:
                model.beam(yellow, (d0, sy, czb), (d1, 0, czt), 0.1)
            else:
                model.beam(yellow, (d0, 0, czt), (d1, sy, czb), 0.1)
    model.cylinder(yellow, (0, 0, 111.4), (15.0, 0, czt + 0.05),
                   0.055, seg=6)
    # Counterweight stack hanging at x ~16.2 + hanger.
    for k in range(3):
        model.box(concrete, (16.2, 0, 103.95 + 0.5 * k), (1.9, 2.3, 0.45))
    model.beam(yellow, (15.4, -1.0, 105.9), (15.4, -1.0, 104.9), 0.14)
    model.beam(yellow, (17.0, -1.0, 105.9), (17.0, -1.0, 104.9), 0.14)
    model.beam(yellow, (15.4, 1.0, 105.9), (15.4, 1.0, 104.9), 0.14)
    model.beam(yellow, (17.0, 1.0, 105.9), (17.0, 1.0, 104.9), 0.14)
    # Winch/machinery on counter-jib.
    model.box(steel, (6.0, 0, 106.7), (2.0, 1.5, 1.1))
    model.cylinder(steel, (6.0, -0.85, 106.7), (6.0, 0.85, 106.7),
                   0.42, seg=10)


def build_trolley_hook(model, steel, hook_mat):
    tx = -24.0
    # Trolley frame + 4 wheels + hoist block.
    model.box(steel, (tx, 0, 105.25), (1.5, 1.7, 0.45))
    for dx in (-0.5, 0.5):
        for sy in (-0.78, 0.78):
            model.cylinder(steel, (tx + dx, sy - 0.07, 105.62),
                           (tx + dx, sy + 0.07, 105.62), 0.18, seg=8)
    model.box(steel, (tx, 0, 104.85), (0.7, 0.7, 0.45))
    # Cable down to hook block at z ~31 (design base hook height ~30).
    model.cylinder(hook_mat, (tx, 0, 104.6), (tx, 0, 31.0),
                   0.035, seg=5, caps=False)
    model.box(hook_mat, (tx, 0, 30.6), (0.55, 0.42, 0.75))
    model.cylinder(hook_mat, (tx, 0, 30.25), (tx, 0, 29.85),
                   0.09, seg=8)
    # J-hook as a swept arc in the XZ plane.
    cx, cz, r = tx, 29.55, 0.3
    arc = []
    steps = 12
    for i in range(steps + 1):
        a = math.radians(90.0 - 250.0 * i / steps)  # 90 deg -> -160 deg
        arc.append((cx + r * math.cos(a), 0.0, cz + r * math.sin(a)))
    model.tube(hook_mat, arc, 0.07, seg=6)


def build_beacons(model, red):
    spots = [
        ((0, 0, 111.9), (0, 0, 112.45)),       # apex
        ((-MAIN_LEN, 0, JIB_ZT + 0.1), (-MAIN_LEN, 0, JIB_ZT + 0.55)),
        ((COUNTER_LEN, 0, 107.6), (COUNTER_LEN, 0, 108.05)),
    ]
    for base, tip in spots:
        model.cylinder(red, base, tip, 0.05, seg=6)
        model.sphere(red, tip, 0.16, seg=8, rings=4)


def build(out_dir: Path):
    model = B.Model(
        ASSET_ID,
        "Procedural 112 m-class lattice tower crane (Z04 hero)",
        MATERIALS,
    )
    model.origin_note = (
        "base cross at z=0; mast centred x=y=0; main jib along Blender -X"
    )
    yellow = model.part("crane_structure", "mat_crane_yellow")
    steel = model.part("crane_steel", "mat_steel_dark")
    concrete = model.part("concrete_weights", "mat_concrete")
    glass = model.part("cab_glass", "mat_cab_glass")
    hook = model.part("cable_hook", "mat_cable_hook")
    beacons = model.part("beacons", "mat_red_beacon")

    build_base(model, yellow, concrete)
    build_mast(model, yellow)
    build_slew_cab_apex(model, yellow, steel, glass)
    build_jib(model, yellow, steel, concrete)
    build_trolley_hook(model, steel, hook)
    build_beacons(model, beacons)

    model.extra = {
        "height_m": 112.6,
        "main_jib_m": MAIN_LEN,
        "counter_jib_m": COUNTER_LEN,
        "mast_section_m": 3.4,
        "hook_base_height_m": 30.0,
        "axis_orientation": (
            "Blender -X main jib -> canonical +X after --axes blender; "
            "apply placement yaw pi to aim west (-X world) at Z04."
        ),
        "collider_zones": [
            {"id": "mast", "shape": "box", "center": [0, 52, 0],
             "half_extents": [1.8, 52, 1.8],
             "note": "or 4 thin chord boxes + belt boxes per design"},
            {"id": "base", "shape": "box", "center": [0, 0.6, 0],
             "half_extents": [4.6, 0.7, 4.6]},
            {"id": "slew_cab", "shape": "box", "center": [-0.4, 106.2, -0.6],
             "half_extents": [2.6, 2.4, 2.6]},
            {"id": "jib", "shape": "box_chain",
             "note": "8-12 segment boxes along the -X_b jib, y~106.7"},
            {"id": "counterjib", "shape": "box", "center": [9, 106.6, 0],
             "half_extents": [9.2, 1.6, 1.4]},
            {"id": "counterweights", "shape": "box",
             "center": [16.2, 104.6, 0], "half_extents": [1.1, 1.6, 1.3]},
            {"id": "trolley", "shape": "box", "center": [-24, 105.3, 0],
             "half_extents": [0.9, 0.5, 0.9]},
        ],
        "no_collider_parts": ["cable_hook", "beacons"],
    }

    out_dir.mkdir(parents=True, exist_ok=True)
    obj_path = out_dir / f"{ASSET_ID}.obj"
    mtl_path = out_dir / f"{ASSET_ID}.mtl"
    model.write_obj(obj_path)
    model.write_mtl(mtl_path)
    model.asset_json(
        out_dir / "asset.json",
        part_info=[
            {"name": "crane_structure", "material": "mat_crane_yellow",
             "intended_variant": "vertexlit", "collider": "see collider_zones",
             "note": "base/mast/platform/cab/apex/jibs/ties merged"},
            {"name": "crane_steel", "material": "mat_steel_dark",
             "intended_variant": "vertexlit", "collider": "see collider_zones",
             "note": "slew ring, machinery, trolley, wheels"},
            {"name": "concrete_weights", "material": "mat_concrete",
             "intended_variant": "vertexlit", "collider": "box",
             "note": "4 base weights + 4 pads + 3 counter-jib plates"},
            {"name": "cab_glass", "material": "mat_cab_glass",
             "intended_variant": "vertexlit", "collider": "none"},
            {"name": "cable_hook", "material": "mat_cable_hook",
             "intended_variant": "vertexlit", "collider": "none",
             "note": "thin cable + hook; explicitly no collider (false hits)"},
            {"name": "beacons", "material": "mat_red_beacon",
             "intended_variant": "emissive", "emissive": 4.0,
             "tint": [1.0, 0.05, 0.05], "collider": "none",
             "blink_hz": 1,
             "halo_hint": "bv_glow_cross_unit scaled ~1.6 m at each beacon"},
        ],
    )
    B.write_build_report(out_dir, ASSET_ID, model, obj_path, mtl_path)
    return model


if __name__ == "__main__":
    build(parse_args())
