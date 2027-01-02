"""Build bv3_garages - garage box module 3.6x6.2x2.7 (closed gate, T-011).

Brick box with 3.0x2.2 metal gate on the +Z front, corrugated/bitumen roof,
plinth, number plate "БОКС №1".  Tile in rows of 7 by T-012 (3.6 m pitch).
Interior empty; closed module single box collider.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_garages"
W, D, H = 3.6, 6.2, 2.7
WT = 0.22


def build():
    m = C.Model(ASSET_ID, "Garage box module 3.6x6.2x2.7 with closed gate",
                ["mat_brick", "mat_concrete_dark", "mat_roof_rust",
                 "mat_corr_rust", "mat_metal", "mat_rust",
                 "mat_sign_dark", "mat_sign_white", "mat_sign_yellow"])
    walls = m.part("walls", "mat_brick")
    plinth = m.part("plinth", "mat_concrete_dark")
    roof = m.part("roof", "mat_roof_rust")
    gate = m.part("gate", "mat_corr_rust")
    frame = m.part("gate_frame", "mat_metal")
    rust = m.part("rust", "mat_rust")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    hx, hz = W * 0.5, D * 0.5
    gate_holes = [(-1.55, 1.55, 0.0, 2.2)]
    m.wall_z(walls, hz, -hx, hx, 0.0, H, WT, holes=gate_holes)
    m.wall_z(walls, -hz, -hx, hx, 0.0, H, WT)
    m.wall_x(walls, -hx, -hz, hz, 0.0, H, WT)
    m.wall_x(walls, hx, -hz, hz, 0.0, H, WT)
    m.box_bounds(plinth, -hx - 0.03, hx + 0.03, 0.0, 0.35, -hz - 0.03,
                 hz + 0.03)
    m.box_bounds(roof, -hx - 0.15, hx + 0.15, H, H + 0.16, -hz - 0.15,
                 hz + 0.15)
    m.box_bounds(roof, -hx - 0.1, hx + 0.1, H + 0.16, H + 0.3, -hz - 0.1,
                 hz + 0.1)
    # gate frame + corrugated gate (closed) + lock
    for gx in (-1.62, 1.62):
        m.box_bounds(frame, gx - 0.07, gx + 0.07, 0.0, 2.3, hz - 0.06,
                     hz + 0.08)
    m.box_bounds(frame, -1.62, 1.62, 2.2, 2.32, hz - 0.06, hz + 0.08)
    m.box_bounds(gate, -1.55, 1.55, 0.05, 2.2, hz - 0.03, hz + 0.04, tile=2.0)
    for fy in (0.3, 1.15, 2.05):
        m.box_bounds(frame, -1.55, 1.55, fy - 0.04, fy + 0.04, hz + 0.04,
                     hz + 0.09)
    m.box_bounds(rust, -0.16, 0.16, 1.05, 1.25, hz + 0.04, hz + 0.12)
    # single collider for closed module
    m.collider((0.0, H * 0.5, 0.0), (hx, H * 0.5, hz), "garage box closed")
    # sign "БОКС №1" above gate
    m.sign(signs_dark, signs_white, "БОКС №1", (0.0, 2.47, hz + 0.06),
           1.5, 0.32, yaw=0, thickness=0.04, text_offset=0.02)
    m.sign(signs_dark, signs_yellow, "ГАРАЖИ", (0.0, 2.47, -hz - 0.06),
           1.6, 0.32, yaw=180, thickness=0.04, text_offset=0.02)
    m.origin_note = "base y=0, centred x=z=0; gate on +Z front"
    m.placement = {"size_m": [W, H, D], "pitch_x_m": W,
                   "gate_m": [3.0, 2.2], "row_count_hint": 7}
    m.notes = ("Closed module; use bv3_garages_open for fly-in boxes. T-012 "
               "instances 14 boxes in two rows (7 each, 6 m passage).")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
