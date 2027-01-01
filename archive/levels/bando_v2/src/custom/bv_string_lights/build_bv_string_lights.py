"""Build bv_string_lights: yard festoon between two h7 poles (T-005b, Z01/L02).

8 parallel sagging cables on crossarms, 120 low-poly bulbs merged into ONE
``bulbs`` mesh and ONE ``halo_quads`` mesh (one crossed card per bulb).

Frame: Blender Z-up.  Poles at x = +/-9, cables run along X, crossarms along Y.
Lowest bulb is ~5.8 m high, preserving the >=5 m flight clearance.
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

import bv_common as B  # noqa: E402

ASSET_ID = "bv_string_lights"

POLE_X = 9.0
POLE_H = 7.0
ARM_Z = 6.62
ARM_HALF = 3.2
CABLE_Y = [-2.8 + 0.8 * i for i in range(8)]  # 8 cables, -2.8 .. +2.8
SAG = 0.72
SPANS = 12
BULBS_PER_CABLE = 15
BULB_R = 0.045          # O 0.09 m
BULB_DROP = 0.085
HALO_SIZE = 0.55

MATERIALS = {
    "mat_steel_dark": (0.20, 0.22, 0.25),
    "mat_concrete": (0.50, 0.49, 0.45),
    "mat_cable_dark": (0.07, 0.07, 0.08),
    "mat_warm_bulb": (1.0, 0.66, 0.34),
    "mat_halo_warm": (1.0, 0.74, 0.42),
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


def cable_point(y, t):
    """Point on the parabolic cable (t 0..1 between the two crossarms)."""
    x = -POLE_X + 2.0 * POLE_X * t
    z = ARM_Z - SAG * 4.0 * t * (1.0 - t)
    return (x, y, z)


def build(out_dir: Path):
    model = B.Model(
        ASSET_ID,
        "Yard festoon: 2 poles, 8 cables, 120 bulbs, merged halo cards",
        MATERIALS,
    )
    model.origin_note = (
        "poles at x=+/-9, base z=0; X/Y centred on 0; cables along X"
    )
    model.extra = {
        "placement": "single prop set centred between the two poles",
        "clearance_m": 5.78,
        "bulb_count": len(CABLE_Y) * BULBS_PER_CABLE,
        "halo_count": len(CABLE_Y) * BULBS_PER_CABLE,
    }

    poles = model.part("poles", "mat_steel_dark")
    feet = model.part("pole_footings", "mat_concrete")
    cables = model.part("cables", "mat_cable_dark")
    bulbs = model.part("bulbs", "mat_warm_bulb")
    halos = model.part("halo_quads", "mat_halo_warm")

    for sx in (-POLE_X, POLE_X):
        # Concrete footing + steel base flange + tapered pole.
        model.box(feet, (sx, 0.0, 0.15), (0.55, 0.55, 0.30))
        model.cylinder(poles, (sx, 0.0, 0.30), (sx, 0.0, 0.40),
                       0.24, seg=10)
        model.cylinder(poles, (sx, 0.0, 0.40), (sx, 0.0, POLE_H),
                       0.085, radius2=0.060, seg=8)
        # Crossarm along Y and two short diagonal braces.
        model.beam(poles, (sx, -ARM_HALF, ARM_Z), (sx, ARM_HALF, ARM_Z), 0.11)
        model.beam(poles, (sx, 0.0, ARM_Z - 0.55),
                   (sx, -ARM_HALF + 0.25, ARM_Z), 0.06)
        model.beam(poles, (sx, 0.0, ARM_Z - 0.55),
                   (sx, ARM_HALF - 0.25, ARM_Z), 0.06)

    bulb_count = 0
    for y in CABLE_Y:
        path = [cable_point(y, j / SPANS) for j in range(SPANS + 1)]
        model.tube(cables, path, 0.022, seg=4)
        for k in range(BULBS_PER_CABLE):
            t = (k + 0.5) / BULBS_PER_CABLE
            cx, cy, cz = cable_point(y, t)
            bz = cz - BULB_DROP
            model.sphere(bulbs, (cx, cy, bz), BULB_R, seg=6, rings=3)
            model.cross_card(halos, (cx, cy, bz), HALO_SIZE)
            bulb_count += 1

    assert bulb_count == 120, bulb_count

    out_dir.mkdir(parents=True, exist_ok=True)
    obj_path = out_dir / f"{ASSET_ID}.obj"
    mtl_path = out_dir / f"{ASSET_ID}.mtl"
    model.write_obj(obj_path)
    model.write_mtl(mtl_path)
    model.asset_json(
        out_dir / "asset.json",
        part_info=[
            {"name": "poles", "material": "mat_steel_dark",
             "intended_variant": "vertexlit", "collider": "box",
             "collider_hint": "two thin boxes around x=+/-9 poles",
             "note": "poles, flanges, crossarms and braces"},
            {"name": "pole_footings", "material": "mat_concrete",
             "intended_variant": "vertexlit", "collider": "box"},
            {"name": "cables", "material": "mat_cable_dark",
             "intended_variant": "vertexlit", "collider": "none",
             "note": "thin sagging tubes; never collide"},
            {"name": "bulbs", "material": "mat_warm_bulb",
             "intended_variant": "emissive", "emissive": 2.5,
             "tint": [1.0, 0.62, 0.32], "collider": "none",
             "note": "120 spheres merged; one draw call"},
            {"name": "halo_quads", "material": "mat_halo_warm",
             "intended_variant": "glow", "tint": [1.0, 0.62, 0.32],
             "collider": "none", "twosided": True,
             "note": "120 crossed cards, UV 0..1, radial T19 texture"},
        ],
    )
    B.write_build_report(out_dir, ASSET_ID, model, obj_path, mtl_path,
                         {"bulb_count": bulb_count})
    return model


if __name__ == "__main__":
    build(parse_args())
