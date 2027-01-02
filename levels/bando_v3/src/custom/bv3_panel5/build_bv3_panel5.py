"""Build bv3_panel5 - 5-storey 1-464 panel building 30x11.5x15 m (T-011).

3 sections x 10 m, 5 floors x 2.7 m, plinth + parapet, panel seams, broken
dark windows, balconies, 3 entrances 1.2x2.1 with canopies, address signs
"ДОМ 1", "ПОДЪЕЗД 1", "УЛ. ЗАВОДСКАЯ", "ОСТОРОЖНО, ЗЛАЯ СОБАКА".
Local: x -15..15, z -5.75..5.75, y 0..15.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_panel5"
X0, X1 = -15.0, 15.0
Z0, Z1 = -5.75, 5.75
H = 15.0
WT = 0.35
PLINTH = 0.8
FLOOR_H = 2.7
ROOF_Y = PLINTH + 5 * FLOOR_H   # 14.3


def build():
    m = C.Model(ASSET_ID, "5-storey 1-464 panel block 30x11.5x15 with entrances and balconies",
                ["mat_concrete", "mat_concrete_light", "mat_concrete_dark",
                 "mat_brick", "mat_glass_dark", "mat_metal", "mat_rust",
                 "mat_roof_rust", "mat_wood_dark", "mat_sign_dark",
                 "mat_sign_white", "mat_sign_yellow"])
    body = m.part("body", "mat_concrete", collider=False)
    seams = m.part("panel_seams", "mat_concrete_dark")
    plinth = m.part("plinth", "mat_concrete_dark")
    windows = m.part("windows", "mat_glass_dark")
    frames = m.part("window_frames", "mat_concrete_light")
    balconies = m.part("balconies", "mat_concrete_light")
    rails = m.part("balcony_rails", "mat_metal")
    canopies = m.part("entrance_canopies", "mat_concrete_light")
    doors = m.part("doors", "mat_rust")
    roof = m.part("roof", "mat_roof_rust")
    roof_metal = m.part("roof_metal", "mat_metal")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    # main volume
    m.box_bounds(body, X0, X1, PLINTH, ROOF_Y, Z0, Z1)
    m.box_bounds(plinth, X0 - 0.05, X1 + 0.05, 0.0, PLINTH, Z0 - 0.05,
                 Z1 + 0.05)
    m.collider((0.0, H * 0.5, 0.0), (15.0, H * 0.5, 5.75), "panel block 5")
    # roof + parapet
    m.box_bounds(roof, X0 + 0.3, X1 - 0.3, ROOF_Y, ROOF_Y + 0.12,
                 Z0 + 0.3, Z1 - 0.3)
    for (a, b, c, d) in ((X0, X1, Z0, Z0 + 0.30), (X0, X1, Z1 - 0.30, Z1),
                         (X0, X0 + 0.30, Z0, Z1), (X1 - 0.30, X1, Z0, Z1)):
        m.box_bounds(seams, a, b, ROOF_Y, H, c, d)
    # roof vents
    for vx in (-8.0, 2.0, 10.0):
        m.box_bounds(roof_metal, vx - 0.35, vx + 0.35, ROOF_Y + 0.12,
                     ROOF_Y + 0.75, -0.4, 0.4)

    # panel seam lines: vertical at section joints and every ~3.2 m,
    # horizontal at each floor line
    for z in (Z1 + 0.02, Z0 - 0.02):
        for yy in [PLINTH + f * FLOOR_H for f in range(1, 5)]:
            m.box_bounds(seams, X0, X1, yy - 0.06, yy + 0.06,
                         z - 0.03, z + 0.03)
        for vx in (-15.0, -5.0, 5.0, 15.0, -10.0, 0.0, 10.0):
            m.box_bounds(seams, vx - 0.06, vx + 0.06, PLINTH, ROOF_Y,
                         z - 0.03, z + 0.03)
    for x in (X0 - 0.02, X1 + 0.02):
        for yy in [PLINTH + f * FLOOR_H for f in range(1, 5)]:
            m.box_bounds(seams, x - 0.03, x + 0.03, yy - 0.06, yy + 0.06,
                         Z0, Z1)
        for vx in (-5.75, 0.0, 5.75):
            m.box_bounds(seams, x - 0.03, x + 0.03, PLINTH, ROOF_Y,
                         vx - 0.06, vx + 0.06)

    # window grid on long facades: 3 sections x 3 windows per floor.
    # T-021: real panel-building windows - dark glass quad + flat concrete
    # frame strips (jambs, sill, lintel); 10 tris/window keeps the total
    # level triangle budget under 100k.
    def quad_z(part, x0, x1, y0, y1, z, nrm, tile=4.0):
        if nrm > 0:
            pts = [(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)]
        else:
            pts = [(x1, y0, z), (x0, y0, z), (x0, y1, z), (x1, y1, z)]
        uvs = [(p[0] / tile, p[1] / tile) for p in pts]
        m.quad(part, pts, uvs)

    def quad_x(part, x, z0, z1, y0, y1, nrm, tile=4.0):
        if nrm > 0:
            pts = [(x, y0, z1), (x, y0, z0), (x, y1, z0), (x, y1, z1)]
        else:
            pts = [(x, y0, z0), (x, y0, z1), (x, y1, z1), (x, y1, z0)]
        uvs = [(p[2] / tile, p[1] / tile) for p in pts]
        m.quad(part, pts, uvs)

    def frame_z(xc, y0, y1, face, sgn):
        x0, x1 = xc - 0.72, xc + 0.72
        zg = face + sgn * 0.025
        zf = face + sgn * 0.06
        quad_z(windows, x0, x1, y0, y1, zg, sgn)
        quad_z(frames, x0 - 0.10, x0, y0 - 0.10, y1 + 0.10, zf, sgn)
        quad_z(frames, x1, x1 + 0.10, y0 - 0.10, y1 + 0.10, zf, sgn)
        quad_z(frames, x0, x1, y1, y1 + 0.10, zf, sgn)
        quad_z(frames, x0, x1, y0 - 0.10, y0, zf, sgn)

    def frame_x(xface, y0, y1, zc, sgn):
        z0, z1 = zc - 0.72, zc + 0.72
        xg = xface + sgn * 0.025
        xf = xface + sgn * 0.06
        quad_x(windows, xg, z0, z1, y0, y1, sgn)
        quad_x(frames, xf, z0 - 0.10, z0, y0 - 0.10, y1 + 0.10, sgn)
        quad_x(frames, xf, z1, z1 + 0.10, y0 - 0.10, y1 + 0.10, sgn)
        quad_x(frames, xf, z0, z1, y1, y1 + 0.10, sgn)
        quad_x(frames, xf, z0, z1, y0 - 0.10, y0, sgn)

    sections = (-10.0, 0.0, 10.0)
    for fi in range(5):
        yb = PLINTH + fi * FLOOR_H
        for sc in sections:
            for dx in (-3.1, 0.0, 3.1):
                if fi == 0 and dx == 0.0:
                    continue  # entrance
                xc = sc + dx
                frame_z(xc, yb + 0.95, yb + 2.35, Z1, 1.0)
                frame_z(xc, yb + 0.95, yb + 2.35, Z0, -1.0)
        # end facade windows (1 per floor)
        for xe, sgn in ((X0, -1.0), (X1, 1.0)):
            frame_x(xe, yb + 0.95, yb + 2.35, 0.0, sgn)

    # balconies on selected south facade columns (sections -10 and +10)
    for fi in range(1, 5):
        yb = PLINTH + fi * FLOOR_H
        for sc, dx in ((-10.0, 3.1), (10.0, -3.1), (0.0, 3.1)):
            bx = sc + dx
            if fi == 4 and sc == 0.0:
                continue
            m.box_bounds(balconies, bx - 1.05, bx + 1.05, yb - 0.12, yb + 0.05,
                         Z1, Z1 + 0.95)
            m.box_bounds(rails, bx - 1.0, bx + 1.0, yb + 0.05, yb + 0.95,
                         Z1 + 0.9, Z1 + 0.96)
            m.box_bounds(rails, bx - 1.05, bx - 0.99, yb + 0.05, yb + 0.95,
                         Z1, Z1 + 0.95)
            m.box_bounds(rails, bx + 0.99, bx + 1.05, yb + 0.05, yb + 0.95,
                         Z1, Z1 + 0.95)
            m.box_bounds(rails, bx - 1.0, bx + 1.0, yb + 0.5, yb + 0.56,
                         Z1 + 0.9, Z1 + 0.96)
            # T-016: balcony collider matching slab + rail (was fly-through)
            m.collider((bx, yb + 0.42, Z1 + 0.47), (1.05, 0.54, 0.48),
                       "balcony")

    # entrances: door 1.2x2.1, canopy, steps, sign "ПОДЪЕЗД N"
    for pi, sc in enumerate(sections, start=1):
        m.box_bounds(doors, sc - 0.6, sc + 0.6, 0.05, 2.15, Z1 - 0.06,
                     Z1 + 0.12)
        m.box_bounds(doors, sc - 0.02, sc + 0.02, 0.05, 2.15, Z1 + 0.12,
                     Z1 + 0.2)
        m.box_bounds(canopies, sc - 1.2, sc + 1.2, 2.35, 2.55, Z1, Z1 + 1.25)
        m.box_bounds(canopies, sc - 1.0, sc + 1.0, 0.0, 0.18, Z1, Z1 + 1.1)
        m.collider((sc, 1.2, Z1 + 0.4), (1.1, 1.2, 0.5), "entrance porch")
        m.collider((sc, 2.45, Z1 + 0.625), (1.2, 0.1, 0.625),
                   "entrance canopy")
        m.sign(signs_dark, signs_white, "ПОДЪЕЗД %d" % pi,
               (sc - 1.08, 2.05, Z1 + 0.06), 0.9, 0.28, yaw=0)

    # signs
    # address plates flush on the wall face (Z1+0.06), clear of windows
    m.sign(signs_dark, signs_white, "ДОМ 1", (-13.6, 2.9, Z1 + 0.06),
           0.9, 0.4, yaw=0)
    m.sign(signs_dark, signs_yellow, "УЛ. ЗАВОДСКАЯ", (11.55, 3.7, Z1 + 0.06),
           1.5, 0.4, yaw=0)
    m.sign(signs_dark, signs_yellow, "ОСТОРОЖНО, ЗЛАЯ СОБАКА",
           (0.0, 3.7, Z1 + 0.06), 2.2, 0.38, yaw=0)

    m.origin_note = "base y=0, centred x=z=0; entrances on south (+Z)"
    m.placement = {
        "floors": 5, "floor_height_m": 2.7, "plinth_m": PLINTH,
        "sections_x": list(sections),
        "entrances": [[sc, 0.0, Z1] for sc in sections],
        "balcony_depth_m": 0.95,
    }
    m.notes = ("Single box collider; windows are dark decorative (no openings). "
               "Address signs are Russian mesh text.")
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
