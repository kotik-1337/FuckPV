"""Build bv3_techpanel - techpunk electrical node (relay cabinet + switchboard, T-022).

Soviet relay cabinet RП-21 style (1.2x0.6x1.8 m) with recessed panel, relay
rows and handles, plus a 0.6x0.4x1.2 m instrument switchboard with gauges and
a small homemade side box. Dark/green enamel, non-emissive. Local: front +Z.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_techpanel"


def build():
    m = C.Model(ASSET_ID, "Techpunk relay cabinet and instrument switchboard",
                ["mat_metal_dark", "mat_metal", "mat_paint_green",
                 "mat_metal_light", "mat_glass_dark", "mat_paint_yellow"])
    dark = m.part("cabinet", "mat_metal_dark")
    metal = m.part("gear", "mat_metal")
    green = m.part("paint", "mat_paint_green")
    light = m.part("light", "mat_metal_light")
    glass = m.part("glass", "mat_glass_dark")
    yellow = m.part("yellow", "mat_paint_yellow")

    # relay cabinet body (x -1.15..-0.15, z 0..0.55)
    m.box_bounds(dark, -1.15, -0.15, 0.0, 1.80, 0.0, 0.50, tile=2.0)
    m.box_bounds(green, -1.15, -0.15, 1.80, 1.88, -0.02, 0.55, tile=2.0)
    # recessed front panel + door frame
    m.box_bounds(metal, -1.08, -0.22, 0.18, 1.66, 0.50, 0.54, tile=2.0)
    m.box_bounds(dark, -1.11, -0.19, 0.14, 0.20, 0.48, 0.56, tile=2.0)
    m.box_bounds(dark, -1.11, -0.19, 1.64, 1.70, 0.48, 0.56, tile=2.0)
    m.box_bounds(dark, -1.15, -1.09, 0.14, 1.70, 0.48, 0.56, tile=2.0)
    m.box_bounds(dark, -0.21, -0.15, 0.14, 1.70, 0.48, 0.56, tile=2.0)
    # rows of relays / terminal blocks
    for row, y in enumerate((0.42, 0.78, 1.14)):
        m.box_bounds(light, -1.04, -0.26, y, y + 0.06, 0.54, 0.58, tile=1.0)
        for k in range(6):
            rx = -1.00 + k * 0.125
            m.box_bounds(dark, rx - 0.035, rx + 0.035, y + 0.08,
                         y + 0.20, 0.54, 0.60, tile=1.0)
            m.box_bounds(yellow, rx - 0.012, rx + 0.012, y + 0.11,
                         y + 0.16, 0.60, 0.615, tile=1.0)
    # door handles + hinges
    m.box_bounds(metal, -0.28, -0.24, 0.86, 1.06, 0.56, 0.61, tile=1.0)
    m.box_bounds(metal, -1.16, -1.13, 0.35, 0.42, 0.50, 0.55, tile=1.0)
    m.box_bounds(metal, -1.16, -1.13, 1.35, 1.42, 0.50, 0.55, tile=1.0)
    # instrument switchboard (x -0.05..0.60, z 0..0.40, h 1.25)
    m.box_bounds(green, -0.05, 0.60, 0.0, 1.20, 0.0, 0.40, tile=2.0)
    m.box_bounds(metal, 0.00, 0.55, 0.72, 1.12, 0.40, 0.44, tile=1.0)
    # gauges (ammeter/voltmeter) as small cylinders on the panel face
    for gx in (0.12, 0.285, 0.45):
        m.cylinder(metal, (gx, 0.98, 0.44), (gx, 0.98, 0.48), 0.075,
                   seg=8, tile=1.0)
        m.cylinder(glass, (gx, 0.98, 0.48), (gx, 0.98, 0.49), 0.055,
                   seg=8, tile=1.0)
    # knife switch and small breaker handles
    m.box_bounds(dark, 0.06, 0.14, 0.38, 0.62, 0.40, 0.46, tile=1.0)
    m.box_bounds(metal, 0.08, 0.12, 0.44, 0.58, 0.46, 0.53, tile=1.0)
    for k in range(3):
        m.box_bounds(yellow, 0.24 + k * 0.09, 0.30 + k * 0.09,
                     0.52, 0.60, 0.40, 0.46, tile=1.0)
    # small homemade board on top of the switchboard
    m.box_bounds(dark, 0.68, 0.96, 0.86, 1.40, 0.05, 0.32, tile=1.0)
    m.box_bounds(light, 0.71, 0.93, 0.92, 1.34, 0.32, 0.35, tile=1.0)
    m.box_bounds(dark, 0.78, 0.86, 1.02, 1.22, 0.35, 0.38, tile=1.0)
    m.box_bounds(metal, 0.78, 0.86, 0.90, 0.95, 0.35, 0.39, tile=1.0)

    m.collider((-0.65, 0.90, 0.27), (0.53, 0.90, 0.29),
               "relay cabinet")
    m.collider((0.40, 0.60, 0.19), (0.34, 0.60, 0.21),
               "instrument switchboard")
    m.origin_note = "base y=0; front +Z; cabinet at -X, switchboard at +X"
    m.placement = {"size_m": [2.15, 0.6, 1.88]}
    m.notes = "Techpunk electrical node: relay cabinet + gauges + homemade board."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
