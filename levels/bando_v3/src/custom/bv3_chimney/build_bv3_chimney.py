"""Build bv3_chimney - brick boiler-house chimney h=45 m, D 3.2->2.0 m.

Red/white bands at the top (y 36..45), service platform at y=30, access
ladder, red beacon on top, soot weathering at the base.
Local frame: base y=0, centred x=z=0.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_chimney"
H = 45.0


def build():
    m = C.Model(ASSET_ID, "Brick chimney 45 m (D3.2->2.0), bands, platform, beacon",
                ["mat_brick", "mat_brick_soot", "mat_concrete",
                 "mat_metal", "mat_rust", "mat_plain_white",
                 "mat_sign_red", "mat_beacon_red"])
    brick = m.part("shaft_brick", "mat_brick", collider=False)
    soot = m.part("shaft_soot", "mat_brick_soot")
    bands = m.part("shaft_bands", "mat_plain_white")
    base = m.part("base", "mat_concrete")
    metal = m.part("metal", "mat_metal")
    rust = m.part("rust", "mat_rust")
    beacon = m.part("beacon", "mat_beacon_red")

    # concrete base 5.5 x 5.5 x 1.2 + brick plinth
    m.box_bounds(base, -2.75, 2.75, 0.0, 1.2, -2.75, 2.75)
    m.cylinder(soot, (0, 1.2, 0), (0, 3.0, 0), 2.05, 1.85, seg=16)
    # shaft segments: 12 rings from y=3 to 45; radius 1.6 -> 1.0
    y0, r0, r1 = 3.0, 1.60, 1.0
    nseg = 14
    for i in range(nseg):
        ya = y0 + (H - y0) * i / nseg
        yb = y0 + (H - y0) * (i + 1) / nseg
        ra = r0 + (r1 - r0) * i / nseg
        rb = r0 + (r1 - r0) * (i + 1) / nseg
        part = bands if ya >= 36.0 and (i % 2 == 0) else brick
        if ya < 6.0:
            part = soot
        m.cylinder(part, (0, ya, 0), (0, yb, 0), ra, rb, seg=18, caps=False,
                   tile=4.0)
    # cap ring / opening
    m.cylinder(metal, (0, H, 0), (0, H + 0.35, 0), 1.06, 1.06, seg=18,
               caps=True)
    m.cylinder(brick, (0, H, 0), (0, H + 0.9, 0), 0.92, 0.88, seg=18,
               caps=False)
    # red/white band rings at top (visual emphasis)
    for by in (37.5, 39.5, 41.5, 43.5):
        r = r0 + (r1 - r0) * (by - y0) / (H - y0) + 0.03
        m.cylinder(bands, (0, by, 0), (0, by + 0.8, 0), r, r - 0.015,
                   seg=18, caps=False)
    # service platform y=30 (ring + railing)
    rp = r0 + (r1 - r0) * (30.0 - y0) / (H - y0)
    m.cylinder(metal, (0, 29.9, 0), (0, 30.1, 0), rp + 1.35, rp + 1.35,
               seg=18, caps=True)
    for k in range(10):
        a = 2.0 * math.pi * k / 10
        px, pz = (rp + 1.28) * math.cos(a), (rp + 1.28) * math.sin(a)
        m.cylinder(metal, (px, 30.1, pz), (px, 31.2, pz), 0.035, seg=4,
                   caps=False)
    m.cylinder(metal, (0, 31.15, 0), (0, 31.25, 0), rp + 1.32, rp + 1.32,
               seg=18, caps=False)
    # T-017: stacked boxes follow the tapered shaft (D3.2 -> 2.0); one
    # 46 m box had corners 1.5 m out in empty air.
    for i, (y0, y1, r0) in enumerate(((1.2, 6.0, 2.05),
            (6.0, 12.67, 1.56), (12.67, 19.33, 1.448),
            (19.33, 26.0, 1.337), (26.0, 32.67, 1.225),
            (32.67, 39.33, 1.113), (39.33, 46.0, 1.002))):
        h = 0.82 * r0
        m.collider((0.0, (y0 + y1) * 0.5, 0.0),
                   (h, (y1 - y0) * 0.5, h),
                   "chimney shaft segment %d" % i)
    m.collider((0, 0.6, 0), (2.75, 0.6, 2.75), "chimney base")

    # ladder with safety hoops on +X side from y=1.2 to y=30
    lx = rp + 0.75
    m.box_bounds(metal, lx - 0.04, lx + 0.04, 1.2, 30.2, -0.35, -0.28)
    m.box_bounds(metal, lx - 0.04, lx + 0.04, 1.2, 30.2, 0.28, 0.35)
    yy = 1.6
    while yy < 30.0:
        r_at = r0 + (r1 - r0) * max(0.0, (yy - y0)) / (H - y0)
        m.box_bounds(metal, r_at + 0.1, lx + 0.04, yy - 0.025, yy + 0.025,
                     -0.3, 0.3)
        yy += 0.55
    # upper ladder to top
    m.box_bounds(rust, 1.1, 1.2, 30.2, 44.6, -0.05, 0.05)
    # beacon mast + red beacon
    m.cylinder(metal, (0, H + 0.9, 0), (0, H + 2.4, 0), 0.06, seg=5)
    m.sphere(beacon, (0, H + 2.55, 0), 0.22, seg=8, rings=4)

    m.origin_note = "base y=0, centred x=z=0"
    m.placement = {"height_m": H, "diameter_base_m": 3.2,
                   "diameter_top_m": 2.0, "platform_y": 30.0,
                   "beacon_y": H + 2.55}
    m.notes = "Single collider box approximates the shaft for power loop R>=6 m."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
