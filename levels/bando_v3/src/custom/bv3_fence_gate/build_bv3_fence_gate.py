"""Build bv3_fence_gate - service gate in the high wooden fence (7 m opening).

Brick pillars 0.6x0.6x6.5 at x=+-3.8, wooden/metal gate leaves 7 m wide,
3.6 m high (one leaf closed, one swung inward 85 deg), crossbar with sign
"РЕЖИМНЫЙ ОБЪЕКТ", plates "ШТРАФ" and "ПОСТОРОННИМ ВХОД ВОСПРЕЩЁН".
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_fence_gate"


def build():
    m = C.Model(ASSET_ID, "Service gate 7 m in wooden fence with brick pillars and signs",
                ["mat_brick", "mat_brick_soot", "mat_concrete",
                 "mat_wood_fence", "mat_wood_grey", "mat_wood_dark",
                 "mat_metal", "mat_rust", "mat_sign_dark",
                 "mat_sign_white", "mat_sign_yellow", "mat_sign_red"])
    pillars = m.part("pillars", "mat_brick")
    pillar_caps = m.part("pillar_caps", "mat_concrete")
    gate_wood = m.part("gate_wood", "mat_wood_fence")
    gate_wood2 = m.part("gate_wood_grey", "mat_wood_grey")
    gate_frame = m.part("gate_frame", "mat_metal")
    rust = m.part("gate_rust", "mat_rust")
    rail = m.part("top_rail", "mat_wood_dark")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")
    signs_red = m.part("signs_red", "mat_sign_red")

    # brick pillars 0.6x0.6x6.5 at x=+-3.8, z 0
    for px in (-3.8, 3.8):
        m.box_bounds(pillars, px - 0.3, px + 0.3, 0.0, 6.1, -0.3, 0.3)
        m.box_bounds(pillar_caps, px - 0.38, px + 0.38, 6.1, 6.5, -0.38, 0.38)
        m.collider((px, 3.25, 0.0), (0.3, 3.25, 0.3), "fence gate pillar")
    # top rail connecting pillars at y=4.4..4.6 with gap for sign
    m.box_bounds(rail, -3.5, 3.5, 4.25, 4.5, -0.12, 0.12)

    # left (west) closed leaf x -3.5..-0.05, y 0.15..3.65, z +-0.05
    leaf_l = gate_wood
    # vertical boards ~0.2 wide across 3.4 m
    x = -3.42
    i = 0
    while x < -0.12:
        part = leaf_l if i % 2 == 0 else gate_wood2
        m.box_bounds(part, x, x + 0.19, 0.2, 3.6, -0.05, 0.05)
        x += 0.215
        i += 1
    # frame bars on closed leaf
    for fy in (0.35, 1.85, 3.45):
        m.box_bounds(gate_frame, -3.5, -0.05, fy - 0.07, fy + 0.07,
                     -0.09, 0.09)
    m.box_bounds(gate_frame, -3.5, -3.36, 0.2, 3.6, -0.09, 0.09)
    m.box_bounds(gate_frame, -0.19, -0.05, 0.2, 3.6, -0.09, 0.09)
    m.collider((-1.78, 1.9, 0.0), (1.72, 1.9, 0.1), "closed gate leaf")

    # right (east) leaf swung inward (north, -Z) 85 deg: along z -3.4..0
    # hinge at (3.5, 0); leaf plane at x ~3.44..3.56
    z = -3.38
    i = 0
    while z < -0.08:
        part = gate_wood2 if i % 2 == 0 else gate_wood
        m.box_bounds(part, 3.40, 3.50, 0.2, 3.6, z, z + 0.19)
        z += 0.215
        i += 1
    for fy in (0.35, 1.85, 3.45):
        m.box_bounds(gate_frame, 3.36, 3.54, fy - 0.07, fy + 0.07,
                     -3.4, -0.05)
    m.collider((3.45, 1.9, -1.72), (0.1, 1.9, 1.7), "open gate leaf")
    # hinge posts/bolts
    for hy in (0.8, 2.9):
        m.box_bounds(rust, 3.25, 3.42, hy - 0.08, hy + 0.08, -0.12, 0.12)

    # signs
    m.sign(signs_dark, signs_yellow, "РЕЖИМНЫЙ ОБЪЕКТ", (0.0, 4.79, 0.16),
           3.2, 0.55, yaw=0)
    m.sign(signs_dark, signs_yellow, "ПОСТОРОННИМ ВХОД ВОСПРЕЩЁН",
           (-1.78, 2.6, 0.09), 2.8, 0.45, yaw=0, thickness=0.04,
           text_offset=0.02)
    m.sign(signs_dark, signs_yellow, "ШТРАФ", (3.8, 2.3, 0.34), 0.9, 0.4,
           yaw=0, thickness=0.04, text_offset=0.02)
    m.sign(signs_dark, signs_white, "ШТРАФ", (3.8, 2.3, -0.34), 0.9, 0.4,
           yaw=180, thickness=0.04, text_offset=0.02)

    m.origin_note = "gate opening centred x -3.5..3.5, z=0; pillars at x=+-3.8"
    m.placement = {"opening_m": 7.0, "gate_height_m": 3.6,
                   "pillar_height_m": 6.5,
                   "closed_leaf": {"x": [-3.5, -0.05]},
                   "open_leaf": {"x": [3.40, 3.50], "z": [-3.4, -0.05]}}
    m.notes = ("Left leaf closed; right leaf open inward (-Z), leaving a 3.5 m "
               "passable half. Colliders per pillar and leaf.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
