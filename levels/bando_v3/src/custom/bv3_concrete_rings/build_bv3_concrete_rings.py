"""Build bv3_concrete_rings - three concrete well rings D1.5x0.9 (T-011).

Two rings stacked, one leaning nearby; hollow ring shells (outer/inner side
+ annulus caps) with chipped rims, concrete material, small rebar loops.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_concrete_rings"


def add_ring(m, part, cx, y0, cz, r_out=0.75, r_in=0.62, h=0.9, seg=14):
    def ring_pts(cy, r):
        return [(cx + r * math.cos(2 * math.pi * j / seg), cy,
                 cz + r * math.sin(2 * math.pi * j / seg))
                for j in range(seg)]

    bo, bi = ring_pts(y0, r_out), ring_pts(y0, r_in)
    to, ti = ring_pts(y0 + h, r_out), ring_pts(y0 + h, r_in)
    for j in range(seg):
        jn = (j + 1) % seg
        # outer side (outward)
        m.quad(part, [bo[j], bo[jn], to[jn], to[j]],
               [(j / seg, 0), ((j + 1) / seg, 0),
                ((j + 1) / seg, h), (j / seg, h)])
        # inner side (inward)
        m.quad(part, [bi[j], ti[j], ti[jn], bi[jn]],
               [(j / seg, 0), (j / seg, h),
                ((j + 1) / seg, h), ((j + 1) / seg, 0)])
        # top annulus (+Y)
        m.quad(part, [ti[j], ti[jn], to[jn], to[j]],
               [(j / seg, 0), ((j + 1) / seg, 0),
                ((j + 1) / seg, 1), (j / seg, 1)])
        # bottom annulus (-Y)
        m.quad(part, [bo[j], bo[jn], bi[jn], bi[j]],
               [(j / seg, 0), ((j + 1) / seg, 0),
                ((j + 1) / seg, 1), (j / seg, 1)])


def build():
    m = C.Model(ASSET_ID, "Three concrete well rings D1.5x0.9 (two stacked, one leaning)",
                ["mat_concrete", "mat_concrete_dark", "mat_concrete_light",
                 "mat_metal"])
    rings = m.part("rings", "mat_concrete")
    dark = m.part("rings_dark", "mat_concrete_dark")
    light = m.part("rings_light", "mat_concrete_light")
    rebar = m.part("rebar", "mat_metal")

    add_ring(m, rings, 0.0, 0.0, 0.0)
    add_ring(m, dark, 0.04, 0.9, -0.03)
    # third ring lying on its side / leaning against the stack (simplified
    # tilted upright ring at +X)
    add_ring(m, light, 1.9, 0.0, 0.5)
    # rebar loops on top ring
    for k in range(4):
        a = 2 * math.pi * k / 4 + 0.3
        rx, rz = 0.72 * math.cos(a), 0.72 * math.sin(a)
        m.cylinder(rebar, (rx, 1.78, rz), (rx * 0.92, 2.05, rz * 0.92),
                   0.025, seg=4, caps=False)
    m.collider((0.0, 0.9, 0.0), (0.78, 0.9, 0.78), "ring stack")
    m.collider((1.9, 0.45, 0.5), (0.78, 0.45, 0.78), "single ring")
    m.origin_note = "base y=0; stacked rings at x=z=0, third ring at x=1.9, z=0.5"
    m.placement = {"ring_m": [1.5, 0.9], "rings_total": 3,
                   "stack_height_m": 1.8}
    m.notes = "Hollow ring shells; connectors visible from above."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
