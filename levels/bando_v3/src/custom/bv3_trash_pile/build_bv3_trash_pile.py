"""Build bv3_trash_pile - heap of household garbage 4x3x1.1 (bags, boxes)."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_trash_pile"


def build():
    m = C.Model(ASSET_ID, "Heap of household garbage 4x3x1.1 (bags, boxes, boards)",
                ["mat_plain_dark", "mat_canvas", "mat_wood_grey", "mat_wood_dark",
                 "mat_rust", "mat_concrete_dark"])
    bags = m.part("bags_dark", "mat_plain_dark")
    bags2 = m.part("bags_grey", "mat_canvas")
    boards = m.part("boards", "mat_wood_grey")
    board_d = m.part("board_dark", "mat_wood_dark")
    rusty = m.part("tin_cans", "mat_rust")
    ground = m.part("ground_stain", "mat_concrete_dark")

    # low-poly garbage bags (spheres squashed)
    bag_pos = ((0.0, 0.35, 0.0, 0.5), (-0.8, 0.3, 0.4, 0.42),
               (0.7, 0.3, -0.4, 0.45), (0.2, 0.85, 0.05, 0.42),
               (-0.3, 0.75, -0.35, 0.38), (0.9, 0.6, 0.5, 0.36),
               (-1.1, 0.65, -0.3, 0.35), (1.2, 0.28, 0.0, 0.34))
    for i, (bx, by, bz, r) in enumerate(bag_pos):
        part = bags if i % 2 == 0 else bags2
        # build squashed sphere manually: use cylinder rings? use sphere then
        # flatten via low poly spheres approximated by two stacked cylinders
        m.cylinder(part, (bx, max(0.0, by - r * 0.75), bz),
                   (bx, by + r * 0.55, bz), r * 0.9, r * 0.5, seg=7,
                   caps=True, tile=1.0)
    # scattered boards
    m.beam(boards, (-1.6, 0.12, 1.1), (0.6, 0.3, 1.3), 0.16, 0.04)
    m.beam(board_d, (0.2, 0.5, -1.2), (1.7, 0.9, -0.5), 0.14, 0.04)
    # cans / tin
    for (cx, cz) in ((-1.6, -0.8), (1.5, 1.0), (0.4, 1.4)):
        m.cylinder(rusty, (cx, 0.0, cz), (cx + 0.05, 0.28, cz), 0.1, 0.09,
                   seg=6)
    m.box_bounds(ground, -2.0, 2.0, -0.02, 0.03, -1.5, 1.5, tile=2.0)
    m.collider((0.0, 0.55, 0.0), (2.0, 0.55, 1.5), "trash pile")
    m.origin_note = "base y=0, centred x/z"
    m.placement = {"size_m": [4.0, 1.1, 3.0]}
    m.notes = "One box collider; bags are low-poly squashed cylinders."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
