"""Build bv_glow_cross_unit: reusable 1x1 crossed glow planes (T-005b).

Two crossed vertical quads with full 0..1 UVs for the future radial halo
texture (T19).  T-006 instances this mesh as a prop, scales it per light
source and assigns the ``glow`` variant + tint.  The unit is centred on the
origin (not base-at-zero) because it is always placed at a light position.

Run:
  blender --background --factory-startup --python \
      levels/bando_v2/src/custom/bv_glow_cross_unit/build_bv_glow_cross_unit.py
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
CUSTOM_DIR = HERE.parent
sys.path.insert(0, str(CUSTOM_DIR))

import bv_common as B  # noqa: E402

ASSET_ID = "bv_glow_cross_unit"

MATERIALS = {
    # White card: T-006 supplies the real tint and the radial glow texture.
    "mat_glow_card": (1.0, 0.92, 0.78),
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
        "Reusable crossed glow/halo card unit (1 m)",
        MATERIALS,
    )
    model.origin_note = "centred on origin (cards span -0.5..+0.5 m)"
    model.extra = {
        "usage": "Instance per light source; scale uniformly to halo diameter.",
        "twosided_required": True,
        "uv": "each quad maps the full radial texture over 0..1",
    }
    card = model.part("glow_cross", "mat_glow_card")
    model.cross_card(card, (0.0, 0.0, 0.0), 1.0)

    out_dir.mkdir(parents=True, exist_ok=True)
    obj_path = out_dir / f"{ASSET_ID}.obj"
    mtl_path = out_dir / f"{ASSET_ID}.mtl"
    model.write_obj(obj_path)
    model.write_mtl(mtl_path)
    model.asset_json(
        out_dir / "asset.json",
        part_info=[{
            "name": "glow_cross",
            "material": "mat_glow_card",
            "intended_variant": "glow",
            "collider": "none",
            "twosided": True,
            "note": "Two crossed quads; scale via prop scale; tint per light color.",
        }],
    )
    B.write_build_report(out_dir, ASSET_ID, model, obj_path, mtl_path)
    return model


if __name__ == "__main__":
    build(parse_args())
