"""Build bv3_lathe_16k20 - Soviet screw-cutting lathe 16K20 (2.8x1.2x1.5 m, T-022).

Second lathe variant: faded blue enamel, taller headstock with back splash
guard, larger chuck, carriage parked in a different position.
Local frame: +X bed axis (headstock -X), +Y up, +Z operator side.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_lathe_16k20"


def build():
    m = C.Model(ASSET_ID, "Screw-cutting lathe 16K20 2.8x1.2x1.5",
                ["mat_paint_blue", "mat_metal", "mat_metal_dark",
                 "mat_rust"])
    paint = m.part("paint", "mat_paint_blue")
    metal = m.part("metal", "mat_metal")
    dark = m.part("dark", "mat_metal_dark")
    rust = m.part("rust", "mat_rust")

    # chip pan + pedestals
    m.box_bounds(dark, -1.45, 1.45, 0.0, 0.10, -0.60, 0.60, tile=2.0)
    m.box_bounds(paint, -1.38, -0.48, 0.10, 0.60, -0.50, 0.50, tile=2.0)
    m.box_bounds(paint, 0.52, 1.38, 0.10, 0.60, -0.46, 0.46, tile=2.0)
    # bed ways
    m.box_bounds(metal, -1.38, 1.40, 0.60, 0.84, -0.36, 0.36, tile=2.0)
    m.box_bounds(metal, -1.38, 1.40, 0.84, 0.88, -0.32, 0.32, tile=2.0)
    # tall headstock with tapered top block + back splash guard
    m.box_bounds(paint, -1.36, -0.42, 0.88, 1.46, -0.38, 0.38, tile=2.0)
    m.box_bounds(paint, -1.28, -0.56, 1.46, 1.54, -0.30, 0.26, tile=2.0)
    m.box_bounds(dark, -1.26, -0.90, 1.02, 1.24, 0.38, 0.44, tile=2.0)
    # splash guard behind chuck
    m.box_bounds(dark, -0.44, 0.55, 0.90, 1.48, -0.56, -0.50, tile=2.0)
    # spindle + chuck with jaws
    m.cylinder(metal, (-0.44, 1.10, 0.0), (-0.20, 1.10, 0.0), 0.22,
               seg=8, tile=2.0)
    m.cylinder(dark, (-0.20, 1.10, 0.0), (-0.13, 1.10, 0.0), 0.09,
               seg=6, tile=2.0)
    for k in range(3):
        th = k * (2.0 * math.pi / 3.0) - 0.2
        jy = 1.10 + 0.12 * math.sin(th)
        jz = 0.12 * math.cos(th)
        m.box_bounds(metal, -0.30, -0.19, jy - 0.035, jy + 0.035,
                     jz - 0.035, jz + 0.035, tile=2.0)
    # tailstock
    m.box_bounds(paint, 0.80, 1.27, 0.88, 1.23, -0.22, 0.22, tile=2.0)
    m.box_bounds(metal, 0.72, 0.82, 1.00, 1.08, -0.045, 0.045, tile=2.0)
    m.cylinder(metal, (1.12, 1.02, 0.24), (1.12, 1.02, 0.32), 0.11,
               seg=6, tile=2.0)
    # carriage parked further right + cross-slide + toolpost
    m.box_bounds(dark, 0.10, 0.60, 0.88, 1.02, -0.44, 0.46, tile=2.0)
    m.box_bounds(metal, 0.18, 0.48, 1.02, 1.10, 0.02, 0.52, tile=2.0)
    m.box_bounds(dark, 0.24, 0.42, 1.10, 1.27, 0.18, 0.34, tile=2.0)
    m.cylinder(metal, (0.18, 0.90, 0.44), (0.18, 0.90, 0.50), 0.12,
               seg=6, tile=2.0)
    m.cylinder(metal, (0.52, 0.94, 0.46), (0.52, 0.94, 0.52), 0.09,
               seg=6, tile=2.0)
    # leadscrew + feed rod
    m.cylinder(metal, (-0.42, 0.68, 0.40), (1.38, 0.68, 0.40), 0.025,
               seg=4, tile=2.0)
    m.cylinder(metal, (-0.42, 0.60, 0.40), (1.38, 0.60, 0.40), 0.02,
               seg=4, tile=2.0)
    # motor cabinet rear + foot rail
    m.box_bounds(dark, -0.25, 0.35, 0.16, 0.58, -0.62, -0.50, tile=2.0)
    m.box_bounds(rust, -1.10, -0.55, 0.10, 0.17, -0.58, 0.58, tile=2.0)

    m.collider((0.0, 0.74, 0.0), (1.43, 0.74, 0.54), "lathe 16K20 body")
    m.origin_note = "base y=0; +X bed axis, headstock at -X, operator side +Z"
    m.placement = {"size_m": [2.8, 1.19, 1.5]}
    m.notes = "Second lathe variant (blue enamel, splash guard); 1 box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
