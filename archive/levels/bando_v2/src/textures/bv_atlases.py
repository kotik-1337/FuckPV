#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""bv_atlases.py - atlas / decal / sprite generators for bando_v2 (T-005c).

Covers the non-tileable slots T19..T24:

* T19 radial glow (+ star-flare variant)
* T20 neon sign atlas 512x256 (2x2 cells: NODE-9 / SHOP-03 / OPEN / arrow)
* T21 graffiti atlas 512x512 (2 cols x 4 rows, 8 tags)
* T22 zone sign atlas 512x512 (4x4: Z01..Z14 + hazard + exit)
* T23 route arrow decal 128 (cyan / magenta)
* T24 prop atlas 512x512 (4x4 cells of 128, opaque retro prop icons)

All drawing uses the project 5x7 font and deterministic hashing only.
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent


def _find_repo_root(start: Path) -> Path:
    p = start
    for _ in range(8):
        if (p / "tools" / "mtool.py").is_file():
            return p
        p = p.parent
    raise SystemExit("bv_atlases: cannot locate repo root")


REPO_ROOT = _find_repo_root(HERE)
_TOOLS = REPO_ROOT / "tools"
if str(_TOOLS) not in sys.path:
    sys.path.insert(0, str(_TOOLS))

from mtgen import texcore as tc  # noqa: E402

COLOR_RGB = tc.COLOR_RGB
COLOR_RGBA = tc.COLOR_RGBA

# palette (mirrors gen_bv_textures.C; kept local so this module is standalone)
P = {
    "magenta": "#ff2d95", "magenta2": "#ff5cb0", "cyan": "#37e6ff",
    "cyan_dim": "#2aa7bd", "cold": "#8fdcff", "amber": "#ffb04a",
    "warm": "#ffd9a0", "hot": "#f4fbff",
    "plate": "#222a30", "plate2": "#2c363d", "border": "#d0a02e",
    "text": "#e9e3d2", "red": "#d2453a", "ink": "#14181c",
    "orange": "#ff7a2f", "ochre": "#e0b13e", "offwhite": "#ece6d6",
    "bordeaux": "#8e2f46", "green": "#8fb24a",
    "prop_bg": "#3b4043", "prop_panel": "#454b4e",
    "rust": "#9a4f28", "steel": "#5e676c", "steel_hi": "#8b9499",
    "wood": "#8a7658", "wood_dk": "#5f503c", "tire": "#2c2d2e",
    "cone": "#c25a2a", "blue": "#3f5f78", "jerry": "#4f7a3a",
    "redbox": "#a83a2c", "yellow": "#d0a02e",
}


def hx(key: str):
    return tc.hexrgb(P[key])


def rgba(key: str, a: int = 255):
    r, g, b = hx(key)
    return (r, g, b, a)


# ------------------------------------------------------------------ compositing
def blur_rgba(src: bytes, w: int, h: int, radius: int) -> bytes:
    """Separable box blur of an RGBA buffer (edge-clamped)."""
    if radius <= 0:
        return bytes(src)
    n = 2 * radius + 1
    tmp = bytearray(len(src))
    out = bytearray(len(src))
    for y in range(h):
        row = y * w
        for x in range(w):
            rs = gs = bs = as_ = 0
            for k in range(-radius, radius + 1):
                xx = x + k
                if xx < 0:
                    xx = 0
                elif xx >= w:
                    xx = w - 1
                i = (row + xx) * 4
                rs += src[i]
                gs += src[i + 1]
                bs += src[i + 2]
                as_ += src[i + 3]
            o = (row + x) * 4
            tmp[o] = rs // n
            tmp[o + 1] = gs // n
            tmp[o + 2] = bs // n
            tmp[o + 3] = as_ // n
    for y in range(h):
        for x in range(w):
            rs = gs = bs = as_ = 0
            for k in range(-radius, radius + 1):
                yy = y + k
                if yy < 0:
                    yy = 0
                elif yy >= h:
                    yy = h - 1
                i = (yy * w + x) * 4
                rs += tmp[i]
                gs += tmp[i + 1]
                bs += tmp[i + 2]
                as_ += tmp[i + 3]
            o = (y * w + x) * 4
            out[o] = rs // n
            out[o + 1] = gs // n
            out[o + 2] = bs // n
            out[o + 3] = as_ // n
    return bytes(out)


