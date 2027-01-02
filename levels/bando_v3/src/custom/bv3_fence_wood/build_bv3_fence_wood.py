"""Build bv3_fence_wood - high wooden perimeter fence section 4 m (T-011).

Tiling module: local x -2..2 (4 m span), one post 0.25x0.25x6.2 at x=-2
(so repeated every 4 m), vertical boards 0.18 wide, 0.04 thick, height
4.5..5.75 with 3..5 cm gaps, some boards missing/crooked, peeling green/grey
paint, two back rails, concrete footing and 3 strands of barbed wire decor.
"""
from __future__ import annotations

import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_fence_wood"
SPAN = 4.0
H = 6.0


def build():
    m = C.Model(ASSET_ID, "High wooden fence section 4 m, h 5.5-6.0, post 0.25x6.2",
                ["mat_wood_fence", "mat_wood_grey", "mat_wood_dark",
                 "mat_concrete", "mat_metal", "mat_sign_dark", "mat_sign_yellow"])
    boards_g = m.part("boards_green", "mat_wood_fence")
    boards_grey = m.part("boards_grey", "mat_wood_grey")
    posts = m.part("posts", "mat_wood_dark")
    foot = m.part("footings", "mat_concrete")
    rails = m.part("rails", "mat_wood_dark")
    wire = m.part("barbed_wire", "mat_metal")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    # post at x=-2 (shared tiling boundary) + concrete footing
    m.box_bounds(posts, -2.12, -1.88, 0.0, 6.2, -0.125, 0.125)
    m.box_bounds(foot, -2.22, -1.78, 0.0, 0.45, -0.22, 0.22)
    m.collider((-2.0, 3.0, 0.0), (0.125, 3.0, 0.125), "post")
    # back rails at y=1.4 and 4.6
    for ry in (1.4, 4.6):
        m.box_bounds(rails, -1.9, 2.0, ry - 0.07, ry + 0.07, 0.14, 0.22)

    # vertical boards across 4 m, 0.18 wide, gap ~0.037
    pitch = 0.205
    n = int(SPAN / pitch)
    x_cursor = -2.0 + (SPAN - (n - 1) * pitch) * 0.5
    heights = [5.5, 5.8, 5.4, 6.0, 5.6, 5.2, 5.7, 5.9, 5.3, 5.6,
               5.8, 5.1, 5.5, 5.9, 5.4, 5.7, 5.6, 5.8, 5.2, 5.5]
    missing = {4, 11, 16}
    for i in range(n):
        if i in missing:
            continue
        xc = x_cursor + i * pitch
        bh = heights[i % len(heights)]
        # occasional shorter / crooked board
        part = boards_g if (i % 3 != 0) else boards_grey
        if i == 7:
            # leaning broken board
            m.beam(part, (xc, 0.1, 0.02), (xc + 0.55, 4.1, 0.04), 0.18, 0.04)
            continue
        if i == 14:
            m.box_bounds(part, xc - 0.09, xc + 0.09, 0.02, 3.4,
                         -0.02, 0.02)
            continue
        m.box_bounds(part, xc - 0.09, xc + 0.09, 0.02, bh,
                     -0.02, 0.02)
    # 3 strands of barbed wire on top (decor, no collider)
    for wy in (6.22, 6.34, 6.46):
        m.beam(wire, (-2.0, wy, -0.16), (2.0, wy, 0.16), 0.025)
        m.beam(wire, (-2.0, wy, 0.16), (2.0, wy, -0.16), 0.025)

    m.sign(signs_dark, signs_yellow, "ПОСТОРОННИМ ВХОД ВОСПРЕЩЁН",
           (0.2, 3.1, 0.06), 2.6, 0.42, yaw=0, thickness=0.04,
           text_offset=0.02)
    m.collider((0.0, 2.9, 0.0), (2.0, 2.9, 0.12), "fence section")
    m.origin_note = ("4 m tileable section along x (-2..2), post at x=-2; "
                     "repeat every 4 m along perimeter")
    m.placement = {"tile_length_m": SPAN, "height_min_m": 5.5,
                   "height_max_m": 6.0, "post_size_m": [0.25, 6.2, 0.25],
                   "tile_axis": "x", "next_post_local_x": 2.0}
    m.notes = ("Use PROP instances every 4 m (or merge into world chunks); "
               "barbed wire has no collider; one box collider covers the section.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
