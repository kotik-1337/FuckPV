"""Build bv_light_mast: h20 perimeter floodlight mast with 4 heads (T-005b, L04).

Blender Z-up, base z=0, centred x=y=0.  Four tilted flood heads on two
crossarms; lenses are a separate emissive part for T-006.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

import bv_common as B  # noqa: E402

ASSET_ID = "bv_light_mast"
HEIGHT = 20.0

MATERIALS = {
    "mat_steel_dark": (0.20, 0.22, 0.25),
    "mat_concrete": (0.50, 0.49, 0.45),
    "mat_warm_lamp": (1.0, 0.86, 0.62),
}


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


def build(out_dir: Path):
    model = B.Model(
        ASSET_ID,
        "h20 floodlight mast with 4 heads (Z10/L04)",
        MATERIALS,
    )
    structure = model.part("mast_structure", "mat_steel_dark")
    base = model.part("mast_base", "mat_concrete")
    lenses = model.part("lamp_lenses", "mat_warm_lamp")

    # Footing, flange, tapered pole.
    model.box(base, (0, 0, 0.25), (0.85, 0.85, 0.5))
    model.cylinder(structure, (0, 0, 0.5), (0, 0, 0.62), 0.30, seg=10)
    model.cylinder(structure, (0, 0, 0.62), (0, 0, HEIGHT),
                   0.14, radius2=0.085, seg=10)
    # Top cap + two crossarms.
    model.box(structure, (0, 0, HEIGHT + 0.05), (0.3, 0.3, 0.18))
    model.beam(structure, (-1.35, 0, 19.55), (1.35, 0, 19.55), 0.12)
    model.beam(structure, (0, -0.95, 19.85), (0, 0.95, 19.85), 0.12)

    down = math.radians(24.0)
    heads = [
        ((1.35, 0.0, 19.85), (math.cos(down), 0.0, -math.sin(down))),
        ((-1.35, 0.0, 19.85), (-math.cos(down), 0.0, -math.sin(down))),
        ((0.0, 0.95, 20.12), (0.0, math.cos(down), -math.sin(down))),
        ((0.0, -0.95, 20.12), (0.0, -math.cos(down), -math.sin(down))),
    ]
    for center, aim in heads:
        # Short yoke from arm to head.
        arm_z = 19.55 if abs(center[0]) > 0.1 else 19.85
        model.beam(structure, (center[0] * 0.82, center[1] * 0.82, arm_z),
                   center, 0.07)
        model.flood_head(structure, lenses, center, aim,
                         width=0.52, height=0.32, depth=0.42)

    model.origin_note = "footing base z=0, pole centred x=y=0"
    model.extra = {
        "height_m": HEIGHT + 0.3,
        "head_count": 4,
        "collider_zones": [
            {"id": "pole", "shape": "box", "center": [0, 10, 0],
             "half_extents": [0.25, 10, 0.25]},
            {"id": "base", "shape": "box", "center": [0, 0.25, 0],
             "half_extents": [0.5, 0.25, 0.5]},
        ],
    }

    out_dir.mkdir(parents=True, exist_ok=True)
    obj_path = out_dir / f"{ASSET_ID}.obj"
    mtl_path = out_dir / f"{ASSET_ID}.mtl"
    model.write_obj(obj_path)
    model.write_mtl(mtl_path)
    model.asset_json(
        out_dir / "asset.json",
        part_info=[
            {"name": "mast_structure", "material": "mat_steel_dark",
             "intended_variant": "vertexlit", "collider": "box",
             "collider_hint": "pole box + base box"},
            {"name": "mast_base", "material": "mat_concrete",
             "intended_variant": "vertexlit", "collider": "box"},
            {"name": "lamp_lenses", "material": "mat_warm_lamp",
             "intended_variant": "emissive", "emissive": 3.0,
             "tint": [1.0, 0.85, 0.62], "collider": "none",
             "halo_hint": "glow unit scaled ~2.5 m per head"},
        ],
    )
    B.write_build_report(out_dir, ASSET_ID, model, obj_path, mtl_path)
    return model


if __name__ == "__main__":
    build(parse_args())
