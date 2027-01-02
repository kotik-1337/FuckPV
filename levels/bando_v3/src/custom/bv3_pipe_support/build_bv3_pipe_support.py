"""Build bv3_pipe_support - T-shaped technological estacade support (T-023).

Concrete column 0.4x0.4 m, h 5.25 m, with a 2.9 m traverse and steel bearing
pads; colliders hug footing, column and traverse. Local: traverse along X.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_pipe_support"


def build():
    m = C.Model(ASSET_ID, "T-shaped pipe rack support h 5.3 m",
                ["mat_concrete", "mat_metal_dark"])
    conc = m.part("concrete", "mat_concrete")
    metal = m.part("metal", "mat_metal_dark")

    m.box_bounds(conc, -0.45, 0.45, 0.0, 0.25, -0.45, 0.45, tile=2.0)
    m.box_bounds(conc, -0.20, 0.20, 0.25, 4.90, -0.20, 0.20, tile=2.0)
    m.box_bounds(conc, -1.45, 1.45, 4.90, 5.25, -0.20, 0.20, tile=2.0)
    for x0, x1 in ((-1.35, -1.00), (1.00, 1.35)):
        m.box_bounds(metal, x0, x1, 5.25, 5.31, -0.17, 0.17, tile=1.5)

    m.collider((0.0, 0.125, 0.0), (0.45, 0.125, 0.45), "support footing")
    m.collider((0.0, 2.575, 0.0), (0.20, 2.325, 0.20), "support column")
    m.collider((0.0, 5.075, 0.0), (1.45, 0.175, 0.20), "support traverse")
    m.origin_note = "base y=0, traverse along X -1.45..1.45, h 5.31"
    m.placement = {"size_m": [2.9, 5.31, 0.9], "traverse_y": 5.08}
    m.notes = "T-shaped estacade support; 3 box colliders by visible geometry."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
