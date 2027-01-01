"""Build bv3_log - fallen tree trunk 3.6 m long, 0.55 m high."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_log"


def build():
    m = C.Model(ASSET_ID, "Fallen tree trunk 3.6x0.55 m with branch stubs",
                ["mat_wood_dark", "mat_wood_grey", "mat_dirt"])
    wood = m.part("trunk", "mat_wood_dark")
    light = m.part("cut_end", "mat_wood_grey")
    dirt = m.part("ground", "mat_dirt")

    m.cylinder(wood, (-1.8, 0.28, 0.0), (1.8, 0.26, 0.0), 0.24, 0.28, seg=9,
               caps=False, tile=1.0)
    m.cylinder(light, (-1.96, 0.28, 0.0), (-1.8, 0.28, 0.0), 0.24, 0.24,
               seg=9, caps=True, tile=1.0)
    m.cylinder(light, (1.8, 0.26, 0.0), (2.02, 0.26, 0.0), 0.28, 0.2, seg=9,
               caps=True, tile=1.0)
    # branch stubs
    m.cylinder(wood, (0.4, 0.45, 0.1), (0.9, 0.95, 0.45), 0.08, 0.03, seg=5)
    m.cylinder(wood, (-0.7, 0.45, -0.05), (-1.0, 0.9, -0.5), 0.07, 0.025,
               seg=5)
    m.box_bounds(dirt, -2.0, 2.0, 0.0, 0.04, -0.45, 0.45, tile=2.0)
    m.collider((0.0, 0.28, 0.0), (1.95, 0.28, 0.32), "log")
    m.origin_note = "base y=0, along X -2..2, centred z=0"
    m.placement = {"length_m": 3.9, "height_m": 0.56}
    m.notes = "One box collider; branch stubs visual."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
