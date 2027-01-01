"""Build bv3_street_lamp - sodium HPS street lamp h=9 m, console 1.5 m."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_street_lamp"
H = 9.0


def build():
    m = C.Model(ASSET_ID, "Sodium street lamp h=9 m with 1.5 m console and HPS lens",
                ["mat_concrete", "mat_metal", "mat_metal_dark", "mat_rust",
                 "mat_sodium_lamp"])
    base = m.part("base", "mat_concrete")
    pole = m.part("pole", "mat_metal")
    arm = m.part("console", "mat_metal")
    head = m.part("head", "mat_metal_dark")
    rust = m.part("rust", "mat_rust")
    lens = m.part("lens", "mat_sodium_lamp")

    m.box_bounds(base, -0.25, 0.25, 0.0, 0.7, -0.25, 0.25)
    m.box_bounds(rust, -0.2, 0.2, 0.7, 0.95, -0.2, 0.2)
    m.cylinder(pole, (0, 0.95, 0), (0, H - 0.2, 0), 0.12, 0.07, seg=8,
               caps=True, tile=2.0)
    # console arm 1.5 m toward +X with slight rise
    m.beam(arm, (0.0, H - 0.55, 0.0), (1.5, H - 0.1, 0.0), 0.08)
    m.beam(arm, (0.0, H - 1.0, 0.0), (0.85, H - 0.35, 0.0), 0.05)
    # lamp head housing + bottom lens
    m.box_bounds(head, 1.35, 2.05, H - 0.22, H, -0.16, 0.16)
    m.box_bounds(head, 1.25, 1.45, H - 0.34, H - 0.2, -0.18, 0.18)
    m.box_bounds(lens, 1.48, 1.95, H - 0.26, H - 0.21, -0.12, 0.12)
    m.collider((0.0, H * 0.5, 0.0), (0.22, H * 0.5, 0.22), "lamp pole")
    m.collider((0.0, 0.35, 0.0), (0.25, 0.35, 0.25), "lamp base")
    m.origin_note = "base y=0, pole at x=z=0; console toward +X"
    m.placement = {"height_m": H, "console_m": 1.5,
                   "lamp_head": [1.7, H - 0.115, 0.0],
                   "lens_material": "mat_sodium_lamp"}
    m.notes = ("Lamp lens is emissive (2.0); add glow_warm card in T-012 at "
               "head (>=1.5 m from any sign).")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
