"""Build bv3_slab_stack - stack of concrete slabs 6x1.5x0.25 (6 layers)."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_slab_stack"


def build():
    m = C.Model(ASSET_ID, "Stack of concrete slabs 6x1.5x0.25 (6 layers)",
                ["mat_concrete", "mat_concrete_light", "mat_concrete_dark",
                 "mat_metal"])
    slabs = m.part("slabs", "mat_concrete")
    light = m.part("slab_edges", "mat_concrete_light")
    rebar = m.part("rebar", "mat_metal")

    offs = ((0.0, 0.0, 0.0), (0.12, 0.0, 0.08), (-0.1, 0.0, -0.06),
            (0.06, 0.0, -0.1), (-0.08, 0.0, 0.07), (0.1, 0.0, 0.02))
    for i, (dx, _, dz) in enumerate(offs):
        y0 = i * 0.25
        part = slabs if i % 2 == 0 else light
        m.box_bounds(part, -3.0 + dx, 3.0 + dx, y0, y0 + 0.25,
                     -0.75 + dz, 0.75 + dz, tile=2.0)
        # rebar loops sticking out of the ends
        for rz in (-0.4, 0.4):
            m.cylinder(rebar, (3.0 + dx, y0 + 0.12, rz + dz),
                       (3.18 + dx, y0 + 0.12, rz + dz), 0.025, seg=4,
                       caps=False)
    # one slab leaning against the stack on +X side
    ez = C.vnorm((0.45, 1.0, 0.0))
    ey = C.vcross(ez, (0.0, 0.0, 1.0))
    m.box_oriented(slabs, (3.45, 0.85, 0.2), (0.25, 0.25, 2.0),
                   ey, (0.0, 0.0, 1.0), ez)
    m.collider((0.0, 0.75, 0.0), (3.05, 0.75, 0.82), "slab stack")
    m.origin_note = "base y=0, centred x/z; stack 6 x 0.25 = 1.5 m + leaning slab"
    m.placement = {"slab_m": [6.0, 0.25, 1.5], "layers": 6, "stack_height_m": 1.5}
    m.notes = "Leaning slab is visual; stack has one box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
