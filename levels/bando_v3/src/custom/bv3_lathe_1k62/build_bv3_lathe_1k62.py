"""Build bv3_lathe_1k62 - Soviet screw-cutting lathe 1K62 (2.8x1.2x1.35 m, T-022).

Recognisable hero prop for the machine shop: chip pan, pedestals, bed ways,
headstock with chuck, tailstock, carriage with cross-slide/toolpost and
handwheels, leadscrew. Local frame: +X along bed (headstock at -X), +Y up,
+Z operator side. Base y=0, centred x=z=0.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_lathe_1k62"


def build():
    m = C.Model(ASSET_ID, "Screw-cutting lathe 1K62 2.8x1.2x1.35",
                ["mat_paint_green", "mat_metal", "mat_metal_dark",
                 "mat_rust"])
    paint = m.part("paint", "mat_paint_green")
    metal = m.part("metal", "mat_metal")
    dark = m.part("dark", "mat_metal_dark")
    rust = m.part("rust", "mat_rust")

    # chip pan + pedestals
    m.box_bounds(dark, -1.45, 1.45, 0.0, 0.10, -0.58, 0.58, tile=2.0)
    m.box_bounds(paint, -1.38, -0.45, 0.10, 0.58, -0.48, 0.48, tile=2.0)
    m.box_bounds(paint, 0.55, 1.38, 0.10, 0.58, -0.44, 0.44, tile=2.0)
    m.box_bounds(paint, 0.92, 1.36, 0.10, 0.58, -0.44, 0.44, tile=2.0)
    # bed ways
    m.box_bounds(metal, -1.38, 1.40, 0.58, 0.82, -0.36, 0.36, tile=2.0)
    m.box_bounds(metal, -1.38, 1.40, 0.82, 0.86, -0.32, 0.32, tile=2.0)
    # headstock + top cover
    m.box_bounds(paint, -1.34, -0.45, 0.86, 1.34, -0.38, 0.38, tile=2.0)
    m.box_bounds(dark, -1.18, -0.62, 1.34, 1.40, -0.22, 0.22, tile=2.0)
    m.box_bounds(dark, -1.28, -0.72, 1.00, 1.16, 0.38, 0.43, tile=2.0)
    # spindle + chuck (axis X), three jaws
    m.cylinder(metal, (-0.47, 1.08, 0.0), (-0.26, 1.08, 0.0), 0.20,
               seg=8, tile=2.0)
    m.cylinder(dark, (-0.26, 1.08, 0.0), (-0.20, 1.08, 0.0), 0.08,
               seg=6, tile=2.0)
    for k in range(3):
        import math
        th = k * (2.0 * math.pi / 3.0) + 0.3
        jy = 1.08 + 0.11 * math.sin(th)
        jz = 0.11 * math.cos(th)
        m.box_bounds(metal, -0.34, -0.24, jy - 0.035, jy + 0.035,
                     jz - 0.035, jz + 0.035, tile=2.0)
    # tailstock + quill + handwheel
    m.box_bounds(paint, 0.78, 1.25, 0.86, 1.20, -0.22, 0.22, tile=2.0)
    m.box_bounds(metal, 0.70, 0.80, 0.98, 1.06, -0.045, 0.045, tile=2.0)
    m.cylinder(metal, (1.10, 0.98, 0.24), (1.10, 0.98, 0.32), 0.12,
               seg=6, tile=2.0)
    # carriage, cross-slide, toolpost
    m.box_bounds(dark, -0.15, 0.36, 0.86, 1.00, -0.44, 0.46, tile=2.0)
    m.box_bounds(metal, -0.05, 0.26, 1.00, 1.08, 0.02, 0.50, tile=2.0)
    m.box_bounds(dark, 0.02, 0.20, 1.08, 1.25, 0.18, 0.34, tile=2.0)
    m.cylinder(metal, (0.10, 1.25, 0.26), (0.10, 1.31, 0.26), 0.035,
               seg=4, tile=2.0)
    # apron handwheels (front, z+ side)
    m.cylinder(metal, (-0.05, 0.88, 0.44), (-0.05, 0.88, 0.50), 0.12,
               seg=6, tile=2.0)
    m.cylinder(metal, (0.30, 0.92, 0.46), (0.30, 0.92, 0.52), 0.09,
               seg=6, tile=2.0)
    # leadscrew + feed rod
    m.cylinder(metal, (-0.44, 0.66, 0.40), (1.38, 0.66, 0.40), 0.025,
               seg=4, tile=2.0)
    m.cylinder(metal, (-0.44, 0.58, 0.40), (1.38, 0.58, 0.40), 0.02,
               seg=4, tile=2.0)
    # motor / electrical box on the back
    m.box_bounds(dark, -0.30, 0.30, 0.16, 0.55, -0.60, -0.48, tile=2.0)
    m.box_bounds(rust, -0.95, -0.50, 0.10, 0.18, -0.56, 0.56, tile=2.0)

    m.collider((0.0, 0.67, 0.0), (1.43, 0.67, 0.52), "lathe 1K62 body")
    m.origin_note = "base y=0; +X bed axis, headstock at -X, operator side +Z"
    m.placement = {"size_m": [2.81, 1.17, 1.35]}
    m.notes = "Hero machine for CEX No.1 machine shop; one body box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
