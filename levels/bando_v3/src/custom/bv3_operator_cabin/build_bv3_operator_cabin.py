"""Build bv3_operator_cabin - gallery operator cabin 2.2x1.2x2.4 m (T-022).

Small enclosed operator booth for the south gallery: steel panel walls, dark
glazing band, door on the -X side, flat roof. Local: width X, depth Z, y up.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_operator_cabin"


def build():
    m = C.Model(ASSET_ID, "Gallery operator cabin 2.2x1.2x2.4",
                ["mat_metal_light", "mat_metal_dark", "mat_glass_dark",
                 "mat_paint_green", "mat_wood_dark"])
    panel = m.part("panel", "mat_metal_light")
    frame = m.part("frame", "mat_metal_dark")
    glass = m.part("glass", "mat_glass_dark")
    paint = m.part("trim", "mat_paint_green")
    wood = m.part("desk", "mat_wood_dark")

    # floor pan
    m.box_bounds(frame, -1.10, 1.10, 0.0, 0.10, -0.60, 0.60, tile=2.0)
    # lower panel walls (0.10..1.10)
    m.box_bounds(panel, -1.10, -1.04, 0.10, 1.10, -0.60, 0.60, tile=2.0)
    m.box_bounds(panel, -1.04, 1.04, 0.10, 1.10, -0.60, -0.54, tile=2.0)
    m.box_bounds(panel, -1.04, 1.04, 0.10, 1.10, 0.54, 0.60, tile=2.0)
    m.box_bounds(panel, 1.04, 1.10, 0.10, 1.10, -0.60, 0.60, tile=2.0)
    # corner posts
    for px in (-1.07, 1.07):
        for pz in (-0.57, 0.57):
            m.box_bounds(frame, px - 0.05, px + 0.05, 0.10, 2.32,
                         pz - 0.05, pz + 0.05, tile=2.0)
    # upper glazing band on the +Z front and +X side, panels back/left
    m.box_bounds(panel, -1.04, 1.04, 1.10, 1.25, 0.54, 0.60, tile=2.0)
    m.box_bounds(panel, -1.04, 1.04, 2.06, 2.32, 0.54, 0.60, tile=2.0)
    m.box_bounds(glass, -1.02, 1.02, 1.25, 2.06, 0.56, 0.59, tile=2.0)
    m.box_bounds(panel, -1.04, 1.04, 1.10, 2.32, -0.60, -0.54, tile=2.0)
    m.box_bounds(panel, 1.04, 1.10, 1.10, 1.25, -0.54, 0.54, tile=2.0)
    m.box_bounds(panel, 1.04, 1.10, 2.06, 2.32, -0.54, 0.54, tile=2.0)
    m.box_bounds(glass, 1.06, 1.09, 1.25, 2.06, -0.52, 0.52, tile=2.0)
    # mullions on glazing + door frame on -X
    for mx in (-0.50, 0.50):
        m.box_bounds(frame, mx - 0.035, mx + 0.035, 1.25, 2.06,
                     0.56, 0.61, tile=2.0)
    m.box_bounds(paint, -1.11, -1.08, 0.10, 2.10, 0.05, 0.62, tile=2.0)
    m.box_bounds(frame, -1.14, -1.08, 1.02, 1.08, 0.10, 0.20, tile=2.0)
    # flat roof with overhang
    m.box_bounds(frame, -1.18, 1.18, 2.32, 2.42, -0.68, 0.68, tile=2.0)
    m.box_bounds(paint, -1.16, 1.16, 2.28, 2.32, -0.66, 0.66, tile=2.0)
    # operator desk + chair hint inside (visible through front glass)
    m.box_bounds(wood, -0.65, 0.65, 0.80, 0.86, -0.10, 0.32, tile=2.0)
    for lx in (-0.60, 0.60):
        m.box_bounds(frame, lx - 0.03, lx + 0.03, 0.10, 0.80,
                     0.24, 0.30, tile=2.0)
    m.box_bounds(frame, -0.22, 0.22, 0.42, 0.48, -0.20, 0.10, tile=2.0)
    m.box_bounds(wood, -0.22, 0.22, 0.48, 0.52, -0.20, 0.10, tile=2.0)

    m.collider((0.0, 1.20, 0.0), (1.14, 1.20, 0.63), "operator cabin")
    m.origin_note = "base y=0; glazing faces +Z and +X; door on -X side"
    m.placement = {"size_m": [2.2, 1.2, 2.42]}
    m.notes = "Gallery operator booth; one box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
