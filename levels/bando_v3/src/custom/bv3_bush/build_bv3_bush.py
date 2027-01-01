"""Build bv3_bush - dry bush 1.8 m: 4 crossed cards + woody stems (T-011)."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_bush"


def cell_uv(col, row, cols=4, rows=4):
    return (col / cols, row / rows, (col + 1) / cols, (row + 1) / rows)


def build():
    m = C.Model(ASSET_ID, "Dry bush 1.8 m: crossed cards (atlas row 1) + woody stems",
                ["mat_weed_card", "mat_wood_dark"])
    cards = m.part("bush_cards", "mat_weed_card")
    stems = m.part("stems", "mat_wood_dark")

    specs = ((0.0, 0.0, 0.0, 1.85, (0, 1), 15.0),
             (0.35, 0.0, 0.3, 1.55, (1, 1), -30.0),
             (-0.35, 0.0, -0.25, 1.6, (2, 1), 55.0))
    for (cx, by, cz, h, (col, row), yaw) in specs:
        m.cross_card(cards, (cx, by, cz), h * 0.95, h, yaw=yaw,
                     uv_rect=cell_uv(col, row))
    # woody stems
    for (dx, dz, lean) in ((0.0, 0.0, (0.0, 0.0)), (0.25, 0.2, (0.5, 0.25)),
                           (-0.2, -0.25, (-0.4, -0.35))):
        base = (dx * 0.3, 0.0, dz * 0.3)
        top = (dx * 0.9, 1.1, dz * 0.9)
        m.cylinder(stems, base, top, 0.06, 0.025, seg=5, caps=False)
    m.cylinder(stems, (0.0, 0.0, 0.0), (0.0, 0.9, 0.0), 0.08, 0.04, seg=5,
               caps=False)
    m.origin_note = "base y=0, ~1.8 m diameter, height 1.85 m"
    m.placement = {"atlas": "bv3_weed_atlas",
                   "cells": [[0, 1], [1, 1], [2, 1]],
                   "height_m": 1.85, "colliders": 0,
                   "material_variant": "masked", "two_sided": True}
    m.notes = "No collider; cards alpha-tested with bv3_weed_atlas."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
