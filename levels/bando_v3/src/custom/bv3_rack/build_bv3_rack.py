"""Build bv3_rack - warehouse shelf rack 2.4x0.9x2.5 m (T-022).

Single-material steel rack: four uprights, four shelf decks and two diagonal
braces. Placed as custom_prop instances (unique mesh counted once, one PROP
entry per rack keeps the V-25 draw-call budget).
Local: width X, height Y, depth Z; front +Z.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_rack"


def build():
    m = C.Model(ASSET_ID, "Warehouse shelf rack 2.4x0.9x2.5",
                ["mat_metal"])
    frame = m.part("frame", "mat_metal")

    # four uprights with base plates
    for ux in (-1.14, 1.14):
        for uz in (-0.40, 0.40):
            m.box_bounds(frame, ux - 0.04, ux + 0.04, 0.0, 2.50,
                         uz - 0.04, uz + 0.04, tile=2.0)
    # two diagonal back braces
    m.beam(frame, (-1.14, 0.25, -0.42), (1.14, 1.25, -0.42), 0.035)
    m.beam(frame, (-1.14, 1.25, -0.42), (1.14, 2.25, -0.42), 0.035)
    # four steel shelf decks
    for y in (0.18, 0.86, 1.52, 2.16):
        m.box_bounds(frame, -1.13, 1.13, y, y + 0.055, -0.39, 0.39,
                     tile=2.0)

    m.collider((0.0, 1.25, 0.0), (1.19, 1.25, 0.44), "storage rack")
    m.origin_note = "base y=0, width X -1.2..1.2, depth Z -0.45..0.45"
    m.placement = {"size_m": [2.4, 0.9, 2.5]}
    m.notes = "Reusable steel rack; one box collider 2.4x2.5x0.9."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
