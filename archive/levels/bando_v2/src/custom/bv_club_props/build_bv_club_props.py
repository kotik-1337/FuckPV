"""Build bv_club_props: Z01 club-yard prop set (T-005b).

One OBJ container holding SIX independently placeable props.  Every prop is
modelled in its own local frame (base z=0, centred on its pole/centre) and
uses prop-prefixed groups, so the importer emits one .mtmesh per group and
T-006 places a prop's groups with one shared transform:

  barrel_stove (+barrel_fire), workbench (+workbench_frame) + toolbox,
  flagpole (+flag), antenna_mast (+antenna_beacon), bench, table.

All geometry is simple boxes/cylinders/tubes for the 2000-2005 retro budget.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

import bv_common as B  # noqa: E402

ASSET_ID = "bv_club_props"

MATERIALS = {
    "mat_rust": (0.52, 0.22, 0.09),
    "mat_fire_orange": (1.0, 0.38, 0.08),
    "mat_wood_old": (0.43, 0.28, 0.15),
    "mat_steel_dark": (0.20, 0.22, 0.25),
    "mat_toolbox_red": (0.72, 0.10, 0.08),
    "mat_flag_red": (0.78, 0.12, 0.10),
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


def build_barrel(model):
    body = model.part("barrel_stove", "mat_rust")
    fire = model.part("barrel_fire", "mat_fire_orange")
    # 200 L barrel body + rolled bands.
    model.cylinder(body, (0, 0, 0.06), (0, 0, 0.95), 0.32, seg=12)
    for z0, z1 in ((0.16, 0.22), (0.78, 0.84), (0.92, 0.98)):
        model.cylinder(body, (0, 0, z0), (0, 0, z1), 0.345, seg=12, caps=False)
    # Stove pipe offset to one side.
    model.cylinder(body, (0.16, 0, 0.95), (0.16, 0, 1.75), 0.07, seg=8)
    model.cylinder(body, (0.16, 0, 1.72), (0.16, 0, 1.80), 0.09, seg=8)
    # Glowing firebox opening on the -Y face.
    model.box(fire, (0, -0.325, 0.45), (0.30, 0.05, 0.26))
    model.box(fire, (0, -0.33, 0.45), (0.16, 0.04, 0.12))


def build_workbench(model):
    wood = model.part("workbench", "mat_wood_old")
    frame = model.part("workbench_frame", "mat_steel_dark")
    toolbox = model.part("toolbox", "mat_toolbox_red")
    # Top + lower shelf.
    model.box(wood, (0, 0, 0.92), (2.0, 0.85, 0.12))
    model.box(wood, (0, 0, 0.28), (1.7, 0.7, 0.08))
    for sx in (-0.88, 0.88):
        for sy in (-0.32, 0.32):
            model.box(frame, (sx, sy, 0.43), (0.12, 0.12, 0.86))
    # Toolbox + handle on the top.
    model.box(toolbox, (0.45, 0, 1.11), (0.55, 0.30, 0.26))
    model.box(toolbox, (0.45, 0, 1.27), (0.22, 0.07, 0.06))
    model.box(toolbox, (0.45, -0.16, 1.11), (0.10, 0.03, 0.08))


def build_flagpole(model):
    pole = model.part("flagpole", "mat_steel_dark")
    flag = model.part("flag", "mat_flag_red")
    model.cylinder(pole, (0, 0, 0.0), (0, 0, 0.14), 0.20, seg=10)
    model.cylinder(pole, (0, 0, 0.14), (0, 0, 8.0),
                   0.07, radius2=0.045, seg=10)
    model.sphere(pole, (0, 0, 8.05), 0.09, seg=8, rings=3)
    # Wavy cloth strip, 6 x 3 cells.
    cols, rows = 6, 3
    x0, x1 = 0.06, 1.45
    z0, z1 = 7.15, 7.85

    def fp(ix, iz):
        u = ix / cols
        v = iz / rows
        x = x0 + (x1 - x0) * u
        z = z0 + (z1 - z0) * v - 0.10 * u * u  # slight droop
        y = 0.10 * math.sin(u * math.pi * 3.0) * u
        return (x, y, z)

    for ix in range(cols):
        for iz in range(rows):
            q0 = fp(ix, iz)
            q1 = fp(ix + 1, iz)
            q2 = fp(ix + 1, iz + 1)
            q3 = fp(ix, iz + 1)
            flag.add_quad(q0, q1, q2, q3)


def build_antenna(model):
    mast = model.part("antenna_mast", "mat_steel_dark")
    beacon = model.part("antenna_beacon", "mat_red_beacon")
    model.box(mast, (0, 0, 0.04), (0.5, 0.5, 0.08))
    model.cylinder(mast, (0, 0, 0.08), (0, 0, 16.0),
                   0.085, radius2=0.045, seg=8)
    model.beam(mast, (-1.1, 0, 12.5), (1.1, 0, 12.5), 0.06)
    model.beam(mast, (0, -0.75, 14.2), (0, 0.75, 14.2), 0.06)
    # Small side boxes (radio units).
    model.box(mast, (0.18, 0, 10.6), (0.22, 0.16, 0.5))
    model.box(mast, (-0.16, 0, 11.4), (0.18, 0.14, 0.4))
    model.cylinder(beacon, (0, 0, 16.0), (0, 0, 16.25), 0.05, seg=6)
    model.sphere(beacon, (0, 0, 16.38), 0.14, seg=8, rings=4)


def build_bench(model):
    wood = model.part("bench", "mat_wood_old")
    model.box(wood, (0, 0, 0.45), (1.9, 0.45, 0.09))
    model.box(wood, (0, 0.20, 0.78), (1.9, 0.08, 0.55))
    for sx in (-0.8, 0.8):
        for sy in (-0.16, 0.16):
            model.box(wood, (sx, sy, 0.225), (0.10, 0.10, 0.45))
    # Back supports.
    for sx in (-0.8, 0.8):
        model.box(wood, (sx, 0.20, 0.62), (0.08, 0.08, 0.5))


def build_table(model):
    wood = model.part("table", "mat_wood_old")
    model.box(wood, (0, 0, 0.76), (1.5, 0.85, 0.09))
    for sx in (-0.65, 0.65):
        for sy in (-0.33, 0.33):
            model.box(wood, (sx, sy, 0.36), (0.10, 0.10, 0.72))


def build(out_dir: Path):
    model = B.Model(
        ASSET_ID,
        "Z01 club-yard props: stove, bench+toolbox, flag, antenna, bench, table",
        MATERIALS,
    )
    build_barrel(model)
    build_workbench(model)
    build_flagpole(model)
    build_antenna(model)
    build_bench(model)
    build_table(model)

    model.origin_note = (
        "each prop group set has its own base origin; the six props overlap "
        "at the OBJ origin by design and are split into independent meshes"
    )
    model.extra = {
        "props": [
            {"id": "barrel_stove", "groups": ["barrel_stove", "barrel_fire"],
             "collider": "cylinder/box ~0.4 x 1.0", "zone": "Z01"},
            {"id": "workbench",
             "groups": ["workbench", "workbench_frame", "toolbox"],
             "collider": "one box over tabletop", "zone": "Z01"},
            {"id": "flagpole", "groups": ["flagpole", "flag"],
             "collider": "thin box/cylinder", "zone": "Z01"},
            {"id": "antenna", "groups": ["antenna_mast", "antenna_beacon"],
             "collider": "thin box; place on club container roof",
             "zone": "Z01"},
            {"id": "bench", "groups": ["bench"],
             "collider": "one box", "zone": "Z01"},
            {"id": "table", "groups": ["table"],
             "collider": "one box", "zone": "Z01"},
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
            {"name": "barrel_stove", "material": "mat_rust",
             "intended_variant": "vertexlit", "collider": "box"},
            {"name": "barrel_fire", "material": "mat_fire_orange",
             "intended_variant": "emissive", "emissive": 2.5,
             "tint": [1.0, 0.4, 0.1], "collider": "none",
             "halo_hint": "glow unit ~1.4 m (L15)"},
            {"name": "workbench", "material": "mat_wood_old",
             "intended_variant": "vertexlit", "collider": "box"},
            {"name": "workbench_frame", "material": "mat_steel_dark",
             "intended_variant": "vertexlit", "collider": "none"},
            {"name": "toolbox", "material": "mat_toolbox_red",
             "intended_variant": "vertexlit", "collider": "none"},
            {"name": "flagpole", "material": "mat_steel_dark",
             "intended_variant": "vertexlit", "collider": "box"},
            {"name": "flag", "material": "mat_flag_red",
             "intended_variant": "vertexlit", "collider": "none",
             "twosided": True},
            {"name": "antenna_mast", "material": "mat_steel_dark",
             "intended_variant": "vertexlit", "collider": "box"},
            {"name": "antenna_beacon", "material": "mat_red_beacon",
             "intended_variant": "emissive", "emissive": 4.0,
             "tint": [1.0, 0.05, 0.05], "blink_hz": 1, "collider": "none"},
            {"name": "bench", "material": "mat_wood_old",
             "intended_variant": "vertexlit", "collider": "box"},
            {"name": "table", "material": "mat_wood_old",
             "intended_variant": "vertexlit", "collider": "box"},
        ],
    )
    B.write_build_report(out_dir, ASSET_ID, model, obj_path, mtl_path)
    return model


if __name__ == "__main__":
    build(parse_args())
