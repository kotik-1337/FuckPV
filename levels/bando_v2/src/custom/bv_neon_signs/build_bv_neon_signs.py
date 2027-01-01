"""Build bv_neon_signs: NODE-9, SHOP-03 and OPEN neon signs (T-005b, Z01/Z03).

One OBJ is an authoring container: every sign is modelled in its OWN local
frame (bottom edge z=0, centred x=0, panel in the XZ plane) and the groups are
sign-prefixed, e.g. ``node9_panel`` / ``node9_text`` / ``node9_tube``.  The
importer turns every group into its own ``.mtmesh``; T-006 places the three
groups of one sign with the same transform (see asset.json ``signs``).

Neon tubes are real low-poly cylinders + corner spheres; lettering is Bfont
text converted to a mesh (ASCII only).
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

import bv_common as B  # noqa: E402

ASSET_ID = "bv_neon_signs"

MATERIALS = {
    "mat_sign_housing": (0.055, 0.065, 0.10),
    "mat_neon_magenta": (1.0, 0.12, 0.55),
    "mat_neon_cyan": (0.20, 0.90, 1.0),
    "mat_neon_warm": (1.0, 0.74, 0.32),
}

# key, text, width, height, text material, tube material, accent underline
SIGNS = [
    {
        "key": "node9", "label": "NODE-9", "w": 6.0, "h": 1.6,
        "text_mat": "mat_neon_magenta", "tube_mat": "mat_neon_cyan",
        "text_w": 4.9, "text_h": 0.82, "underline": True,
        "zone": "Z01 club container south wall, y ~5.2",
    },
    {
        "key": "shop03", "label": "SHOP-03", "w": 4.0, "h": 1.2,
        "text_mat": "mat_neon_cyan", "tube_mat": "mat_neon_magenta",
        "text_w": 3.3, "text_h": 0.60, "underline": True,
        "zone": "Z03 Hangar B / East Shop entrance",
    },
    {
        "key": "open", "label": "OPEN", "w": 1.6, "h": 0.8,
        "text_mat": "mat_neon_warm", "tube_mat": "mat_neon_magenta",
        "text_w": 1.15, "text_h": 0.42, "underline": False,
        "zone": "Z01 club yard kiosk/door",
    },
]

TUBE_R = 0.035
TUBE_SEG = 6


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


def build_sign(model, spec):
    key = spec["key"]
    w, h = spec["w"], spec["h"]
    housing = model.part(f"{key}_panel", "mat_sign_housing")
    text_part = model.part(f"{key}_text", spec["text_mat"])
    tube_part = model.part(f"{key}_tube", spec["tube_mat"])

    # Backing panel + proud frame bars (same housing material).
    model.box(housing, (0.0, 0.0, h * 0.5), (w, 0.16, h))
    fx = w * 0.5 - 0.07
    fz = h - 0.07
    model.box(housing, (-fx, -0.02, h * 0.5), (0.12, 0.20, h))
    model.box(housing, (fx, -0.02, h * 0.5), (0.12, 0.20, h))
    model.box(housing, (0.0, -0.02, 0.07), (w, 0.20, 0.12))
    model.box(housing, (0.0, -0.02, fz), (w, 0.20, 0.12))

    # Lettering, centred slightly above mid to leave room for the accent line.
    text_z = h * (0.56 if spec["underline"] else 0.52)
    model.add_text(
        text_part, spec["label"],
        center=(0.0, -0.135, text_z),
        max_width=spec["text_w"], max_height=spec["text_h"],
        extrude=0.02, resolution=3,
    )

    # Neon rounded rectangle just inside the frame (4 runs + 4 joint spheres).
    x0, x1 = -w * 0.5 + 0.20, w * 0.5 - 0.20
    z0, z1 = 0.20, h - 0.20
    y = -0.17
    runs = [
        ((x0, y, z0), (x1, y, z0)),
        ((x1, y, z0), (x1, y, z1)),
        ((x1, y, z1), (x0, y, z1)),
        ((x0, y, z1), (x0, y, z0)),
    ]
    for a, b in runs:
        model.cylinder(tube_part, a, b, TUBE_R, seg=TUBE_SEG, caps=False)
    for cx, cz in ((x0, z0), (x1, z0), (x1, z1), (x0, z1)):
        model.sphere(tube_part, (cx, y, cz), TUBE_R * 1.25,
                     seg=TUBE_SEG, rings=3)

    if spec["underline"]:
        uw = w * 0.42
        uz = 0.20 + (h - 0.40) * 0.16
        model.cylinder(tube_part, (-uw * 0.5, y, uz), (uw * 0.5, y, uz),
                       TUBE_R * 0.9, seg=TUBE_SEG, caps=False)


def build(out_dir: Path):
    model = B.Model(
        ASSET_ID,
        "Three procedural neon signs: NODE-9, SHOP-03, OPEN",
        MATERIALS,
    )
    model.origin_note = (
        "each sign group set has its own frame: bottom edge z=0, x centred; "
        "the three signs overlap at the OBJ origin by design"
    )
    signs_meta = []
    for spec in SIGNS:
        build_sign(model, spec)
        signs_meta.append({
            "id": spec["key"],
            "text": spec["label"],
            "size_m": [spec["w"], spec["h"]],
            "zone": spec["zone"],
            "groups": [
                f"{spec['key']}_panel",
                f"{spec['key']}_text",
                f"{spec['key']}_tube",
            ],
            "shared_transform": True,
            "text_material": spec["text_mat"],
            "tube_material": spec["tube_mat"],
        })
    model.extra = {
        "signs": signs_meta,
        "placement_note": (
            "Place the panel/text/tube groups of one sign with one identical "
            "transform; signs are wall-mounted, bottom edge at target height."
        ),
    }

    out_dir.mkdir(parents=True, exist_ok=True)
    obj_path = out_dir / f"{ASSET_ID}.obj"
    mtl_path = out_dir / f"{ASSET_ID}.mtl"
    model.write_obj(obj_path)
    model.write_mtl(mtl_path)

    part_info = []
    for spec in SIGNS:
        k = spec["key"]
        part_info += [
            {"name": f"{k}_panel", "material": "mat_sign_housing",
             "intended_variant": "vertexlit", "collider": "box",
             "collider_hint": "one thin box per sign panel"},
            {"name": f"{k}_text", "material": spec["text_mat"],
             "intended_variant": "emissive", "emissive": 4.0,
             "collider": "none",
             "tint": _tint(spec["text_mat"])},
            {"name": f"{k}_tube", "material": spec["tube_mat"],
             "intended_variant": "emissive", "emissive": 4.0,
             "collider": "none",
             "tint": _tint(spec["tube_mat"]),
             "halo_hint": "use bv_glow_cross_unit scaled to sign halo size"},
        ]
    model.asset_json(out_dir / "asset.json", part_info=part_info)
    B.write_build_report(out_dir, ASSET_ID, model, obj_path, mtl_path)
    return model


def _tint(mat_name):
    return {
        "mat_neon_magenta": [1.0, 0.12, 0.55],
        "mat_neon_cyan": [0.2, 0.9, 1.0],
        "mat_neon_warm": [1.0, 0.72, 0.3],
    }[mat_name]


if __name__ == "__main__":
    build(parse_args())
