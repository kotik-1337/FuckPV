"""Build bv3_board - notice board 1.5x1.0 on two posts with papers (T-011)."""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_board"


def build():
    m = C.Model(ASSET_ID, "Notice board 1.5x1.0 on posts with papers and signs",
                ["mat_wood_dark", "mat_paint_green", "mat_plain_white",
                 "mat_wood_grey", "mat_metal", "mat_sign_dark",
                 "mat_sign_white", "mat_sign_yellow"])
    posts = m.part("posts", "mat_wood_dark")
    board = m.part("board", "mat_paint_green")
    papers = m.part("papers", "mat_plain_white")
    frame = m.part("frame", "mat_wood_grey")
    roof = m.part("roof", "mat_metal")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    # two posts at x=+-0.62, y 0..2.2
    for px in (-0.62, 0.62):
        m.box_bounds(posts, px - 0.05, px + 0.05, 0.0, 2.2, -0.05, 0.05)
    # board 1.5 x 1.0, y 1.0..2.0, facing +Z
    m.box_bounds(board, -0.75, 0.75, 1.0, 2.0, -0.03, 0.03)
    # frame strips
    m.box_bounds(frame, -0.79, 0.79, 2.0, 2.07, -0.05, 0.05)
    m.box_bounds(frame, -0.79, 0.79, 0.93, 1.0, -0.05, 0.05)
    m.box_bounds(frame, -0.79, -0.73, 1.0, 2.0, -0.05, 0.05)
    m.box_bounds(frame, 0.73, 0.79, 1.0, 2.0, -0.05, 0.05)
    # small metal roof
    ez = C.vnorm((0.0, 0.16, 0.35))
    ey = C.vcross(ez, (1.0, 0.0, 0.0))
    m.box_oriented(roof, (0.0, 2.2, 0.05), (1.75, 0.03, 0.42), (1.0, 0.0, 0.0),
                   ey, ez)
    # papers (slightly proud of board, deterministic)
    paper_rects = ((-0.62, -0.22, 1.62, 1.92), (-0.14, 0.24, 1.6, 1.96),
                   (0.34, 0.68, 1.66, 1.94), (-0.56, -0.18, 1.18, 1.5),
                   (0.02, 0.44, 1.14, 1.48), (0.5, 0.7, 1.12, 1.56))
    for (x0, x1, y0, y1) in paper_rects:
        m.box_bounds(papers, x0, x1, y0, y1, 0.031, 0.04)
    m.sign(signs_dark, signs_yellow, "ОБЪЯВЛЕНИЕ", (0.0, 1.94, 0.05),
           1.1, 0.14, yaw=0, thickness=0.02, text_offset=0.015,
           backing=False)
    # "ВОДЫ НЕТ" paper sign on the board
    m.text(signs_white, "ВОДЫ НЕТ", (0.2, 1.3, 0.06), 0.55, 0.12, yaw=0,
           extrude=0.006)
    m.collider((0.0, 1.0, 0.0), (0.8, 1.0, 0.1), "notice board")
    m.origin_note = "base y=0, centred x=z=0; board faces +Z"
    m.placement = {"board_m": [1.5, 1.0], "total_height_m": 2.4}
    m.notes = "Board on two posts; papers decorative; single box collider."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
