"""Build bv3_stump - tree stump with roots (0.8 m high)."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_stump"


def build():
    m = C.Model(ASSET_ID, "Tree stump D0.78x0.75 with roots",
                ["mat_wood_dark", "mat_wood_grey", "mat_dirt"])
    wood = m.part("stump", "mat_wood_dark")
    light = m.part("cut_top", "mat_wood_grey")
    dirt = m.part("roots_dirt", "mat_dirt")

    m.cylinder(wood, (0.0, 0.0, 0.0), (0.0, 0.68, 0.0), 0.4, 0.34, seg=10,
               caps=False, tile=1.0)
    m.cylinder(light, (0.0, 0.68, 0.0), (0.0, 0.75, 0.0), 0.34, 0.31, seg=10,
               caps=True, tile=1.0)
    # roots
    for k in range(5):
        a = 2.0 * 3.14159 * k / 5 + 0.2
        ex, ez = 0.78 * __import__("math").cos(a), 0.78 * __import__("math").sin(a)
        m.beam(wood, (0.18 * __import__("math").cos(a), 0.35, 0.18 * __import__("math").sin(a)),
               (ex, 0.05, ez), 0.13, 0.09)
    m.box_bounds(dirt, -0.65, 0.65, 0.0, 0.06, -0.65, 0.65, tile=2.0)
    m.collider((0.0, 0.38, 0.0), (0.42, 0.38, 0.42), "stump")
    m.origin_note = "base y=0, centred x/z"
    m.placement = {"height_m": 0.75, "diameter_m": 0.8}
    m.notes = "One box collider; roots visual."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
