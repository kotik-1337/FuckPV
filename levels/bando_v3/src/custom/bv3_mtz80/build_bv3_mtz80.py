"""Build bv3_mtz80 - MTZ-80 "Belarus" wheeled tractor 3.82x1.97x2.78 (T-023)."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_mtz80"


def _wheel(m, part, x0, x1, z, r):
    m.cylinder(part, (x0, r, z), (x1, r, z), r, seg=8, caps=True, tile=1.5)


def build():
    m = C.Model(ASSET_ID, "MTZ-80 Belarus wheeled tractor 3.82x1.97x2.78",
                ["mat_paint_blue", "mat_metal", "mat_glass_dark",
                 "mat_rubber"])
    body = m.part("body", "mat_paint_blue")
    metal = m.part("metal", "mat_metal")
    glass = m.part("glass", "mat_glass_dark")
    rubber = m.part("rubber", "mat_rubber")

    m.box_bounds(metal, -0.42, 0.42, 0.55, 0.90, -1.80, 1.70, tile=2.0)
    m.box_bounds(metal, -0.90, 0.90, 0.42, 0.56, 1.15, 1.35, tile=1.5)
    # hood + grille
    m.box_bounds(body, -0.48, 0.48, 0.95, 1.72, 0.10, 1.85, tile=2.0)
    m.box_bounds(metal, -0.40, 0.40, 0.95, 1.60, 1.85, 1.92, tile=1.5)
    # cab + roof + glazing
    m.box_bounds(body, -0.82, 0.82, 1.05, 2.55, -1.15, 0.35, tile=2.0)
    m.box_bounds(body, -0.88, 0.88, 2.55, 2.72, -1.20, 0.40, tile=2.0)
    m.box_bounds(glass, -0.68, 0.68, 1.75, 2.42, 0.35, 0.40, tile=1.5)
    for x0, x1 in ((-0.86, -0.82), (0.82, 0.86)):
        m.box_bounds(glass, x0, x1, 1.75, 2.42, -0.95, 0.20, tile=1.5)
    m.box_bounds(glass, -0.65, 0.65, 1.80, 2.40, -1.20, -1.15, tile=1.5)
    # rear fenders
    for x0, x1 in ((-0.98, -0.55), (0.55, 0.98)):
        m.box_bounds(body, x0, x1, 1.15, 1.35, -1.60, -0.35, tile=2.0)
    # exhaust pipe
    m.cylinder(metal, (0.35, 1.70, 1.20), (0.35, 2.55, 1.20), 0.045,
               seg=6, caps=True, tile=1.0)
    # wheels: large rear, small front
    _wheel(m, rubber, -0.98, -0.60, -0.85, 0.72)
    _wheel(m, rubber, 0.60, 0.98, -0.85, 0.72)
    _wheel(m, rubber, -0.86, -0.58, 1.25, 0.44)
    _wheel(m, rubber, 0.58, 0.86, 1.25, 0.44)

    m.collider((0.0, 1.35, -0.55), (1.00, 1.35, 1.35), "mtz cab and rear")
    m.collider((0.0, 1.15, 1.30), (0.90, 1.05, 0.62), "mtz hood and front")
    m.origin_note = "base y=0, front +Z, x -0.98..0.98, z -1.90..1.92"
    m.placement = {"size_m": [1.96, 2.72, 3.82], "front": "+Z",
                   "rear_wheel_radius_m": 0.72}
    m.notes = "MTZ-80 tractor; two box colliders; muted blue paint, rubber wheels."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
