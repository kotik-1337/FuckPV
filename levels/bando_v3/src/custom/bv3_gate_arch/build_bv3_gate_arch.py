"""Build bv3_gate_arch - entrance arch "ЗАВОД „ВОСХОД“", span 12 m, h=6.5.

Two brick pillars 0.7x0.7 (x=+-6.35), top beam with lit sign on both faces
"ЗАВОД „ВОСХОД“" (10.5 x 1.15), corrugated gate leaves 5.8 x 2.4 m: left
closed, right swung inward 80 deg (fly-through half).
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_gate_arch"
H = 6.5


def build():
    m = C.Model(ASSET_ID, "Entrance arch ЗАВОД ВОСХОД (span 12 m, h 6.5) with gate leaves",
                ["mat_brick", "mat_brick_light", "mat_concrete",
                 "mat_concrete_dark", "mat_corr_rust", "mat_metal",
                 "mat_rust", "mat_sign_dark", "mat_sign_white_lit",
                 "mat_sign_yellow"])
    pillars = m.part("pillars", "mat_brick")
    pillar_trim = m.part("pillar_trim", "mat_concrete")
    beam = m.part("beam", "mat_brick_light")
    beam_trim = m.part("beam_trim", "mat_concrete_dark")
    leaf_left = m.part("gate_leaf_closed", "mat_corr_rust")
    leaf_right = m.part("gate_leaf_open", "mat_corr_rust")
    gate_frame = m.part("gate_frames", "mat_metal")
    rust = m.part("rust", "mat_rust")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_lit = m.part("signs_lit", "mat_sign_white_lit")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    # pillars at x=+-6.35 (inner faces at +-6.0 => 12 m span), y 0..5.8
    for px in (-6.35, 6.35):
        m.box_bounds(pillars, px - 0.35, px + 0.35, 0.0, 5.8, -0.35, 0.35)
        m.box_bounds(pillar_trim, px - 0.45, px + 0.45, 0.0, 0.55, -0.45, 0.45)
        m.box_bounds(pillar_trim, px - 0.42, px + 0.42, 5.55, 5.85, -0.42, 0.42)
        m.collider((px, 2.9, 0.0), (0.35, 2.9, 0.35), "arch pillar")
    # top beam y 5.8..6.5 (-0.4..0.4 thick), spans x -6.9..6.9
    m.box_bounds(beam, -6.9, 6.9, 5.8, 6.5, -0.4, 0.4)
    m.box_bounds(beam_trim, -7.0, 7.0, 5.72, 5.84, -0.46, 0.46)
    m.collider((0.0, 6.15, 0.0), (6.9, 0.35, 0.4), "arch beam")

    # signs "ЗАВОД „ВОСХОД“" both sides
    m.sign(signs_dark, signs_lit, "ЗАВОД „ВОСХОД“", (0.0, 6.15, 0.47),
           10.5, 1.15, yaw=0, panel_mat="mat_sign_dark", thickness=0.10,
           text_offset=0.03, font="russo")
    m.sign(signs_dark, signs_lit, "ЗАВОД „ВОСХОД“", (0.0, 6.15, -0.47),
           10.5, 1.15, yaw=180, thickness=0.10, text_offset=0.03,
           font="russo")
    # warning plate on left pillar
    m.sign(signs_dark, signs_yellow, "РЕЖИМНЫЙ ОБЪЕКТ", (-6.35, 4.4, 0.39),
           1.5, 0.95, yaw=0, thickness=0.04, text_offset=0.02)

    # gate frame posts inside pillars
    for px in (-6.0, 6.0):
        m.box_bounds(gate_frame, px - 0.08, px + 0.08, 0.0, 2.7, -0.08, 0.08)
    m.box_bounds(gate_frame, -6.0, 6.0, 2.55, 2.72, -0.08, 0.08)
    # left leaf closed x -6.0..-0.1, y 0.1..2.55
    m.box_bounds(leaf_left, -6.0, -0.1, 0.12, 2.54, -0.05, 0.05, tile=2.0)
    for fy in (0.25, 1.33, 2.42):
        m.box_bounds(gate_frame, -6.0, -0.1, fy - 0.05, fy + 0.05,
                     -0.09, 0.09)
    m.collider((-3.05, 1.33, 0.0), (2.95, 1.33, 0.1), "gate leaf closed")
    # right leaf swung inward 80 deg (towards -Z): plane x ~ 5.93..6.03, z 0..-5.8
    m.box_bounds(leaf_right, 5.94, 6.04, 0.12, 2.54, -5.8, 0.0, tile=2.0)
    for fy in (0.25, 1.33, 2.42):
        m.box_bounds(gate_frame, 5.89, 6.09, fy - 0.05, fy + 0.05,
                     -5.8, -0.02)
    m.collider((5.99, 1.33, -2.9), (0.1, 1.33, 2.9), "gate leaf open")
    m.box_bounds(rust, 5.82, 6.1, 1.1, 1.45, -0.16, 0.16)

    m.origin_note = ("opening x -6..6 (12 m), z=0; gate hinges on pillars; "
                     "open leaf along -Z at x~6")
    m.placement = {"span_m": 12.0, "height_m": H,
                   "pillars_x": [-6.35, 6.35],
                   "clearance_under_beam_m": 5.8,
                   "closed_leaf": {"x": [-6.0, -0.1], "height": 2.54},
                   "open_leaf": {"x": [5.94, 6.04], "z": [-5.8, 0.0]}}
    m.notes = ("Right leaf open inward (-Z), left closed -> free half from x -0.1 "
               "to 5.9. Sign text is lit enamel (emissive 0.95, no halo).")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
