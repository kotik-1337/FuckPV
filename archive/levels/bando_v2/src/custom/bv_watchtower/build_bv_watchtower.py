"""Build bv_watchtower: h14 perimeter watchtower (T-005b, Z10/L13).

4x4 m platform at z=14 on four braced legs, ladder, railed deck, small booth,
one searchlight and a red roof beacon.  Blender Z-up, base z=0.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

import bv_common as B  # noqa: E402

ASSET_ID = "bv_watchtower"
H = 14.0
HALF = 1.8

MATERIALS = {
    "mat_tower_steel": (0.34, 0.38, 0.39),
    "mat_wood_old": (0.42, 0.28, 0.15),
    "mat_booth": (0.34, 0.38, 0.31),
    "mat_cab_glass": (0.07, 0.15, 0.21),
    "mat_warm_lamp": (1.0, 0.86, 0.62),
    "mat_red_beacon": (1.0, 0.05, 0.04),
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
        "h14 braced watchtower with booth, ladder, searchlight and beacon",
        MATERIALS,
    )
    steel = model.part("tower_structure", "mat_tower_steel")
    deck = model.part("tower_deck", "mat_wood_old")
    booth = model.part("booth", "mat_booth")
    glass = model.part("booth_glass", "mat_cab_glass")
    lens = model.part("search_lens", "mat_warm_lamp")
    beacon = model.part("beacon", "mat_red_beacon")

    # Four legs.
    for sx in (-HALF, HALF):
        for sy in (-HALF, HALF):
            model.box(steel, (sx, sy, H * 0.5), (0.26, 0.26, H))
    # Belts + X braces in four 3.5 m bays.
    levels = [3.5, 7.0, 10.5, H]
    prev = 0.0
    for z in levels:
        model.beam(steel, (-HALF, -HALF, z), (HALF, -HALF, z), 0.18)
        model.beam(steel, (-HALF, HALF, z), (HALF, HALF, z), 0.18)
        model.beam(steel, (-HALF, -HALF, z), (-HALF, HALF, z), 0.18)
        model.beam(steel, (HALF, -HALF, z), (HALF, HALF, z), 0.18)
        for y in (-HALF, HALF):
            model.beam(steel, (-HALF, y, prev), (HALF, y, z), 0.12)
            model.beam(steel, (HALF, y, prev), (-HALF, y, z), 0.12)
        for x in (-HALF, HALF):
            model.beam(steel, (x, -HALF, prev), (x, HALF, z), 0.12)
            model.beam(steel, (x, HALF, prev), (x, -HALF, z), 0.12)
        prev = z

    # Deck + under beams.
    model.box(deck, (0, 0, H + 0.08), (4.2, 4.2, 0.16))
    model.beam(steel, (-HALF, 0, H - 0.15), (HALF, 0, H - 0.15), 0.22)
    model.beam(steel, (0, -HALF, H - 0.15), (0, HALF, H - 0.15), 0.22)

    # Railing around the deck (8 posts + top/mid rails).
    rail_h = 1.15
    post_z = H + 0.16 + rail_h * 0.5
    for sx in (-2.0, 0.0, 2.0):
        for sy in (-2.0, 2.0):
            if sx == 0.0:
                model.box(steel, (sx, sy, post_z), (0.08, 0.08, rail_h))
    for sy in (-2.0, 2.0):
        for sx in (-2.0, 2.0):
            model.box(steel, (sx, sy, post_z), (0.08, 0.08, rail_h))
    for y in (-2.0, 2.0):
        model.box(steel, (0, y, H + 1.31), (4.1, 0.08, 0.08))
        model.box(steel, (0, y, H + 0.75), (4.1, 0.06, 0.06))
    for x in (-2.0, 2.0):
        model.box(steel, (x, 0, H + 1.31), (0.08, 4.1, 0.08))
        model.box(steel, (x, 0, H + 0.75), (0.06, 4.1, 0.06))

    # Ladder on the -Y face, rails + rungs.
    ly = -2.08
    model.box(steel, (-0.28, ly, 7.4), (0.07, 0.07, 14.6))
    model.box(steel, (0.28, ly, 7.4), (0.07, 0.07, 14.6))
    z = 0.5
    while z < 14.4:
        model.box(steel, (0, ly, z), (0.62, 0.06, 0.06))
        z += 0.45

    # Booth.
    booth_z = H + 0.16 + 1.1
    model.box(booth, (0, 0.35, booth_z), (2.4, 2.1, 2.2))
    model.box(booth, (0, 0.35, booth_z + 1.16), (2.7, 2.4, 0.14))
    # Windows: front -Y and both sides.
    model.box(glass, (0, 0.35 - 1.06, booth_z + 0.35), (1.8, 0.05, 0.7))
    model.box(glass, (-1.21, 0.35, booth_z + 0.35), (0.05, 1.2, 0.7))
    model.box(glass, (1.21, 0.35, booth_z + 0.35), (0.05, 1.2, 0.7))

    # Searchlight on the +X/+Y deck corner.
    head_center = (1.55, 1.55, H + 0.55)
    model.cylinder(steel, (1.55, 1.55, H + 0.16),
                   (1.55, 1.55, H + 0.45), 0.12, seg=8)
    aim = B.vnorm((0.7, 0.7, -0.35))
    model.flood_head(steel, lens, head_center, aim,
                     width=0.55, height=0.4, depth=0.5)

    # Red beacon on booth roof.
    model.cylinder(beacon, (0, 0.35, booth_z + 1.23),
                   (0, 0.35, booth_z + 1.42), 0.05, seg=6)
    model.sphere(beacon, (0, 0.35, booth_z + 1.55), 0.15, seg=8, rings=4)

    model.origin_note = "leg bases z=0; platform centred x=y=0 at z=14"
    model.extra = {
        "platform_height_m": H,
        "platform_size_m": [4.2, 4.2],
        "collider_zones": [
            {"id": "legs", "shape": "4 boxes at x/y=+/-1.8",
             "half_extents": [0.2, 7, 0.2]},
            {"id": "platform", "shape": "box", "center": [0, 14.1, 0],
             "half_extents": [2.1, 0.2, 2.1]},
            {"id": "booth", "shape": "box",
             "center": [0, booth_z, 0.35], "half_extents": [1.25, 1.2, 1.1]},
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
            {"name": "tower_structure", "material": "mat_tower_steel",
             "intended_variant": "vertexlit", "collider": "see collider_zones"},
            {"name": "tower_deck", "material": "mat_wood_old",
             "intended_variant": "vertexlit", "collider": "box"},
            {"name": "booth", "material": "mat_booth",
             "intended_variant": "vertexlit", "collider": "box"},
            {"name": "booth_glass", "material": "mat_cab_glass",
             "intended_variant": "vertexlit", "collider": "none"},
            {"name": "search_lens", "material": "mat_warm_lamp",
             "intended_variant": "emissive", "emissive": 3.0,
             "tint": [1.0, 0.85, 0.62], "collider": "none"},
            {"name": "beacon", "material": "mat_red_beacon",
             "intended_variant": "emissive", "emissive": 4.0,
             "tint": [1.0, 0.05, 0.05], "blink_hz": 1, "collider": "none"},
        ],
    )
    B.write_build_report(out_dir, ASSET_ID, model, obj_path, mtl_path)
    return model


if __name__ == "__main__":
    build(parse_args())
