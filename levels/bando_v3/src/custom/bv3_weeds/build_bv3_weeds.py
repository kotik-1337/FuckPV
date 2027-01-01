"""Build bv3_weeds - dry weeds / tall grass cluster (cross cards, T-011).

5 crossed cards, UV cells from bv3_weed_atlas (4x4 atlas, row 0 = tall
weeds): cells (0,0),(1,0),(2,0),(3,0),(0,1); heights 0.8..1.35 m.
Material mat_weed_card (masked, two-sided set in level.json), no collider.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_weeds"


def cell_uv(col, row, cols=4, rows=4):
    return (col / cols, row / rows, (col + 1) / cols, (row + 1) / rows)


def build():
    m = C.Model(ASSET_ID, "Dry weeds cluster (5 crossed cards, 4x4 atlas cells)",
                ["mat_weed_card"])
    card = m.part("weed_cards", "mat_weed_card")
    specs = (
        (0.0, 0.0, 0.0, 1.35, (0, 0)),
        (-0.55, 0.0, 0.35, 1.05, (1, 0)),
        (0.45, 0.0, -0.4, 0.85, (2, 0)),
        (0.25, 0.0, 0.5, 1.15, (3, 0)),
        (-0.35, 0.0, -0.5, 0.95, (0, 1)),
    )
    for (cx, by, cz, h, (col, row)) in specs:
        w = h * 0.95
        m.cross_card(card, (cx, by, cz), w, h, yaw=(cx * 47.0 + cz * 23.0),
                     uv_rect=cell_uv(col, row))
    m.origin_note = "base y=0, cluster ~2x2 m around origin; cards are vertical cross quads"
    m.placement = {"atlas": "bv3_weed_atlas", "cells": [[0, 0], [1, 0], [2, 0], [3, 0], [0, 1]],
                   "height_m": [0.85, 1.35], "colliders": 0,
                   "material_variant": "masked", "two_sided": True}
    m.notes = ("Use alpha-test masked material with bv3_weed_atlas; no collider. "
               "Tint variations via level material tint.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
