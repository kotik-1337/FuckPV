"""Build bv3_brick_pile - heap of broken brick 7x5x2.2 with loose bricks."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_brick_pile"


def build():
    m = C.Model(ASSET_ID, "Heap of broken brick and rubble 7x5x2.2",
                ["mat_brick", "mat_brick_soot", "mat_brick_light",
                 "mat_concrete_dark", "mat_dirt"])
    brick = m.part("heap_brick", "mat_brick")
    soot = m.part("heap_soot", "mat_brick_soot")
    light = m.part("heap_light", "mat_brick_light")
    base = m.part("base_rubble", "mat_concrete_dark")
    loose = m.part("loose_bricks", "mat_brick")

    # stepped heap pyramid 7x5 -> 5.5x3.5 -> 3.8x2.2 -> 2.2x1.4 -> 1.0x0.7
    layers = ((7.0, 5.0, 0.0, 0.55, soot),
              (6.2, 4.3, 0.55, 1.05, brick),
              (4.9, 3.2, 1.05, 1.5, brick),
              (3.4, 2.2, 1.5, 1.9, light),
              (1.8, 1.2, 1.9, 2.2, brick))
    for (sx, sz, y0, y1, part) in layers:
        m.box_bounds(part, -sx * 0.5, sx * 0.5, y0, y1, -sz * 0.5, sz * 0.5,
                     tile=2.0)
    m.box_bounds(base, -3.5, 3.5, -0.05, 0.18, -2.5, 2.5, tile=3.0)
    # loose bricks scattered around
    bricks = ((-3.2, 0.1, 2.0, 15.0), (-2.4, 0.1, 2.6, -25.0),
              (2.8, 0.1, 2.1, 40.0), (3.3, 0.1, -1.4, 70.0),
              (-3.4, 0.1, -1.0, -5.0), (1.9, 0.1, 2.8, 80.0),
              (0.5, 0.1, -2.9, 12.0), (-1.4, 0.3, 1.9, 22.0))
    for (bx, by, bz, yaw) in bricks:
        m.box(loose, (bx, by, bz), (0.25, 0.08, 0.12), yaw=yaw, tile=1.0)
    m.collider((0.0, 0.9, 0.0), (3.4, 0.9, 2.4), "brick heap")
    m.origin_note = "base y=0, centred x/z"
    m.placement = {"size_m": [7.0, 2.2, 5.0]}
    m.notes = "Stepped low-poly rubble pyramid; one box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
