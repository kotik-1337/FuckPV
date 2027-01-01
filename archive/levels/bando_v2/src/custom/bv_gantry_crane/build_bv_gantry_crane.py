"""Build bv_gantry_crane: 44 m span yard gantry for Z05 (T-005b).

Blender Z-up local frame, base z=0, centred x=y=0:
  * twin box girders spanning 44 m along X at z ~22 with stiffeners/railing;
  * two end frames at x = +/-20 with four legs at y = +/-4;
  * four rail bogies with wheels (rails themselves are level geometry);
  * bridge trolley + hoist, separate hoist_cable part (no collider);
  * small operator cab.

Rails run along Blender Y (canonical Z), matching the Z05 rail direction.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

import bv_common as B  # noqa: E402

ASSET_ID = "bv_gantry_crane"

MATERIALS = {
    "mat_crane_yellow": (0.95, 0.62, 0.12),
    "mat_steel_dark": (0.20, 0.22, 0.25),
    "mat_cab_glass": (0.07, 0.15, 0.21),
    "mat_cable_hook": (0.09, 0.09, 0.10),
}

SPAN_HALF = 22.0
LEG_X = 20.0
LEG_Y = 4.0
GIRDER_Z = 22.0
LEG_TOP = 20.4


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


def build_girder(model, yellow):
    # Twin main box girders.
    for sy in (-0.85, 0.85):
        model.box(yellow, (0, sy, GIRDER_Z), (44.0, 0.5, 1.7))
    # End carriages.
    for sx in (-21.0, 21.0):
        model.box(yellow, (sx, 0, GIRDER_Z), (1.2, 2.6, 1.5))
    # Vertical stiffener rhythm on outer faces.
    n = 16
    for k in range(n + 1):
        x = -20.5 + 41.0 * k / n
        for sy in (-1.13, 1.13):
            model.box(yellow, (x, sy, GIRDER_Z), (0.14, 0.10, 1.5))
    # Top walkway + sparse handrails.
    model.box(yellow, (0, 0, 22.9), (42.0, 1.2, 0.08))
    for sy in (-0.62, 0.62):
        for k in range(14):
            x = -20.0 + 40.0 * k / 13
            model.box(yellow, (x, sy, 23.45), (0.07, 0.07, 1.0))
        model.box(yellow, (0, sy, 23.95), (40.5, 0.07, 0.07))


def build_legs(model, yellow):
    for sx in (-LEG_X, LEG_X):
        # End cross beam along Y joining the two legs.
        model.box(yellow, (sx, 0, 20.9), (1.0, 8.8, 1.0))
        for sy in (-LEG_Y, LEG_Y):
            model.box(yellow, (sx, sy, LEG_TOP * 0.5),
                      (1.1, 1.1, LEG_TOP))
        # Horizontal tie at mid height + X braces in the YZ end frame.
        model.beam(yellow, (sx, -LEG_Y, 10.2), (sx, LEG_Y, 10.2), 0.3)
        for z0, z1 in ((0.6, 10.2), (10.2, 20.4)):
            model.beam(yellow, (sx, -LEG_Y, z0), (sx, LEG_Y, z1), 0.22)
            model.beam(yellow, (sx, LEG_Y, z0), (sx, -LEG_Y, z1), 0.22)
        # Knee braces inward along X.
        inward = -1.0 if sx > 0 else 1.0
        for sy in (-LEG_Y, LEG_Y):
            model.beam(yellow, (sx, sy, 17.5),
                       (sx + inward * 4.0, sy, 20.6), 0.28)


def build_bogies(model, steel):
    for sx in (-LEG_X, LEG_X):
        for sy in (-LEG_Y, LEG_Y):
            model.box(steel, (sx, sy, 0.62), (1.5, 2.7, 0.7))
            for wy in (-0.85, 0.85):
                # Wheel axle along X, wheel cylinder axis X.
                model.cylinder(steel, (sx - 0.55, sy + wy, 0.34),
                               (sx + 0.55, sy + wy, 0.34), 0.10, seg=8)
                model.cylinder(steel, (sx - 0.16, sy + wy, 0.34),
                               (sx + 0.16, sy + wy, 0.34), 0.32, seg=10)


def build_hoist(model, steel, cable_part):
    tx = -4.0
    # Bridge trolley sitting over the girders.
    model.box(steel, (tx, 0, 23.35), (2.6, 2.3, 0.7))
    for sy in (-0.85, 0.85):
        model.cylinder(steel, (tx - 1.1, sy, 22.95),
                       (tx + 1.1, sy, 22.95), 0.16, seg=8)
    # Hoist drum (axis Y).
    model.cylinder(steel, (tx, -0.85, 23.35), (tx, 0.85, 23.35),
                   0.45, seg=10)
    # Cable + hook down to z ~8.
    model.cylinder(cable_part, (tx, 0, 23.0), (tx, 0, 8.6),
                   0.035, seg=5, caps=False)
    model.box(cable_part, (tx, 0, 8.2), (0.55, 0.42, 0.7))
    model.cylinder(cable_part, (tx, 0, 7.85), (tx, 0, 7.5),
                   0.09, seg=8)
    cx, cz, r = tx, 7.2, 0.3
    arc = []
    for i in range(13):
        a = math.radians(90.0 - 250.0 * i / 12)
        arc.append((cx + r * math.cos(a), 0.0, cz + r * math.sin(a)))
    model.tube(cable_part, arc, 0.07, seg=6)


def build_cab(model, yellow, glass):
    # Cab under the girder near the +X end frame, facing -X.
    model.box(yellow, (16.6, -2.3, 19.1), (2.0, 1.6, 1.9))
    model.box(glass, (15.57, -2.3, 19.4), (0.06, 1.2, 0.8))
    model.box(glass, (16.6, -3.12, 19.4), (1.3, 0.05, 0.75))
    # Support bracket to girder.
    model.beam(yellow, (16.6, -1.4, 20.0), (16.6, -0.85, 21.2), 0.18)


def build(out_dir: Path):
    model = B.Model(
        ASSET_ID,
        "Procedural 44 m gantry crane (Z05)",
        MATERIALS,
    )
    model.origin_note = (
        "rail bogies at z=0; bridge along Blender X; rail travel along Blender Y"
    )
    yellow = model.part("gantry_structure", "mat_crane_yellow")
    steel = model.part("gantry_steel", "mat_steel_dark")
    glass = model.part("gantry_cab_glass", "mat_cab_glass")
    cable = model.part("hoist_cable", "mat_cable_hook")

    build_girder(model, yellow)
    build_legs(model, yellow)
    build_bogies(model, steel)
    build_hoist(model, steel, cable)
    build_cab(model, yellow, glass)

    model.extra = {
        "span_m": 44.0,
        "girder_height_m": GIRDER_Z,
        "leg_spacing_x_m": 40.0,
        "rail_direction": "Blender Y -> canonical Z",
        "collider_zones": [
            {"id": "girder", "shape": "box", "center": [0, 22, 0],
             "half_extents": [22.2, 1.2, 1.4]},
            {"id": "legs", "shape": "4 boxes at x=+/-20, y=+/-4",
             "half_extents": [0.7, 10.2, 0.7]},
            {"id": "end_beams", "shape": "2 boxes",
             "center": [0, 20.9, 0], "half_extents": [20.6, 0.7, 4.6]},
            {"id": "trolley", "shape": "box", "center": [-4, 23.3, 0],
             "half_extents": [1.4, 0.6, 1.2]},
        ],
        "no_collider_parts": ["hoist_cable"],
    }

    out_dir.mkdir(parents=True, exist_ok=True)
    obj_path = out_dir / f"{ASSET_ID}.obj"
    mtl_path = out_dir / f"{ASSET_ID}.mtl"
    model.write_obj(obj_path)
    model.write_mtl(mtl_path)
    model.asset_json(
        out_dir / "asset.json",
        part_info=[
            {"name": "gantry_structure", "material": "mat_crane_yellow",
             "intended_variant": "vertexlit", "collider": "see collider_zones"},
            {"name": "gantry_steel", "material": "mat_steel_dark",
             "intended_variant": "vertexlit", "collider": "box",
             "note": "bogies/wheels/trolley/drum"},
            {"name": "gantry_cab_glass", "material": "mat_cab_glass",
             "intended_variant": "vertexlit", "collider": "none"},
            {"name": "hoist_cable", "material": "mat_cable_hook",
             "intended_variant": "vertexlit", "collider": "none",
             "note": "cable + hook; no collider"},
        ],
    )
    B.write_build_report(out_dir, ASSET_ID, model, obj_path, mtl_path)
    return model


if __name__ == "__main__":
    build(parse_args())
