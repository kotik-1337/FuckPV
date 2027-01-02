"""Build bv3_stele - factory entrance stele 6x0.6x2.4 on pedestal 8x2x0.8.

Concrete pedestal + stele slab (brick-trimmed) with lit sign
"ЗАВОД „ВОСХОД“" on both faces, low flower-bed kerb.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_stele"


def build():
    m = C.Model(ASSET_ID, "Factory stele ЗАВОД ВОСХОД 6x2.4 on 8x2x0.8 pedestal",
                ["mat_concrete", "mat_concrete_dark", "mat_concrete_light",
                 "mat_brick", "mat_sign_dark", "mat_sign_white_lit",
                 "mat_sign_yellow"])
    pedestal = m.part("pedestal", "mat_concrete_dark")
    pedestal_top = m.part("pedestal_top", "mat_concrete_light")
    slab = m.part("stele_slab", "mat_concrete")
    trim = m.part("stele_trim", "mat_brick")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_lit = m.part("signs_lit", "mat_sign_white_lit")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    # pedestal 8 x 2 x 0.8
    m.box_bounds(pedestal, -4.0, 4.0, 0.0, 0.7, -1.0, 1.0)
    m.box_bounds(pedestal_top, -4.08, 4.08, 0.7, 0.8, -1.08, 1.08)
    m.collider((0.0, 0.4, 0.0), (4.0, 0.4, 1.0), "stele pedestal")
    # stele slab 6 x 0.6 x 2.4 (y 0.8..3.2)
    m.box_bounds(slab, -3.0, 3.0, 0.8, 3.2, -0.3, 0.3)
    m.box_bounds(trim, -3.15, 3.15, 3.2, 3.38, -0.36, 0.36)
    m.box_bounds(trim, -3.12, 3.12, 0.8, 0.95, -0.34, 0.34)
    m.collider((0.0, 2.0, 0.0), (3.0, 1.2, 0.3), "stele slab")
    # lit signs both faces
    m.sign(signs_dark, signs_lit, "ЗАВОД „ВОСХОД“", (0.0, 2.2, 0.36),
           5.4, 1.2, yaw=0, thickness=0.08, text_offset=0.02, font="russo")
    m.sign(signs_dark, signs_lit, "ЗАВОД „ВОСХОД“", (0.0, 2.2, -0.36),
           5.4, 1.2, yaw=180, thickness=0.08, text_offset=0.02,
           font="russo")
    m.sign(signs_dark, signs_yellow, "ОСНОВАН В 1932 ГОДУ", (0.0, 3.05, 0.36),
           3.0, 0.38, yaw=0, thickness=0.04, text_offset=0.02)
    m.sign(signs_dark, signs_yellow, "ОСНОВАН В 1932 ГОДУ", (0.0, 3.05, -0.36),
           3.0, 0.38, yaw=180, thickness=0.04, text_offset=0.02)

    m.origin_note = "base y=0, centred x=z=0; main faces on +-Z"
    m.placement = {"pedestal_m": [8.0, 0.8, 2.0], "slab_m": [6.0, 2.4, 0.6],
                   "total_height_m": 3.38}
    m.notes = "Lit lettering (emissive 0.95, no halo)."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
