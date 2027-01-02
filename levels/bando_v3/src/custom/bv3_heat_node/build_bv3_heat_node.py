"""Build bv3_heat_node - brick heat distribution chamber (теплоузел) (T-023).

3.2x2.4x2.5 m brick chamber with a fly-in doorway 0.9x2.0 on the +Z face,
concrete floor/roof, two insulated pipes + valves inside, roof vent stack.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_heat_node"


def build():
    m = C.Model(ASSET_ID, "Brick heat distribution chamber 3.2x2.4x2.5",
                ["mat_brick", "mat_concrete", "mat_metal_dark", "mat_rust"])
    brick = m.part("walls", "mat_brick")
    conc = m.part("concrete", "mat_concrete")
    metal = m.part("metal_dark", "mat_metal_dark")
    rust = m.part("pipes", "mat_rust")

    X0, X1, Z0, Z1, H, WT = -1.6, 1.6, -1.2, 1.2, 2.5, 0.25
    holes = [(-0.45, 0.45, 0.0, 2.0)]
    m.wall_x(brick, X0, Z0, Z1, 0.0, H, WT)
    m.wall_x(brick, X1, Z0, Z1, 0.0, H, WT)
    m.wall_z(brick, Z0, X0, X1, 0.0, H, WT)
    m.wall_z(brick, Z1, X0, X1, 0.0, H, WT, holes=holes)
    m.colliders_wall_x(X0, Z0, Z1, 0.0, H, WT)
    m.colliders_wall_x(X1, Z0, Z1, 0.0, H, WT)
    m.colliders_wall_z(Z0, X0, X1, 0.0, H, WT)
    m.colliders_wall_z(Z1, X0, X1, 0.0, H, WT, holes)
    m.box_bounds(conc, X0 - 0.06, X1 + 0.06, -0.06, 0.05, Z0 - 0.06,
                 Z1 + 0.06, tile=2.0)
    m.box_bounds(conc, X0 - 0.2, X1 + 0.2, H, H + 0.18, Z0 - 0.2, Z1 + 0.2,
                 tile=2.0)
    m.collider((0.0, H + 0.09, 0.0), (1.8, 0.09, 1.4), "heat node roof")
    # steel door leaf ajar + frame strip
    m.box_bounds(metal, 0.45, 0.52, 0.05, 2.0, Z1, Z1 + 0.85, tile=1.5)
    m.box_bounds(metal, -0.55, 0.55, 2.0, 2.12, Z1 + 0.02, Z1 + 0.08,
                 tile=1.5)
    # two pipes along the north wall + valves + flanges
    for pz, pr in ((-0.55, 0.12), (0.10, 0.09)):
        m.cylinder(rust, (X0 + 0.3, 1.15, pz), (X1 - 0.3, 1.15, pz), pr,
                   seg=6, caps=True, tile=1.5)
        for vx in (-0.55, 0.55):
            m.box_bounds(metal, vx - 0.09, vx + 0.09, 1.15 - pr - 0.12,
                         1.15 + pr + 0.12, pz - 0.15, pz + 0.15, tile=1.0)
    # roof vent stack
    m.cylinder(metal, (1.0, H + 0.18, -0.5), (1.0, H + 0.95, -0.5), 0.10,
               seg=6, caps=True, tile=1.0)

    m.origin_note = "base y=0, door on +Z at x -0.45..0.45, y 0..2.0"
    m.placement = {"size_m": [3.6, H + 0.18, 2.8], "door": [0.0, 0.0, Z1],
                   "door_m": [0.9, 2.0]}
    m.notes = ("Heat distribution chamber (теплоузел) with fly-in door; walls/"
               "roof colliders, pipes/valves inside.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