def blit_over(dst: "tc.Canvas", src: "tc.Canvas", dx: int, dy: int) -> None:
    """Source-over alpha composite of src Canvas onto dst Canvas."""
    for y in range(src.h):
        ty = dy + y
        if ty < 0 or ty >= dst.h:
            continue
        for x in range(src.w):
            tx = dx + x
            if tx < 0 or tx >= dst.w:
                continue
            sp = src.get(x, y)
            if sp is None or sp[3] == 0:
                continue
            dp = dst.get(tx, ty)
            if dp is None:
                continue
            sa = sp[3]
            da = dp[3]
            if da == 0:
                dst.set(tx, ty, sp)
                continue
            wa = (da * (255 - sa)) // 255
            a = sa + wa
            if a <= 0:
                continue
            r = (sp[0] * sa + dp[0] * wa) // a
            g = (sp[1] * sa + dp[1] * wa) // a
            b = (sp[2] * sa + dp[2] * wa) // a
            dst.set(tx, ty, (r, g, b, a))


def blit_bytes_over(dst: "tc.Canvas", src: bytes, sw: int, sh: int,
                    dx: int, dy: int) -> None:
    for y in range(sh):
        ty = dy + y
        if ty < 0 or ty >= dst.h:
            continue
        for x in range(sw):
            tx = dx + x
            if tx < 0 or tx >= dst.w:
                continue
            i = (y * sw + x) * 4
            sa = src[i + 3]
            if sa == 0:
                continue
            sp = (src[i], src[i + 1], src[i + 2], sa)
            dp = dst.get(tx, ty)
            if dp is None or dp[3] == 0:
                dst.set(tx, ty, sp)
                continue
            da = dp[3]
            wa = (da * (255 - sa)) // 255
            a = sa + wa
            if a <= 0:
                continue
            r = (sp[0] * sa + dp[0] * wa) // a
            g = (sp[1] * sa + dp[1] * wa) // a
            b = (sp[2] * sa + dp[2] * wa) // a
            dst.set(tx, ty, (r, g, b, a))


def rich_text(c: "tc.Canvas", cx: int, y: int, segments, scale: int) -> int:
    """Draw centered multi-colour text; returns total width."""
    full = "".join(t for t, _ in segments)
    total = tc.text_width(full, scale)
    x = cx - total // 2
    for text, col in segments:
        c.text(x, y, text, col, scale, "left")
        x += len(text) * 6 * scale
    return total


def outlined_text(c: "tc.Canvas", cx: int, y: int, text: str, scale: int,
                  fill, outline, ow: int = 1) -> None:
    total = tc.text_width(text, scale)
    x = cx - total // 2
    for ox in range(-ow, ow + 1):
        for oy in range(-ow, ow + 1):
            if ox == 0 and oy == 0:
                continue
            c.text(x + ox, y + oy, text, outline, scale, "left")
    c.text(x, y, text, fill, scale, "left")


def disc(c: "tc.Canvas", cx: int, cy: int, r: int, col) -> None:
    for y in range(cy - r, cy + r + 1):
        for x in range(cx - r, cx + r + 1):
            if (x - cx) ** 2 + (y - cy) ** 2 <= r * r:
                c.set(x, y, col)


def ring(c: "tc.Canvas", cx: int, cy: int, r_out: int, r_in: int, col) -> None:
    for y in range(cy - r_out, cy + r_out + 1):
        for x in range(cx - r_out, cx + r_out + 1):
            d2 = (x - cx) ** 2 + (y - cy) ** 2
            if r_in * r_in <= d2 <= r_out * r_out:
                c.set(x, y, col)


# Deterministic integer unit-circle tables (no float trig in generation).
_COS8 = (1000, 707, 0, -707, -1000, -707, 0, 707)
_SIN8 = (0, 707, 1000, 707, 0, -707, -1000, -707)
_COS6 = (1000, 500, -500, -1000, -500, 500)
_SIN6 = (0, 866, 866, 0, -866, -866)


