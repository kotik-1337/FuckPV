"""Build bv3_greenhouse - 6x3x2.2 greenhouse frame with torn film (T-011)."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_greenhouse"


def build():
    m = C.Model(ASSET_ID, "Greenhouse 6x3x2.2 with metal frame and torn film",
                ["mat_metal", "mat_rust", "mat_canvas", "mat_wood_dark",
                 "mat_dirt"])
    frame = m.part("frame", "mat_metal")
    rust = m.part("rust", "mat_rust")
    film = m.part("film_remnants", "mat_canvas")
    beds = m.part("garden_beds", "mat_wood_dark")
    soil = m.part("soil", "mat_dirt")

    # hoops (rectangular frames) along X at -2.8, -1.4, 0, 1.4, 2.8
    for px in (-2.8, -1.4, 0.0, 1.4, 2.8):
        for pz in (-1.4, 1.4):
            m.box_bounds(frame, px - 0.04, px + 0.04, 0.0, 1.8,
                         pz - 0.04, pz + 0.04)
        m.box_bounds(frame, px - 0.04, px + 0.04, 1.8, 1.9, -1.5, 1.5)
        # roof sloped-ish: two small rafters to ridge 2.2
        m.beam(frame, (px, 1.86, -1.4), (px, 2.18, 0.0), 0.05)
        m.beam(frame, (px, 1.86, 1.4), (px, 2.18, 0.0), 0.05)
    # longitudinal rails
    for pz in (-1.4, 1.4):
        for ry in (0.5, 1.1, 1.8):
            m.beam(frame, (-2.8, ry, pz), (2.8, ry, pz), 0.045)
    m.beam(frame, (-2.8, 2.18, 0.0), (2.8, 2.18, 0.0), 0.045)
    # torn film: partial sheets on roof and south side with gaps
    ez_l = C.vnorm((0.0, 0.32, 1.4))
    ey_l = C.vcross(ez_l, (1.0, 0.0, 0.0))
    # roof panels: some remaining, one torn/missing
    m.box_oriented(film, (-1.6, 2.02, -0.7), (2.0, 0.03, 1.52),
                   (1.0, 0.0, 0.0), ey_l, ez_l)
    m.box_oriented(film, (1.5, 2.02, 0.7), (1.8, 0.03, 1.52),
                   (1.0, 0.0, 0.0), ey_l, ez_l)
    # side panels (south +Z), some torn holes
    for xa, xb, ya, yb in ((-2.8, -1.5, 0.5, 1.8), (-0.8, 0.6, 0.5, 1.4),
                           (1.6, 2.8, 0.5, 1.8)):
        m.box_bounds(film, xa, xb, ya, yb, 1.41, 1.44)
    # north side panels partial
    for xa, xb, ya, yb in ((-2.8, -1.2, 0.5, 1.8), (0.4, 2.8, 0.5, 1.2)):
        m.box_bounds(film, xa, xb, ya, yb, -1.44, -1.41)
    # end wall west partial
    m.box_bounds(film, -2.82, -2.79, 0.5, 1.8, -1.4, -0.2)
    m.box_bounds(film, -2.82, -2.79, 0.5, 1.4, 0.6, 1.4)
    # garden beds inside
    for bz in (-0.7, 0.5):
        m.box_bounds(beds, -2.4, 2.4, 0.0, 0.22, bz - 0.4, bz + 0.4)
        m.box_bounds(soil, -2.3, 2.3, 0.22, 0.27, bz - 0.32, bz + 0.32,
                     tile=2.0)
    m.collider((0.0, 1.1, 0.0), (2.85, 1.1, 1.45), "greenhouse frame")
    m.origin_note = "base y=0, x -3..3, z -1.5..1.5"
    m.placement = {"size_m": [6.0, 2.2, 3.0], "torn_film": True}
    m.notes = "Frame/torn film visual; beds inside; one box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
