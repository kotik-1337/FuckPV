"""Build bv3_glass_block_section - glass-block wall panel 2.0x2.0x0.08 (T-023)."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_glass_block_section"


def build():
    m = C.Model(ASSET_ID, "Glass-block wall section 2.0x2.0 m",
                ["mat_glass_blocks"])
    glass = m.part("glass", "mat_glass_blocks")
    m.box_bounds(glass, -1.0, 1.0, 0.0, 2.0, -0.04, 0.04, tile=2.0)
    m.collider((0.0, 1.0, 0.0), (1.0, 1.0, 0.05), "glass block panel")
    m.origin_note = "base y=0, panel along X -1..1, thickness Z 0.08"
    m.placement = {"size_m": [2.0, 2.0, 0.08]}
    m.notes = "Glass-block wall section (2 m tile texture), one box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
