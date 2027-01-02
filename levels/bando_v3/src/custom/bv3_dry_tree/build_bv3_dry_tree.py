"""Build bv3_dry_tree - leafless dry tree ~4 m with branches and twig cards."""
from __future__ import annotations

import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_dry_tree"


def cell_uv(col, row, cols=4, rows=4):
    return (col / cols, row / rows, (col + 1) / cols, (row + 1) / rows)


def build():
    m = C.Model(ASSET_ID, "Leafless dry tree ~4 m with branches and twig cards",
                ["mat_wood_dark", "mat_wood_grey", "mat_weed_card"])
    wood = m.part("trunk_branches", "mat_wood_dark")
    wood_b = m.part("branches_light", "mat_wood_grey")
    twigs = m.part("twig_cards", "mat_weed_card")

    # trunk 0..3.0 with slight lean
    m.cylinder(wood, (0.0, 0.0, 0.0), (0.12, 3.0, 0.05), 0.2, 0.1, seg=7,
               caps=True, tile=2.0)
    # main branches
    br = (((0.12, 3.0, 0.05), (1.15, 3.7, 0.35), 0.07, 0.03),
          ((0.12, 2.9, 0.05), (-1.0, 3.55, -0.45), 0.07, 0.03),
          ((0.12, 2.7, 0.05), (0.7, 3.45, -0.85), 0.06, 0.025),
          ((0.12, 2.55, 0.05), (-0.55, 3.35, 0.9), 0.06, 0.025),
          ((0.12, 3.0, 0.05), (0.35, 4.0, -0.2), 0.06, 0.02),
          ((1.15, 3.7, 0.35), (1.55, 4.05, 0.6), 0.03, 0.015),
          ((-1.0, 3.55, -0.45), (-1.35, 3.95, -0.65), 0.03, 0.015),
          ((0.7, 3.45, -0.85), (0.85, 3.95, -1.1), 0.025, 0.012))
    for (a, b, r0, r1) in br:
        m.cylinder(wood_b, a, b, r0, r1, seg=5, caps=True)
    # sparse twig cards at branch tips (atlas cells 3,1 and 2,1)
    tip_specs = (((1.35, 3.6, 0.5), 1.5, (3, 1)),
                 ((-1.15, 3.55, -0.55), 1.4, (2, 1)),
                 ((0.5, 3.75, -0.65), 1.3, (3, 1)),
                 ((-0.35, 3.6, 0.7), 1.25, (2, 1)))
    for (center, size, (col, row)) in tip_specs:
        m.cross_card(twigs, (center[0], center[1], center[2]), size, size,
                     yaw=(center[0] * 40.0), uv_rect=cell_uv(col, row))
    m.collider((0.05, 1.5, 0.02), (0.25, 1.5, 0.25), "tree trunk")
    m.origin_note = "base y=0, centred x/z; height ~4.1 m"
    m.placement = {"height_m": 4.1, "atlas": "bv3_weed_atlas",
                   "twig_cells": [[2, 1], [3, 1]],
                   "collider": "trunk only"}
    m.notes = "Trunk box collider; branches/twigs visual."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
