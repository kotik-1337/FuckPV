"""Build bv3_power_pole - 110 kV line support PB 110-3, h=19.5 m (T-011).

Concrete foundation 1.6x1.6x0.8, steel pole (tapered box/cylinder), traverse
crossarms at y=14.5 (span 6 m along Z) and upper arms at y=17.0 (4.4 m),
6 hanging insulator strings (wire attachment y~14.1), ground-wire peak 19.5.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_power_pole"
H = 19.5


def build():
    m = C.Model(ASSET_ID, "110 kV power pole PB 110-3, h 19.5 m, traverses 14.5",
                ["mat_concrete", "mat_metal", "mat_metal_light",
                 "mat_metal_dark"])
    base = m.part("foundation", "mat_concrete")
    pole = m.part("pole", "mat_metal")
    arms = m.part("crossarms", "mat_metal_light")
    ins = m.part("insulators", "mat_metal_dark")

    m.box_bounds(base, -0.9, 0.9, 0.0, 0.8, -0.9, 0.9)
    m.collider((0.0, 0.4, 0.0), (0.9, 0.4, 0.9), "pole foundation")
    # tapered pole: 12-seg cylinder 0.34 -> 0.16 radius
    m.cylinder(pole, (0, 0.8, 0), (0, H - 0.4, 0), 0.34, 0.16, seg=8,
               caps=True, tile=2.0)
    m.collider((0.0, H * 0.5, 0.0), (0.4, H * 0.5, 0.4), "pole")
    # lower traverse at y=14.5, span 6 m along Z
    m.box_bounds(arms, -0.16, 0.16, 14.25, 14.55, -3.0, 3.0)
    for zz in (-3.0, 3.0):
        m.box_bounds(arms, -0.1, 0.1, 14.0, 14.8, zz - 0.1, zz + 0.1)
    m.collider((0.0, 14.40, 0.0), (0.18, 0.28, 3.0), "lower traverse")
    # upper traverse y=17.0 span 4.4 m
    m.box_bounds(arms, -0.14, 0.14, 16.78, 17.04, -2.2, 2.2)
    for zz in (-2.2, 2.2):
        m.box_bounds(arms, -0.08, 0.08, 16.55, 17.3, zz - 0.08, zz + 0.08)
    m.collider((0.0, 16.91, 0.0), (0.16, 0.26, 2.2), "upper traverse")
    # diagonal braces
    for zz in (-3.0, 3.0):
        m.beam(arms, (0.0, 15.6, zz * 0.35), (0.0, 14.4, zz), 0.1)
    # insulator strings: 3 on lower traverse (z -2.8, 0, 2.8), 2 on upper
    for zz in (-2.8, 0.0, 2.8):
        m.cylinder(ins, (0.0, 14.25, zz), (0.0, 13.65, zz), 0.12, 0.07,
                   seg=6)
    for zz in (-2.1, 2.1):
        m.cylinder(ins, (0.0, 16.78, zz), (0.0, 16.28, zz), 0.1, 0.06,
                   seg=6)
    # ground wire peak
    m.cylinder(pole, (0.0, H - 0.4, 0.0), (0.0, H, 0.0), 0.07, 0.03, seg=5)

    m.origin_note = "base y=0, centred x=z=0; traverse along Z, line along X"
    m.placement = {"height_m": H, "traverse_y": 14.5, "traverse_span_m": 6.0,
                   "wire_attach_y": 13.65, "upper_attach_y": 16.28,
                   "wire_z_offsets": [-2.8, 0.0, 2.8],
                   "ground_wire_y": H}
    m.notes = ("Pole + foundation colliders; crossarms/insulators visual. "
               "Pair with bv3_power_wire (60 m span).")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
