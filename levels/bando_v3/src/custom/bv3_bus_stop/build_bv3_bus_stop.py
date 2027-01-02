"""Build bv3_bus_stop - bus stop shelter 4.5x2x2.5 with sign (T-011).

Concrete pad, back wall (brick lower + corrugated upper), two side panels,
roof slab, bench, timetable board, signs "ОСТАНОВКА „ЗАВОДСКАЯ“" and
"ОСТОРОЖНО, ТРАВА".  Open front +Z.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_bus_stop"


def build():
    m = C.Model(ASSET_ID, "Bus stop shelter 4.5x2x2.5 with sign ОСТАНОВКА ЗАВОДСКАЯ",
                ["mat_concrete", "mat_concrete_dark", "mat_brick",
                 "mat_corr_rust", "mat_metal", "mat_roof_rust",
                 "mat_wood_dark", "mat_glass_dark", "mat_sign_dark",
                 "mat_sign_white", "mat_sign_yellow"])
    pad = m.part("pad", "mat_concrete")
    back = m.part("back_wall", "mat_brick")
    upper = m.part("upper_corrugated", "mat_corr_rust")
    sides = m.part("side_panels", "mat_corr_rust")
    metal = m.part("frame", "mat_metal")
    roof = m.part("roof", "mat_roof_rust")
    bench = m.part("bench", "mat_wood_dark")
    glass = m.part("timetable_glass", "mat_glass_dark")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    # pad 4.5 x 2
    m.box_bounds(pad, -2.25, 2.25, 0.0, 0.12, -1.0, 1.0)
    # back wall z=-1.0: brick 0.12..1.1, corrugated 1.1..2.2
    m.box_bounds(back, -2.15, 2.15, 0.12, 1.1, -1.06, -0.88, tile=2.0)
    m.box_bounds(upper, -2.15, 2.15, 1.1, 2.2, -1.02, -0.9, tile=4.0)
    # side panels x=+-2.15 partial
    for sx in (-2.15, 2.15):
        m.box_bounds(sides, sx - 0.04, sx + 0.04, 0.12, 2.2, -1.0, 0.15,
                     tile=4.0)
    # posts front corners + roof
    for px in (-2.15, 2.15):
        m.box_bounds(metal, px - 0.05, px + 0.05, 0.12, 2.35, 0.75, 0.85)
    m.box_bounds(metal, -2.2, 2.2, 2.22, 2.34, 0.75, 0.85)
    m.box_bounds(roof, -2.4, 2.4, 2.34, 2.5, -1.2, 1.1)
    # bench inside along back wall
    m.box_bounds(bench, -1.6, 1.6, 0.45, 0.52, -0.8, -0.35)
    m.box_bounds(bench, -1.5, -1.35, 0.12, 0.45, -0.78, -0.37)
    m.box_bounds(bench, 1.35, 1.5, 0.12, 0.45, -0.78, -0.37)
    # timetable board on back wall
    m.box_bounds(glass, -0.6, 0.6, 1.35, 1.95, -0.88, -0.83)
    m.box_bounds(metal, -0.68, 0.68, 1.27, 2.03, -0.88, -0.80)

    # T-019: stop sign fits below the roof slab (underside y=2.34,
    # timetable board top y=1.95); flat front-facing text, no rear plate.
    m.sign(signs_dark, signs_white, "ОСТАНОВКА „ЗАВОДСКАЯ“",
           (0.0, 2.18, -0.86), 3.0, 0.30, yaw=0, thickness=0.05,
           text_offset=0.02)
    m.sign(signs_dark, signs_yellow, "ОСТОРОЖНО, ТРАВА", (1.2, 0.9, -0.84),
           1.5, 0.30, yaw=0, thickness=0.04, text_offset=0.02)
    m.collider((0.0, 0.06, 0.0), (2.25, 0.06, 1.0), "bus stop pad")
    m.collider((0.0, 1.2, -0.97), (2.15, 1.1, 0.1), "bus stop back wall")
    m.collider((0.0, 1.25, 0.8), (2.2, 1.25, 0.12), "bus stop front posts/beam")
    m.collider((0.0, 2.42, 0.0), (2.4, 0.1, 1.15), "bus stop roof")
    m.collider((-2.15, 1.16, -0.42), (0.06, 1.05, 0.6), "side panel W")
    m.collider((2.15, 1.16, -0.42), (0.06, 1.05, 0.6), "side panel E")

    m.origin_note = "base y=0, x -2.25..2.25, z -1..1; open front +Z"
    m.placement = {"size_m": [4.5, 2.5, 2.0], "open_front": "+Z"}
    m.notes = "Shelter walls/roof/posts colliders; bench and glass inside."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
