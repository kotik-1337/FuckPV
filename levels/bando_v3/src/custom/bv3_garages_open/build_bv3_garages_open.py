"""Build bv3_garages_open - open garage box module 3.6x6.2x2.7 (fly-in).

Same shell as bv3_garages but the gate is removed (folded aside) and the
interior is empty and flyable: internal 3.16 x 2.36 x 5.76 m, rear wall with
shelf, wall colliders around the 3.0x2.2 opening.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_garages_open"
W, D, H = 3.6, 6.2, 2.7
WT = 0.22


def build():
    m = C.Model(ASSET_ID, "Open garage box module 3.6x6.2x2.7 (fly-in interior)",
                ["mat_brick", "mat_concrete_dark", "mat_concrete",
                 "mat_roof_rust", "mat_corr_rust", "mat_metal",
                 "mat_wood_dark", "mat_rubber", "mat_sign_dark",
                 "mat_sign_yellow"])
    walls = m.part("walls", "mat_brick")
    plinth = m.part("plinth", "mat_concrete_dark")
    floor = m.part("floor", "mat_concrete")
    roof = m.part("roof", "mat_roof_rust")
    gate = m.part("gate_open", "mat_corr_rust")
    frame = m.part("gate_frame", "mat_metal")
    shelf = m.part("shelf", "mat_wood_dark")
    rubber = m.part("tyres", "mat_rubber")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    hx, hz = W * 0.5, D * 0.5
    gate_holes = [(-1.55, 1.55, 0.0, 2.2)]
    m.wall_z(walls, hz, -hx, hx, 0.0, H, WT, holes=gate_holes)
    m.wall_z(walls, -hz, -hx, hx, 0.0, H, WT)
    m.wall_x(walls, -hx, -hz, hz, 0.0, H, WT)
    m.wall_x(walls, hx, -hz, hz, 0.0, H, WT)
    m.box_bounds(floor, -hx + WT, hx - WT, -0.05, 0.05, -hz + WT, hz)
    m.box_bounds(plinth, -hx - 0.03, hx + 0.03, 0.0, 0.35, -hz - 0.03,
                 hz + 0.03)
    m.box_bounds(roof, -hx - 0.15, hx + 0.15, H, H + 0.16, -hz - 0.15,
                 hz + 0.15)
    m.box_bounds(roof, -hx - 0.1, hx + 0.1, H + 0.16, H + 0.3, -hz - 0.1,
                 hz + 0.1)
    for gx in (-1.62, 1.62):
        m.box_bounds(frame, gx - 0.07, gx + 0.07, 0.0, 2.3, hz - 0.06,
                     hz + 0.08)
    m.box_bounds(frame, -1.62, 1.62, 2.2, 2.32, hz - 0.06, hz + 0.08)
    # gate leaf folded outward against the east wall (open)
    m.box_bounds(gate, hx + 0.02, hx + 0.10, 0.1, 2.15, hz - 2.8, hz - 0.05,
                 tile=2.0)
    # shelf at the rear wall inside
    m.box_bounds(shelf, -1.3, 1.3, 1.4, 1.48, -hz + WT + 0.02,
                 -hz + WT + 0.5)
    m.box_bounds(shelf, -1.3, -1.24, 0.0, 1.4, -hz + WT + 0.02,
                 -hz + WT + 0.5)
    m.box_bounds(shelf, 1.24, 1.3, 0.0, 1.4, -hz + WT + 0.02,
                 -hz + WT + 0.5)
    # T-023 garage clutter: workbench on the west wall, tyre stack, canister,
    # wooden crate (small decor - no colliders; workbench gets one)
    m.box_bounds(shelf, -hz * 0.0 - 1.52, -1.02, 0.80, 0.86, 0.2, 1.8)
    for bz in (0.25, 1.70):
        m.box_bounds(shelf, -1.48, -1.36, 0.05, 0.80, bz, bz + 0.10)
    m.cylinder(rubber, (0.95, 0.05, -1.90), (0.95, 0.39, -1.90), 0.32,
               seg=8, caps=True, tile=1.5)
    m.box_bounds(frame, 0.60, 0.95, 0.05, 0.60, -0.45, -0.15)
    m.box_bounds(shelf, -0.25, 0.45, 0.05, 0.65, 0.60, 1.25)
    m.collider((-1.27, 0.45, 1.0), (0.28, 0.45, 0.82), "garage workbench")
    # colliders around the opening + hollow interior
    m.colliders_wall_z(hz, -hx, hx, 0.0, H, WT, gate_holes)
    m.colliders_wall_z(-hz, -hx, hx, 0.0, H, WT)
    m.colliders_wall_x(-hx, -hz, hz, 0.0, H, WT)
    m.colliders_wall_x(hx, -hz, hz, 0.0, H, WT)
    m.collider((0.0, H + 0.1, 0.0), (hx + 0.1, 0.15, hz + 0.1), "roof slab")

    m.sign(signs_dark, signs_yellow, "БОКС №2", (0.0, 2.47, hz + 0.06),
           1.5, 0.32, yaw=0, thickness=0.04, text_offset=0.02)
    m.sign(signs_dark, signs_yellow, "ВОРОТА НЕ ЗАКРЫВАТЬ", (0.0, 2.02, -hz + WT + 0.12),
           2.4, 0.36, yaw=0, thickness=0.04, text_offset=0.02)
    m.origin_note = "base y=0, centred x=z=0; open gate on +Z front"
    m.placement = {"size_m": [W, H, D], "pitch_x_m": W,
                   "opening_m": [3.0, 2.2],
                   "interior_m": [W - 2 * WT, 2.4, D - 2 * WT]}
    m.notes = ("Fly-in box: walls/roof/workbench colliders; gate folded outside "
               "east wall; T-023 interior clutter (workbench, tyre, canister, "
               "crate, shelf with signs).")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
