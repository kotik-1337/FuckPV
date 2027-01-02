"""Build bv3_rsp_lamp - hanging industrial bell lamp RSP-05-400 (T-023)."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_rsp_lamp"


def build():
    m = C.Model(ASSET_ID, "Hanging industrial bell lamp RSP-05-400 D0.47x0.5",
                ["mat_metal_dark", "mat_cold_lamp"])
    shade = m.part("shade", "mat_metal_dark")
    lens = m.part("lens", "mat_cold_lamp")

    # suspension stem from the mount point (origin y=0) down
    m.box_bounds(shade, -0.03, 0.03, -0.30, 0.0, -0.03, 0.03, tile=1.0)
    # upper cap
    m.box_bounds(shade, -0.07, 0.07, -0.38, -0.30, -0.07, 0.07, tile=1.0)
    # bell cone (octagonal, open bottom)
    m.cylinder(shade, (0.0, -0.38, 0.0), (0.0, -0.50, 0.0), 0.10, 0.235,
               seg=8, caps=False, tile=1.0)
    # emissive lens disc facing down (both windings so it is visible from
    # below and through the open rim)
    yl = -0.505
    s = 0.15
    q = [(-s, yl, s), (s, yl, s), (s, yl, -s), (-s, yl, -s)]
    uv = [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)]
    m.quad(lens, q, uv)
    m.quad(lens, [q[0], q[3], q[2], q[1]],
           [uv[0], uv[3], uv[2], uv[1]])

    m.origin_note = "origin at ceiling mount y=0, lamp hangs to y=-0.505"
    m.placement = {"size_m": [0.47, 0.51, 0.47], "mount_y": 0.0,
                   "lens_y": -0.505}
    m.notes = ("RSP-05-400 bell lamp for interiors; no collider; lens can be "
               "overridden to mat_sodium_lamp for warm fixtures.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