# =================================================================== T20 neon
def _tube_border(glow: "tc.Canvas", core: "tc.Canvas", x0, y0, x1, y1,
                  gcol, ccol) -> None:
    # thick glow stroke
    glow.fill_rect(x0, y0, x1, y0 + 4, gcol)
    glow.fill_rect(x0, y1 - 4, x1, y1, gcol)
    glow.fill_rect(x0, y0, x0 + 4, y1, gcol)
    glow.fill_rect(x1 - 4, y0, x1, y1, gcol)
    # crisp thin core
    core.fill_rect(x0 + 2, y0 + 2, x1 - 2, y0 + 3, ccol)
    core.fill_rect(x0 + 2, y1 - 3, x1 - 2, y1 - 2, ccol)
    core.fill_rect(x0 + 2, y0 + 2, x0 + 3, y1 - 2, ccol)
    core.fill_rect(x1 - 3, y0 + 2, x1 - 2, y1 - 2, ccol)


def _neon_arrow(c: "tc.Canvas", col) -> None:
    # shaft + head (filled), within 256x128
    c.fill_rect(46, 54, 152, 76, col)
    c.fill_poly([(138, 26), (214, 65), (138, 104), (156, 65)], col)


def _neon_cell(kind: str, seed: int) -> "tc.Canvas":
    w = h = 0  # cell fixed 256x128
    CW, CH = 256, 128
    cell = tc.Canvas(CW, CH, 4, (0, 0, 0, 0))
    glow = tc.Canvas(CW, CH, 4, (0, 0, 0, 0))
    core = tc.Canvas(CW, CH, 4, (0, 0, 0, 0))
    mag = rgba("magenta")
    mag_hot = (255, 214, 238, 255)
    cy = rgba("cyan")
    cy_hot = (214, 250, 255, 255)
    cold = rgba("cold")
    cold_hot = (232, 248, 255, 255)
    amb = rgba("amber")
    amb_hot = (255, 240, 214, 255)
    white = rgba("hot")

    # subtle dark backing plate so the sign reads on bright walls
    cell.fill_rect(6, 6, CW - 7, CH - 7, (16, 20, 26, 214))

    if kind == "node9":
        _tube_border(glow, core, 10, 10, CW - 11, CH - 11, mag, mag_hot)
        rich_text(glow, CW // 2, 30,
                  [("NODE", mag), ("-9", cy)], 5)
        rich_text(core, CW // 2, 30,
                  [("NODE", mag_hot), ("-9", cy_hot)], 5)
        rich_text(glow, CW // 2, 86, [("NORTH NODE", cy)], 2)
        rich_text(core, CW // 2, 86, [("NORTH NODE", cy_hot)], 2)
        glow.fill_rect(42, 79, 64, 81, mag)
        glow.fill_rect(CW - 65, 79, CW - 43, 81, cy)
        core.fill_rect(42, 79, 64, 80, mag_hot)
        core.fill_rect(CW - 65, 79, CW - 43, 80, cy_hot)
    elif kind == "shop03":
        _tube_border(glow, core, 10, 10, CW - 11, CH - 11, cold, cold_hot)
        rich_text(glow, CW // 2, 34,
                  [("SHOP-", cold), ("03", white)], 4)
        rich_text(core, CW // 2, 34,
                  [("SHOP-", cold_hot), ("03", white)], 4)
        rich_text(glow, CW // 2, 84, [("EAST HALL", amb)], 2)
        rich_text(core, CW // 2, 84, [("EAST HALL", amb_hot)], 2)
    elif kind == "open":
        _tube_border(glow, core, 10, 10, CW - 11, CH - 11, amb, amb_hot)
        rich_text(glow, CW // 2, 26, [("OPEN", amb)], 7)
        rich_text(core, CW // 2, 26, [("OPEN", amb_hot)], 7)
        rich_text(glow, CW // 2, 92, [("24 H", cy)], 2)
        rich_text(core, CW // 2, 92, [("24 H", cy_hot)], 2)
    else:  # arrow
        _tube_border(glow, core, 10, 10, CW - 11, CH - 11, cy, cy_hot)
        _neon_arrow(glow, cy)
        _neon_arrow(core, cy_hot)
        # magenta accent chevron near tail
        glow.fill_poly([(30, 50), (44, 65), (30, 80), (38, 65)], mag)
        core.fill_poly([(30, 50), (44, 65), (30, 80), (38, 65)], mag_hot)

    blurred = blur_rgba(bytes(glow.buf), CW, CH, 5)
    blit_bytes_over(cell, blurred, CW, CH, 0, 0)
    blit_over(cell, core, 0, 0)
    return cell


def neon_sign_atlas(w: int, h: int, seed: int, p: dict):
    atlas = tc.Canvas(w, h, 4, (0, 0, 0, 0))
    kinds = ("node9", "shop03", "open", "arrow")
    cw, chh = w // 2, h // 2
    for i, kind in enumerate(kinds):
        cell = _neon_cell(kind, seed + i)
        blit_over(atlas, cell, (i % 2) * cw, (i // 2) * chh)
    return COLOR_RGBA, bytes(atlas.buf)


# =================================================================== T21 graffiti
def _spray(c: "tc.Canvas", x0, y0, x1, y1, col, count, rng, spread=10):
    for _ in range(count):
        x = x0 + rng.rng(max(1, x1 - x0))
        y = y0 + rng.rng(max(1, y1 - y0))
        dx = rng.rng(spread * 2 + 1) - spread
        dy = rng.rng(spread * 2 + 1) - spread
        a = 90 + rng.rng(120)
        cc = (col[0], col[1], col[2], a)
        c.set(x + dx, y + dy, cc)


def _graffiti_cell(idx: int, seed: int) -> "tc.Canvas":
    CW = CH = 0
    CW, CH = 256, 128
    c = tc.Canvas(CW, CH, 4, (0, 0, 0, 0))
    rng = tc.Rand(seed ^ (0x9E37 + idx * 7919))
    mag = rgba("magenta")
    cy = rgba("cyan")
    org = rgba("orange")
    och = rgba("ochre")
    off = rgba("offwhite")
    bor = rgba("bordeaux")
    grn = rgba("green")
    ink = rgba("ink")

    if idx == 0:  # big 9 + swoosh
        outlined_text(c, 74, 26, "9", 9, mag, ink, 2)
        c.fill_poly([(120, 78), (214, 40), (206, 58), (132, 96)], cy)
        c.fill_poly([(132, 96), (206, 58), (210, 74), (140, 110)], mag)
        _spray(c, 30, 30, 110, 100, mag, 60, rng)
        _spray(c, 120, 40, 210, 100, cy, 40, rng)
    elif idx == 1:  # NO NODE
        outlined_text(c, 128, 34, "NO NODE", 3, cy, ink, 2)
        c.fill_rect(34, 78, 222, 86, mag)
        c.fill_rect(48, 90, 180, 94, mag)
        outlined_text(c, 214, 84, "9", 3, och, ink, 1)
        _spray(c, 30, 30, 226, 96, cy, 50, rng)
    elif idx == 2:  # skull
        # cranium
        c.fill_poly([(88, 30), (168, 30), (182, 58), (172, 82),
                     (158, 88), (158, 104), (98, 104), (98, 88),
                     (84, 82), (74, 58)], off)
        c.fill_rect(98, 96, 158, 104, off)
        # eyes + nose
        c.fill_rect(96, 56, 118, 74, ink)
        c.fill_rect(138, 56, 160, 74, ink)
        c.fill_poly([(128, 74), (120, 88), (136, 88)], ink)
        # teeth
        for tx in range(104, 156, 10):
            c.fill_rect(tx, 96, tx + 2, 104, ink)
        # magenta crack / accent
        c.line(128, 30, 122, 48, mag, 2)
        c.line(122, 48, 132, 56, mag, 2)
        _spray(c, 74, 30, 182, 104, off, 36, rng, 8)
    elif idx == 3:  # gear
        gx, gy, R = 128, 64, 36
        for k in range(8):
            tx = gx + (R + 8) * _COS8[k] // 1000
            ty = gy + (R + 8) * _SIN8[k] // 1000
            c.fill_rect(tx - 7, ty - 7, tx + 7, ty + 7, och)
        ring(c, gx, gy, R + 4, R - 8, och)
        ring(c, gx, gy, R - 12, R - 16, ink)
        outlined_text(c, gx, gy - 14, "9", 4, cy, ink, 1)
        _spray(c, 80, 24, 176, 104, och, 40, rng, 9)
    elif idx == 4:  # RUST tag
        outlined_text(c, 128, 40, "RUST", 4, org, ink, 2)
        for dx in (70, 110, 150, 186):
            c.line(dx, 74, dx + 2, 104 + (dx % 12), org, 3)
        c.fill_rect(48, 96, 210, 100, bor)
        _spray(c, 44, 36, 214, 104, org, 55, rng)
    elif idx == 5:  # abstract chevrons + stars
        for k, col in enumerate((mag, cy, och)):
            cx0 = 56 + k * 56
            c.fill_poly([(cx0 - 18, 34), (cx0 - 4, 34),
                          (cx0 + 22, 64), (cx0 - 4, 94),
                          (cx0 - 18, 94), (cx0 + 8, 64)], col)
        for sx, sy in ((40, 30), (214, 34), (200, 96), (52, 100)):
            c.line(sx - 7, sy, sx + 7, sy, off, 2)
            c.line(sx, sy - 7, sx, sy + 7, off, 2)
        _spray(c, 30, 24, 226, 104, cy, 30, rng)
    elif idx == 6:  # X marker
        c.line(78, 34, 178, 96, red := rgba("red"), 12)
        c.line(178, 34, 78, 96, red, 12)
        ring(c, 128, 65, 52, 48, off)
        _spray(c, 70, 30, 186, 100, rgba("red"), 60, rng, 12)
    else:  # crown + 9
        c.fill_poly([(78, 52), (92, 28), (112, 46), (128, 22),
                     (144, 46), (164, 28), (178, 52), (172, 66),
                     (84, 66)], och)
        c.fill_rect(84, 62, 172, 70, och)
        outlined_text(c, 128, 72, "9", 5, mag, ink, 2)
        _spray(c, 78, 24, 178, 110, och, 40, rng)
    return c


def graffiti_atlas(w: int, h: int, seed: int, p: dict):
    atlas = tc.Canvas(w, h, 4, (0, 0, 0, 0))
    cols, rows = 2, 4
    cw, chh = w // cols, h // rows
    for i in range(cols * rows):
        cell = _graffiti_cell(i, seed + i * 131)
        blit_over(atlas, cell, (i % cols) * cw, (i // cols) * chh)
    return COLOR_RGBA, bytes(atlas.buf)


# =================================================================== T22 zone signs
ZONE_LABELS = [
    ("Z01", "CLUB", "magenta"), ("Z02", "HGR A", "cold"),
    ("Z03", "HGR B", "cold"), ("Z04", "CRANE", "amber"),
    ("Z05", "GANTRY", "amber"), ("Z06", "MAZE", "magenta"),
    ("Z07", "SILO", "cyan"), ("Z08", "SCAF", "offwhite"),
    ("Z09", "WAY", "cyan"), ("Z10", "FENCE", "offwhite"),
    ("Z11", "BUNK", "green"), ("Z12", "GATES", "cyan"),
    ("Z13", "JUNK", "orange"), ("Z14", "STACK", "red"),
]


def _zone_cell(code: str, label: str, accent_key: str, seed: int) -> "tc.Canvas":
    S = 128
    c = tc.Canvas(S, S, 4, (0, 0, 0, 0))
    plate = rgba("plate")
    plate2 = rgba("plate2")
    accent = rgba(accent_key if accent_key in P else "border")
    txt = rgba("text")
    ink = rgba("ink")
    # plate + border
    c.fill_rect(4, 4, 123, 123, accent)
    c.fill_rect(8, 8, 119, 119, plate)
    c.fill_rect(8, 8, 119, 26, plate2)
    c.fill_rect(8, 26, 119, 28, accent)
    # code
    c.text(64, 34, code, txt, 4, "center")
    # divider
    c.fill_rect(24, 66, 104, 68, accent)
    # label
    c.text(64, 78, label, txt, 2, "center")
    # small rivets
    for rx, ry in ((14, 14), (114, 14), (14, 114), (114, 114)):
        c.fill_rect(rx - 2, ry - 2, rx + 2, ry + 2, accent)
        c.set(rx - 1, ry - 1, (255, 255, 255, 120))
    # deterministic wear
    for y in range(8, 120):
        for x in range(8, 120):
            if tc.speckle(seed, 4101, x, y) > 248:
                dp = c.get(x, y)
                if dp and dp[3] > 0:
                    c.set(x, y, (max(0, dp[0] - 28), max(0, dp[1] - 28),
                                 max(0, dp[2] - 28), dp[3]))
    return c


def _hazard_cell(seed: int) -> "tc.Canvas":
    S = 128
    c = tc.Canvas(S, S, 4, (0, 0, 0, 0))
    yel = rgba("yellow")
    dk = rgba("ink")
    c.fill_rect(4, 4, 123, 123, yel)
    # diagonal stripes inside 8..120
    for yy in range(8, 120):
        for xx in range(8, 120):
            if ((xx + yy) // 14) & 1:
                c.set(xx, yy, dk)
    # dark centre badge
    c.fill_rect(34, 34, 94, 94, dk)
    c.fill_rect(38, 38, 90, 90, (40, 40, 36, 255))
    c.text(64, 44, "!", yel, 8, "center")
    return c


def _exit_cell(seed: int) -> "tc.Canvas":
    S = 128
    c = tc.Canvas(S, S, 4, (0, 0, 0, 0))
    cy = rgba("cyan")
    cy_hot = (214, 250, 255, 255)
    c.fill_rect(4, 4, 123, 123, cy)
    c.fill_rect(8, 8, 119, 119, rgba("plate"))
    # right arrow
    c.fill_rect(26, 50, 78, 74, cy)
    c.fill_poly([(70, 34), (106, 62), (70, 90), (82, 62)], cy)
    c.fill_rect(30, 54, 74, 70, cy_hot)
    c.text(64, 96, "EXIT", rgba("text"), 2, "center")
    return c


def zone_sign_atlas(w: int, h: int, seed: int, p: dict):
    atlas = tc.Canvas(w, h, 4, (0, 0, 0, 0))
    cols = rows = 4
    cw, chh = w // cols, h // rows
    cells = []
    for i, (code, label, ac) in enumerate(ZONE_LABELS):
        cells.append(_zone_cell(code, label, ac, seed + i * 17))
    cells.append(_hazard_cell(seed + 900))
    cells.append(_exit_cell(seed + 901))
    for i, cell in enumerate(cells):
        blit_over(atlas, cell, (i % cols) * cw, (i // cols) * chh)
    return COLOR_RGBA, bytes(atlas.buf)


# =================================================================== T23 arrows
def arrow_decal(w: int, h: int, seed: int, p: dict):
    color_key = p.get("color", "cyan")
    bright = (214, 250, 255, 255) if color_key == "cyan" else (255, 205, 232, 255)
    fill = rgba(color_key if color_key in P else "cyan")
    ink = rgba("ink")
    c = tc.Canvas(w, h, 4, (0, 0, 0, 0))
    # dark outline (expanded geometry)
    c.fill_rect(48, 54, 80, 112, ink)
    c.fill_poly([(64, 6), (114, 62), (14, 62)], ink)
    # bright body
    c.fill_rect(54, 58, 74, 108, fill)
    c.fill_poly([(64, 16), (100, 56), (28, 56)], fill)
    # hot core highlight
    c.fill_rect(60, 62, 68, 104, bright)
    c.fill_poly([(64, 26), (88, 52), (40, 52)], bright)
    # wear holes -> binary alpha
    for y in range(h):
        for x in range(w):
            px = c.get(x, y)
            if px is None or px[3] == 0:
                continue
            if tc.speckle(seed, 4201, x, y) > 232:
                c.set(x, y, (0, 0, 0, 0))
            else:
                c.set(x, y, (px[0], px[1], px[2], 255))
    return COLOR_RGBA, bytes(c.buf)


# =================================================================== T24 props
def _prop_bg(c: "tc.Canvas", ox: int, oy: int, seed: int) -> None:
    bg = hx("prop_bg")
    panel = hx("prop_panel")
    c.fill_rect(ox, oy, ox + 127, oy + 127, bg)
    c.fill_rect(ox + 6, oy + 6, ox + 121, oy + 121, panel)
    c.fill_rect(ox + 6, oy + 6, ox + 121, oy + 8,
                tuple(min(255, v + 14) for v in panel))
    # deterministic grime
    for y in range(10, 122):
        for x in range(10, 122):
            if tc.speckle(seed, 4301, x, y) > 247:
                c.set(ox + x, oy + y, tuple(max(0, v - 16) for v in
                                            c.get(ox + x, oy + y)[:3]))


def _prop(kind: str, c: "tc.Canvas", ox: int, oy: int, seed: int) -> None:
    def R(x0, y0, x1, y1, col):
        c.fill_rect(ox + x0, oy + y0, ox + x1, oy + y1, col)

    def poly(points, col):
        c.fill_poly([(ox + x, oy + y) for x, y in points], col)

    if kind == "barrel":
        blue = hx("blue"); dk = (47, 74, 96); rust = hx("rust")
        R(34, 18, 94, 112, blue)
        R(34, 18, 42, 112, tuple(min(255, v + 18) for v in blue))
        R(86, 18, 94, 112, dk)
        for hy in (34, 62, 92):
            R(32, hy, 96, hy + 7, dk)
        for _ in range(26):
            x = 36 + (tc.cell_hash(seed, 1, _, 0) % 56)
            y = 22 + (tc.cell_hash(seed, 2, _, 1) % 86)
            R(x, y, x + 3, y + 2, rust)
    elif kind == "crate":
        wa = hx("wood"); wb = hx("wood_dk")
        R(26, 30, 102, 104, wa)
        for b in range(4):
            y0 = 32 + b * 18
            R(28, y0, 100, y0 + 15, wb if b & 1 else wa)
        R(26, 30, 102, 36, wb); R(26, 98, 102, 104, wb)
        R(26, 30, 32, 104, wb); R(96, 30, 102, 104, wb)
        for nx, ny in ((32, 36), (96, 36), (32, 98), (96, 98)):
            R(nx - 2, ny - 2, nx + 2, ny + 2, (40, 34, 26))
    elif kind == "pallet":
        wood = hx("wood"); dk = hx("wood_dk")
        for sy in (34, 58, 82):
            R(18, sy, 110, sy + 14, wood)
            R(18, sy + 11, 110, sy + 14, dk)
        for bx in (28, 60, 92):
            R(bx, 40, bx + 12, 96, dk)
        for nx in (24, 64, 104):
            R(nx, 38, nx + 3, 41, (40, 34, 26))
            R(nx, 62, nx + 3, 65, (40, 34, 26))
    elif kind == "tire":
        tire = hx("tire"); dust = (91, 90, 84)
        for y in range(24, 106):
            for x in range(24, 106):
                dx, dy = x - 64, y - 64
                d2 = dx * dx + dy * dy
                if 30 * 30 <= d2 <= 44 * 44:
                    col = tire
                    if ((x + y) // 5) & 1 == 0:
                        col = tuple(min(255, v + 16) for v in tire)
                    if tc.speckle(seed, 3, x, y) > 220:
                        col = dust
                    c.set(ox + x, oy + y, col)
        ring(c, ox + 64, oy + 64, 22, 18, (20, 20, 20))
    elif kind == "cone":
        cone = hx("cone"); white = (207, 201, 184)
        poly([(64, 20), (96, 100), (32, 100)], cone)
        poly([(52, 58), (76, 58), (80, 72), (48, 72)], white)
        R(28, 98, 100, 108, tuple(int(v * 0.7) for v in cone))
        R(34, 108, 94, 112, (40, 36, 32))
    elif kind == "jerrycan":
        jc = hx("jerry"); dk = (40, 62, 30)
        R(38, 34, 92, 106, jc)
        R(38, 34, 46, 106, tuple(min(255, v + 16) for v in jc))
        R(50, 22, 82, 36, dk)          # handle top
        R(50, 22, 58, 40, dk); R(74, 22, 82, 40, dk)
        R(84, 28, 94, 38, (30, 30, 30))  # cap
        R(50, 58, 80, 64, dk)           # pressed seam
        R(50, 78, 80, 84, dk)
    elif kind == "toolbox":
        red = hx("redbox"); dk = (96, 30, 22)
        R(26, 52, 102, 102, red)
        R(26, 44, 102, 58, tuple(min(255, v + 14) for v in red))
        R(52, 34, 76, 46, dk)           # handle
        R(56, 60, 72, 74, (210, 200, 170))  # latch
        R(26, 76, 102, 80, dk)
    elif kind == "wrench":
        steel = hx("steel_hi"); dk = hx("steel")
        c.line(ox + 36, oy + 96, ox + 84, oy + 40, steel, 10)
        c.line(ox + 36, oy + 96, ox + 84, oy + 40, dk, 4)
        ring(c, ox + 88, oy + 34, 14, 8, steel)
        ring(c, ox + 34, oy + 98, 10, 5, steel)
    elif kind == "lamp":
        dk = (30, 32, 34); yel = hx("yellow")
        c.line(ox + 64, oy + 14, ox + 64, oy + 34, dk, 4)
        poly([(44, 36), (84, 36), (92, 66), (36, 66)], hx("steel"))
        poly([(48, 42), (80, 42), (85, 62), (43, 62)], yel)
        disc(c, ox + 64, oy + 74, 10, (255, 236, 180))
        R(58, 84, 70, 92, dk)
    elif kind == "reel":
        wood = hx("wood_dk"); steel = hx("steel")
        disc(c, ox + 64, oy + 64, 42, wood)
        disc(c, ox + 64, oy + 64, 32, hx("wood"))
        for k in range(6):
            x = 64 + 26 * _COS6[k] // 1000
            y = 64 + 26 * _SIN6[k] // 1000
            c.line(ox + 64, oy + 64, ox + x, oy + y, wood, 4)
        disc(c, ox + 64, oy + 64, 10, steel)
        disc(c, ox + 64, oy + 64, 4, (20, 20, 20))
    elif kind == "pipe":
        steel = hx("steel"); hi = hx("steel_hi"); dk = (24, 26, 28)
        R(16, 50, 104, 80, steel)
        R(16, 50, 104, 58, hi)
        R(16, 74, 104, 80, dk)
        for bx in (28, 88):
            R(bx, 46, bx + 10, 84, tuple(int(v * 0.7) for v in steel))
        disc(c, ox + 104, oy + 65, 15, dk)
        ring(c, ox + 104, oy + 65, 15, 11, hi)
    elif kind == "barrier":
        conc = (131, 133, 126)
        poly([(34, 30), (94, 30), (106, 104), (22, 104)], conc)
        poly([(40, 44), (88, 44), (92, 60), (36, 60)], hx("yellow"))
        poly([(36, 66), (92, 66), (96, 82), (32, 82)], (35, 35, 31))
        R(22, 100, 106, 108, (70, 72, 68))
    elif kind == "bag":
        bag = (196, 190, 172); dk = (150, 144, 128)
        poly([(38, 40), (90, 40), (100, 96), (28, 96)], bag)
        R(52, 30, 76, 42, dk)
        R(44, 60, 84, 78, dk)
        c.text(64, 63, "CEM", (40, 38, 32), 2, "center")
    elif kind == "extinguisher":
        red = hx("redbox"); dk = (60, 20, 16)
        R(52, 40, 78, 104, red)
        R(52, 40, 58, 104, tuple(min(255, v + 20) for v in red))
        R(56, 28, 74, 42, dk)
        R(60, 20, 70, 30, dk)
        c.line(ox + 74, oy + 30, ox + 92, oy + 44, dk, 4)
        R(56, 62, 74, 80, (230, 226, 210))
    elif kind == "bin":
        metal = hx("steel"); dk = (40, 44, 47)
        poly([(34, 40), (94, 40), (88, 106), (40, 106)], metal)
        R(30, 32, 98, 44, dk)
        for sx in (48, 64, 80):
            c.line(ox + sx, oy + 48, ox + sx - 2, oy + 100, dk, 3)
        R(44, 106, 84, 110, dk)
    else:  # spray cans
        for cx0, col in ((48, (42, 167, 189)),
                         (80, hx("magenta"))):
            R(cx0 - 10, 44, cx0 + 10, 104, col)
            R(cx0 - 10, 44, cx0 - 5, 104,
              tuple(min(255, v + 22) for v in col))
            R(cx0 - 7, 34, cx0 + 7, 46, (210, 210, 205))
            R(cx0 - 3, 28, cx0 + 3, 36, (120, 120, 118))
        for _ in range(10):
            c.set(ox + 64 + (tc.cell_hash(seed, 9, _, 0) % 40 - 20),
                  oy + 24 + (tc.cell_hash(seed, 8, _, 1) % 10),
                  (230, 230, 220, 200))


PROP_KINDS = ("barrel", "crate", "pallet", "tire", "cone", "jerrycan",
              "toolbox", "wrench", "lamp", "reel", "pipe", "barrier",
              "bag", "extinguisher", "bin", "spray")


def prop_atlas(w: int, h: int, seed: int, p: dict):
    c = tc.Canvas(w, h, 3, hx("prop_bg"))
    cell = 128
    for i, kind in enumerate(PROP_KINDS):
        ox = (i % 4) * cell
        oy = (i // 4) * cell
        _prop_bg(c, ox, oy, seed + i * 31)
        _prop(kind, c, ox, oy, seed + i * 31)
    return COLOR_RGB, bytes(c.buf)
