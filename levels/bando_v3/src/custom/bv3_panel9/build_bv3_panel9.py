"""Build bv3_panel9 - 9-storey 1-464 tower panel block 18x12x27 m (T-011).

Single-section 9-floor tower: plinth, 9 x 2.7 m floors, panel seams, dark
windows, balconies on south facade, entrance 1.2x2.1 with canopy, roof
parapet + vent/machine boxes to 27 m, signs "ДОМ 2", "ПОДЪЕЗД 1",
"УЛ. ЗАВОДСКАЯ".
Local: x -9..9, z -6..6, y 0..27.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import _common as C  # noqa: E402

ASSET_ID = "bv3_panel9"
X0, X1 = -9.0, 9.0
Z0, Z1 = -6.0, 6.0
H = 27.0
PLINTH = 0.8
FLOOR_H = 2.7
ROOF_Y = PLINTH + 9 * FLOOR_H   # 25.1


def build():
    m = C.Model(ASSET_ID, "9-storey 1-464 tower panel block 18x12x27",
                ["mat_concrete", "mat_concrete_light", "mat_concrete_dark",
                 "mat_glass_dark", "mat_metal", "mat_rust",
                 "mat_roof_rust", "mat_sign_dark", "mat_sign_white",
                 "mat_sign_yellow"])
    body = m.part("body", "mat_concrete")
    seams = m.part("panel_seams", "mat_concrete_dark")
    plinth = m.part("plinth", "mat_concrete_dark")
    windows = m.part("windows", "mat_glass_dark")
    frames = m.part("window_frames", "mat_concrete_light")
    balconies = m.part("balconies", "mat_concrete_light")
    rails = m.part("balcony_rails", "mat_metal")
    canopy = m.part("entrance_canopy", "mat_concrete_light")
    doors = m.part("doors", "mat_rust")
    roof = m.part("roof", "mat_roof_rust")
    roof_metal = m.part("roof_metal", "mat_metal")
    signs_dark = m.part("sign_panels", "mat_sign_dark")
    signs_white = m.part("signs_white", "mat_sign_white")
    signs_yellow = m.part("signs_yellow", "mat_sign_yellow")

    m.box_bounds(body, X0, X1, PLINTH, ROOF_Y, Z0, Z1)
    m.box_bounds(plinth, X0 - 0.05, X1 + 0.05, 0.0, PLINTH, Z0 - 0.05,
                 Z1 + 0.05)
    m.collider((0.0, H * 0.5, 0.0), (9.0, H * 0.5, 6.0), "panel tower 9")
    m.box_bounds(roof, X0 + 0.3, X1 - 0.3, ROOF_Y, ROOF_Y + 0.12,
                 Z0 + 0.3, Z1 - 0.3)
    for (a, b, c, d) in ((X0, X1, Z0, Z0 + 0.3), (X0, X1, Z1 - 0.3, Z1),
                         (X0, X0 + 0.3, Z0, Z1), (X1 - 0.3, X1, Z0, Z1)):
        m.box_bounds(seams, a, b, ROOF_Y, ROOF_Y + 0.9, c, d)
    # roof machine/vent boxes reach H=27
    m.box_bounds(roof_metal, -1.6, 1.6, ROOF_Y + 0.12, H, -1.4, 1.4)
    m.box_bounds(roof_metal, 3.2, 4.2, ROOF_Y + 0.12, H - 0.7, -2.2, -1.2)

    # seams
    for z in (Z1 + 0.02, Z0 - 0.02):
        for f in range(1, 9):
            yy = PLINTH + f * FLOOR_H
            m.box_bounds(seams, X0, X1, yy - 0.05, yy + 0.05,
                         z - 0.03, z + 0.03)
        for vx in (-9.0, -4.5, 0.0, 4.5, 9.0):
            m.box_bounds(seams, vx - 0.05, vx + 0.05, PLINTH, ROOF_Y,
                         z - 0.03, z + 0.03)
    for x, sgn in ((X0, -1.0), (X1, 1.0)):
        for f in range(1, 9):
            yy = PLINTH + f * FLOOR_H
            m.box_bounds(seams, x + sgn * 0.02 - 0.03, x + sgn * 0.02 + 0.03,
                         yy - 0.05, yy + 0.05, Z0, Z1)
        for vz in (-6.0, -2.0, 2.0, 6.0):
            m.box_bounds(seams, x + sgn * 0.02 - 0.03, x + sgn * 0.02 + 0.03,
                         PLINTH, ROOF_Y, vz - 0.05, vz + 0.05)

    # windows: south/north 4 columns, floors 0..8 (ground centre skipped).
    # T-021: dark glass quad + flat concrete frame strips (jambs/sill/
    # lintel), 10 tris per window.
    def quad_z(part, x0, x1, y0, y1, z, nrm, tile=4.0):
        if nrm > 0:
            pts = [(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)]
        else:
            pts = [(x1, y0, z), (x0, y0, z), (x0, y1, z), (x1, y1, z)]
        m.quad(part, pts, [(p[0] / tile, p[1] / tile) for p in pts])

    def quad_x(part, x, z0, z1, y0, y1, nrm, tile=4.0):
        if nrm > 0:
            pts = [(x, y0, z1), (x, y0, z0), (x, y1, z0), (x, y1, z1)]
        else:
            pts = [(x, y0, z0), (x, y0, z1), (x, y1, z1), (x, y1, z0)]
        m.quad(part, pts, [(p[2] / tile, p[1] / tile) for p in pts])

    def frame_z(xc, y0, y1, face, sgn):
        x0, x1 = xc - 0.68, xc + 0.68
        zg, zf = face + sgn * 0.025, face + sgn * 0.06
        quad_z(windows, x0, x1, y0, y1, zg, sgn)
        quad_z(frames, x0 - 0.10, x0, y0 - 0.10, y1 + 0.10, zf, sgn)
        quad_z(frames, x1, x1 + 0.10, y0 - 0.10, y1 + 0.10, zf, sgn)
        quad_z(frames, x0, x1, y1, y1 + 0.10, zf, sgn)
        quad_z(frames, x0, x1, y0 - 0.10, y0, zf, sgn)

    def frame_x(xface, y0, y1, zc, sgn):
        z0, z1 = zc - 0.68, zc + 0.68
        xg, xf = xface + sgn * 0.025, xface + sgn * 0.06
        quad_x(windows, xg, z0, z1, y0, y1, sgn)
        quad_x(frames, xf, z0 - 0.10, z0, y0 - 0.10, y1 + 0.10, sgn)
        quad_x(frames, xf, z1, z1 + 0.10, y0 - 0.10, y1 + 0.10, sgn)
        quad_x(frames, xf, z0, z1, y1, y1 + 0.10, sgn)
        quad_x(frames, xf, z0, z1, y0 - 0.10, y0, sgn)

    xs = (-6.4, -2.2, 2.2, 6.4)
    for fi in range(9):
        yb = PLINTH + fi * FLOOR_H
        for xi, xc in enumerate(xs):
            if fi == 0 and xi in (1, 2):
                continue
            frame_z(xc, yb + 0.95, yb + 2.35, Z1, 1.0)
            frame_z(xc, yb + 0.95, yb + 2.35, Z0, -1.0)
        # end windows
        for xe, sgn in ((X0, -1.0), (X1, 1.0)):
            frame_x(xe, yb + 0.95, yb + 2.35, 0.0, sgn)

    # balconies on south facade at x=-2.2 / 2.2 columns (floors 1..8)
    for fi in range(1, 9):
        yb = PLINTH + fi * FLOOR_H
        for bx in ((-2.2,), (2.2,))[0] if fi % 2 == 0 else ((2.2,),)[0]:
            m.box_bounds(balconies, bx - 1.0, bx + 1.0, yb - 0.12, yb + 0.05,
                         Z1, Z1 + 0.9)
            m.box_bounds(rails, bx - 0.96, bx + 0.96, yb + 0.05, yb + 0.95,
                         Z1 + 0.86, Z1 + 0.92)
            m.box_bounds(rails, bx - 1.0, bx - 0.94, yb + 0.05, yb + 0.95,
                         Z1, Z1 + 0.9)
            m.box_bounds(rails, bx + 0.94, bx + 1.0, yb + 0.05, yb + 0.95,
                         Z1, Z1 + 0.9)
            m.collider((bx, yb + 0.42, Z1 + 0.45), (1.0, 0.54, 0.46),
                       "balcony")

    # entrance
    m.box_bounds(doors, -0.6, 0.6, 0.05, 2.15, Z1 - 0.06, Z1 + 0.12)
    m.box_bounds(doors, -0.02, 0.02, 0.05, 2.15, Z1 + 0.12, Z1 + 0.2)
    m.box_bounds(canopy, -1.2, 1.2, 2.35, 2.55, Z1, Z1 + 1.25)
    m.box_bounds(canopy, -1.0, 1.0, 0.0, 0.18, Z1, Z1 + 1.1)
    m.collider((0.0, 1.2, Z1 + 0.4), (1.1, 1.2, 0.5), "entrance porch")
    m.collider((0.0, 2.45, Z1 + 0.625), (1.2, 0.1, 0.625),
               "entrance canopy")

    # address plates flush on the wall face (Z1+0.06), clear of openings
    m.sign(signs_dark, signs_white, "ПОДЪЕЗД 1", (1.05, 1.98, Z1 + 0.06),
           0.8, 0.28, yaw=0)
    m.sign(signs_dark, signs_white, "ДОМ 2", (-8.4, 2.9, Z1 + 0.06),
           0.85, 0.38, yaw=0)
    m.sign(signs_dark, signs_yellow, "УЛ. ЗАВОДСКАЯ", (5.6, 3.7, Z1 + 0.06),
           2.2, 0.4, yaw=0)

    m.origin_note = "base y=0, centred x=z=0; entrance on south (+Z)"
    m.placement = {
        "floors": 9, "floor_height_m": 2.7, "plinth_m": PLINTH,
        "entrance": [0.0, 0.0, Z1],
        "roof_y": ROOF_Y,
    }
    m.notes = "Single box collider; windows decorative."
    return m


if __name__ == "__main__":
    out_dir, blend_out = C.parse_common_args()
    C.finish(build(), out_dir, blend_out)
