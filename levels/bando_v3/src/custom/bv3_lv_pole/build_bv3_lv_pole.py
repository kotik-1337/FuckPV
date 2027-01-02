"""Build bv3_lv_pole - concrete 10 kV / 0.4 kV line pole SV 95-2 h 9.5 m (T-023).

Tapered vibro-cast concrete pole with two steel crossarms and three dark
insulators. Placed in series along the wasteland (merged art, one collider).
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_lv_pole"


def build():
    m = C.Model(ASSET_ID, "Concrete line pole SV 95-2 h 9.5 m",
                ["mat_concrete", "mat_metal_dark"])
    conc = m.part("pole", "mat_concrete")
    metal = m.part("crossarms", "mat_metal_dark")

    m.box_bounds(conc, -0.15, 0.15, 0.0, 4.75, -0.15, 0.15, tile=2.0)
    m.box_bounds(conc, -0.11, 0.11, 4.75, 9.50, -0.11, 0.11, tile=2.0)
    m.box_bounds(metal, -0.85, 0.85, 8.85, 8.98, -0.05, 0.05, tile=1.5)
    m.box_bounds(metal, -0.55, 0.55, 8.15, 8.26, -0.05, 0.05, tile=1.5)
    for ix in (-0.70, 0.0, 0.70):
        m.box_bounds(metal, ix - 0.04, ix + 0.04, 8.98, 9.14,
                     -0.04, 0.04, tile=0.5)

    m.collider((0.0, 4.75, 0.0), (0.16, 4.75, 0.16), "lv pole")
    m.origin_note = "base y=0, pole centre x=z=0, crossarms along X"
    m.placement = {"size_m": [1.7, 9.5, 0.3], "wire_span_hint_m": 20.0}
    m.notes = "SV 95-2 concrete line pole; one box collider for the shaft."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
