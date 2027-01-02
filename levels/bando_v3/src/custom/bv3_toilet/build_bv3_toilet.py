"""Build bv3_toilet - soviet street toilet booth 2x2x2.6 (T-011)."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_toilet"


def build():
    m = C.Model(ASSET_ID, "Soviet street toilet booth 2x2x2.6",
                ["mat_brick", "mat_concrete_dark", "mat_wood_dark",
                 "mat_roof_rust", "mat_metal", "mat_rust",
                 "mat_sign_dark", "mat_sign_white"])
    walls = m.part("walls", "mat_brick")
    plinth = m.part("plinth", "mat_concrete_dark")
    roof = m.part("roof", "mat_wood_dark")
    metal = m.part("metal", "mat_metal")
    door = m.part("door", "mat_rust")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")

    hx = hz = 1.0
    holes = [(-0.05, 0.85, 0.0, 2.05)]
    m.wall_z(walls, hz, -hx, hx, 0.0, 2.35, 0.18, holes=holes)
    m.wall_z(walls, -hz, -hx, hx, 0.0, 2.35, 0.18)
    m.wall_x(walls, -hx, -hz, hz, 0.0, 2.35, 0.18)
    m.wall_x(walls, hx, -hz, hz, 0.0, 2.35, 0.18)
    m.box_bounds(plinth, -1.05, 1.05, 0.0, 0.2, -1.05, 1.05)
    m.box_bounds(plinth, -0.85, 0.85, -0.05, 0.05, -0.85, 0.85)
    m.box_bounds(roof, -1.2, 1.2, 2.35, 2.55, -1.2, 1.2)
    # vent pipe
    m.cylinder(metal, (0.55, 2.55, -0.5), (0.55, 2.95, -0.5), 0.07, seg=6)
    # door (closed)
    m.box_bounds(door, -0.05, 0.85, 0.05, 2.05, hz - 0.04, hz + 0.04)
    m.box_bounds(metal, 0.04, 0.76, 1.0, 1.1, hz + 0.04, hz + 0.08)
    m.collider((0.0, 1.275, 0.0), (1.2, 1.275, 1.2), "toilet booth")
    # T-019: on the front wall above the door (wall face z=hz+0.09),
    # below the roof slab (underside y=2.35, door top y=2.05)
    m.sign(signs_dark, signs_white, "ТУАЛЕТ", (0.0, 2.18, hz + 0.15),
           0.8, 0.24, yaw=0)

    m.origin_note = "base y=0, centred x=z=0; door on +Z"
    m.placement = {"size_m": [2.0, 2.6, 2.0]}
    m.notes = "Closed booth, single box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
