"""Build bv3_po2_section - concrete fence section PO-2 (Lakhman) 2.5x0.15x3.0.

T-023 exterior prop: prefabricated reinforced-concrete panel with plinth,
top cap and two end ribs; one box collider per section. Local: panel along X,
thickness Z, base y=0.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_po2_section"


def build():
    m = C.Model(ASSET_ID, "Concrete fence section PO-2 2.5x0.15x3.0",
                ["mat_concrete"])
    concrete = m.part("panel", "mat_concrete")

    m.box_bounds(concrete, -1.25, 1.25, 0.14, 2.86, -0.07, 0.07, tile=2.0)
    m.box_bounds(concrete, -1.28, 1.28, 2.86, 2.98, -0.09, 0.09, tile=2.0)
    m.box_bounds(concrete, -1.28, 1.28, 0.0, 0.14, -0.10, 0.10, tile=2.0)
    for x0, x1 in ((-1.12, -1.02), (1.02, 1.12)):
        m.box_bounds(concrete, x0, x1, 0.14, 2.86, -0.10, 0.10, tile=2.0)

    m.collider((0.0, 1.49, 0.0), (1.28, 1.49, 0.10), "po2 fence section")
    m.origin_note = "base y=0, section along X -1.25..1.25, thickness Z 0.15"
    m.placement = {"size_m": [2.56, 2.98, 0.20], "pitch_x_m": 2.5}
    m.notes = "PO-2 concrete fence section; single box collider per section."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
