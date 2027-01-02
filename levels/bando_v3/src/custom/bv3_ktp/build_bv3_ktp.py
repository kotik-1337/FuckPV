"""Build bv3_ktp - KTPN-250 kiosk transformer substation 3.02x2.1x2.4 (T-023).

Concrete base, faded green-grey sheet body, double steel doors, rain canopy,
side louvres and a flat rusty roof. Sign plates are added in the zone as
atlas decals (front face z=+1.06), so the mesh carries no text triangles.
Local: width X -1.62..1.62, depth Z -1.18..1.18, height 2.38.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_ktp"


def build():
    m = C.Model(ASSET_ID, "KTPN-250 kiosk transformer substation 3.02x2.1x2.4",
                ["mat_concrete", "mat_paint_green", "mat_metal_dark",
                 "mat_roof_rust"])
    base = m.part("base", "mat_concrete")
    body = m.part("body", "mat_paint_green")
    metal = m.part("metal_dark", "mat_metal_dark")
    roof = m.part("roof", "mat_roof_rust")

    m.box_bounds(base, -1.55, 1.55, 0.0, 0.14, -1.10, 1.10, tile=2.0)
    m.box_bounds(body, -1.45, 1.45, 0.14, 2.12, -1.00, 1.00, tile=2.0)
    m.box_bounds(roof, -1.62, 1.62, 2.12, 2.28, -1.18, 1.18, tile=2.0)
    m.box_bounds(roof, -1.50, 1.50, 2.28, 2.38, -1.06, 1.06, tile=2.0)
    # double doors on the front (+Z) face
    for x0, x1 in ((-0.74, -0.04), (0.04, 0.74)):
        m.box_bounds(metal, x0, x1, 0.28, 1.98, 1.00, 1.06, tile=1.5)
    for hx in (-0.16, 0.16):
        m.box_bounds(metal, hx - 0.03, hx + 0.03, 0.95, 1.25, 1.06, 1.10,
                     tile=0.5)
    # rain canopy over the doors
    m.box_bounds(metal, -0.92, 0.92, 2.00, 2.07, 1.00, 1.42, tile=1.5)
    # ventilation louvres on both side walls
    for sx in (-1.48, 1.47):
        m.box_bounds(metal, sx - 0.03, sx + 0.03, 1.25, 1.85, -0.45, 0.45,
                     tile=1.5)
    # roof cable hood
    m.box_bounds(metal, -0.55, 0.55, 2.38, 2.52, -0.95, -0.55, tile=1.5)

    m.collider((0.0, 1.19, 0.0), (1.62, 1.19, 1.18), "ktp body")
    m.origin_note = "base y=0, body x -1.62..1.62, z -1.18..1.18, front +Z"
    m.placement = {"size_m": [3.24, 2.38, 2.36], "door_face": "+Z",
                   "door_center": [0.0, 0.0, 1.06],
                   "sign_center": [0.0, 1.65, 1.065]}
    m.notes = ("KTPN-250 kiosk substation; one box collider; front door leaves "
               "are closed (decor). Atlas warning plate added in zone.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
