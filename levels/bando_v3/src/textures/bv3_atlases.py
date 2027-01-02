#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""bv3_atlases.py - non-tileable atlas/decal generators for bando_v3.

All lettering is Russian (Cyrillic), rendered offline from the vendored
OFL-1.1 fonts (PT Sans Narrow Bold, Russo One, PT Mono) under
``src/textures/fonts/`` per ADR-003-nemotron-new-levels.  No Latin text,
no neon, no 5x7 pixel font.
Provides: bv3_puddle, bv3_crack_decal, bv3_weed_atlas (4x4 cells),
bv3_soviet_signs_atlas (4x8 cells of 256x128 = 32 sign plates),
bv3_sign_cex1_hero (1024x256 hero facade strip «ЦЕХ №1»),
bv3_posters_atlas (4x4 cells of 128x128 = 16 paper notices).

The sign/poster/hero renderers need Pillow (offline authoring only); the
procedural puddle/crack/weed generators remain pure stdlib + texcore.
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
    raise SystemExit("bv3_atlases: cannot locate repo root")


REPO_ROOT = _find_repo_root(HERE)
_TOOLS = REPO_ROOT / "tools"
if str(_TOOLS) not in sys.path:
    sys.path.insert(0, str(_TOOLS))

from mtgen import texcore as tc  # noqa: E402

COLOR_RGB = tc.COLOR_RGB
COLOR_RGBA = tc.COLOR_RGBA

# OFL-1.1 authoring-only fonts (ADR-003): files + license live next to the
# generator in src/textures/fonts/<family>/OFL.txt.
FONT_ROOT = HERE / "fonts"
FONTS = {
    "pt": {
        "family": "PT Sans Narrow Bold",
        "author": "ParaType Ltd / Google Fonts",
        "license": "OFL-1.1",
        "file": "ptsansnarrow/PT_Sans-Narrow-Web-Bold.ttf",
        "ofl": "ptsansnarrow/OFL.txt",
        "url": "https://raw.githubusercontent.com/google/fonts/main/ofl/ptsansnarrow/PT_Sans-Narrow-Web-Bold.ttf",
        "page": "https://fonts.google.com/specimen/PT+Sans+Narrow",
    },
    "russo": {
        "family": "Russo One",
        "author": "Jovanny Lemonad / Google Fonts",
        "license": "OFL-1.1",
        "file": "russoone/RussoOne-Regular.ttf",
        "ofl": "russoone/OFL.txt",
        "url": "https://raw.githubusercontent.com/google/fonts/main/ofl/russoone/RussoOne-Regular.ttf",
        "page": "https://fonts.google.com/specimen/Russo+One",
    },
    "mono": {
        "family": "PT Mono",
        "author": "ParaType Ltd / Google Fonts",
        "license": "OFL-1.1",
        "file": "ptmono/PTM55FT.ttf",
        "ofl": "ptmono/OFL.txt",
        "url": "https://raw.githubusercontent.com/google/fonts/main/ofl/ptmono/PTM55FT.ttf",
        "page": "https://fonts.google.com/specimen/PT+Mono",
    },
}

# muted post-soviet palette (research 18 palette.json)
P = {
    "plate_dark": "#2e3536", "enamel_blue": "#3f5560",
    "enamel_blue_deep": "#334854", "enamel_green": "#445546",
    "plate_grey": "#6c716e", "enamel_ivory": "#d8d4c4",
    "ivory_light": "#e4dfcd", "warn_yellow": "#c9a646",
    "accent_red": "#96342b", "fire_red": "#8f3d32",
    "ink_dark": "#22262a", "paper": "#cfc9b6", "paper2": "#bdb6a2",
    "rich_rust": "#7a4526", "rust": "#7a4526",
    # legacy aliases kept for existing code/tests
    "plate_blue": "#3f5560", "plate_green": "#445546",
    "plate_white": "#d8d4c4", "plate_yellow": "#c9a646",
    "plate_red": "#b7b1a0", "ink": "#1c2022",
    "text_white": "#e2ddcd", "text_dark": "#22262a",
    "text_yellow": "#d6b55a", "text_red": "#22262a",
    "grass_dry": "#8a7f52", "grass_light": "#9b8f63",
    "grass_dusty": "#6e6f4a", "twig": "#5c5140",
    "puddle": "#2f3a3d", "crack": "#222526",
}


def hx(key: str):
    return tc.hexrgb(P[key])


def rgba(key: str, a: int = 255):
    r, g, b = hx(key)
    return (r, g, b, a)


def _pil():
    try:
        from PIL import Image, ImageDraw, ImageFont
    except Exception as exc:  # pragma: no cover - authoring-only offline tool
        raise SystemExit(
            "bv3_atlases: Pillow is required for OFL sign atlas generation "
            "(offline authoring only; generated PNGs are committed): %s" % exc)
    return Image, ImageDraw, ImageFont


def _font(kind: str, size: int):
    _, _, ImageFont = _pil()
    path = FONT_ROOT / FONTS[kind]["file"]
    if not path.is_file():
        raise SystemExit("bv3_atlases: missing OFL font %s (run from repo)"
                         % path)
    return ImageFont.truetype(str(path), int(size))


def _fit_lines(lines, font_kind, max_w, max_h, max_size, min_size=10,
               line_gap=0.12):
    """Largest pixel size where all lines fit max_w x max_h."""
    Image, ImageDraw, ImageFont = _pil()
    dummy = ImageDraw.Draw(Image.new("RGBA", (8, 8)))
    for size in range(int(max_size), int(min_size) - 1, -1):
        fnt = _font(font_kind, size)
        boxes = [dummy.textbbox((0, 0), ln, font=fnt) for ln in lines]
        widths = [b[2] - b[0] for b in boxes]
        heights = [b[3] - b[1] for b in boxes]
        gap = max(2, int(round(size * line_gap)))
        total_h = sum(heights) + gap * (len(lines) - 1)
        if max(widths or [0]) <= max_w and total_h <= max_h:
            return fnt, boxes, gap
    fnt = _font(font_kind, min_size)
    boxes = [dummy.textbbox((0, 0), ln, font=fnt) for ln in lines]
    return fnt, boxes, max(2, int(round(min_size * line_gap)))


def _draw_lines(draw, cx, cy, lines, font_kind, color, max_w, max_h,
                max_size, anchor="mm", min_size=10, line_gap=0.12):
    fnt, boxes, gap = _fit_lines(lines, font_kind, max_w, max_h, max_size,
                                 min_size, line_gap)
    heights = [b[3] - b[1] for b in boxes]
    total_h = sum(heights) + gap * (len(lines) - 1)
    y = cy - total_h / 2.0
    for ln, b, h in zip(lines, boxes, heights):
        w = b[2] - b[0]
        draw.text((cx, y + h / 2.0), ln, font=fnt, fill=color, anchor="mm")
        y += h + gap
    return fnt


def font_provenance():
    """Deterministic provenance record for texture_manifest.json (ADR-003)."""
    import hashlib
    try:
        import PIL
        raster = "Pillow %s (FreeType, offline authoring-only)" % \
            getattr(PIL, "__version__", "?")
    except Exception:
        raster = "Pillow (FreeType, offline authoring-only)"
    out = []
    for kind in ("pt", "russo", "mono"):
        meta = FONTS[kind]
        ttf = FONT_ROOT / meta["file"]
        ofl = FONT_ROOT / meta["ofl"]
        out.append({
            "id": kind,
            "family": meta["family"],
            "author": meta["author"],
            "license": meta["license"],
            "source_url": meta["url"],
            "source_page": meta["page"],
            "ttf_file": "levels/bando_v3/src/textures/fonts/" + meta["file"],
            "ttf_sha256": hashlib.sha256(ttf.read_bytes()).hexdigest(),
            "ofl_file": "levels/bando_v3/src/textures/fonts/" + meta["ofl"],
            "ofl_sha256": hashlib.sha256(ofl.read_bytes()).hexdigest(),
            "usage": "authoring-only offline rasterisation of sign atlases; "
                     "not shipped in .mtlvl / runtime / CI dependencies",
            "rasterizer": raster,
        })
    return out


def draw_text_block(c, cx, cy, lines, col, max_w, max_h, max_scale=4):
    """Legacy 5x7 entry point kept only as a hard error (removed in T-019).

    Sign/poster generators use OFL Pillow rendering below; any caller still
    trying to draw 5x7 text must be migrated instead of silently rendering
    the old pixel font.
    """
    raise RuntimeError("5x7 text removed in T-019 (see ADR-003)")


# ------------------------------------------------- puddle / crack atlases
import math as _math


def _put(buf, W: int, x: int, y: int, r: int, g: int, b: int, a: int):
    if x < 0 or y < 0 or x >= W:
        return
    i = (y * W + x) * 4
    if i < 0 or i + 3 >= len(buf):
        return
    buf[i] = 0 if r < 0 else (255 if r > 255 else r)
    buf[i + 1] = 0 if g < 0 else (255 if g > 255 else g)
    buf[i + 2] = 0 if b < 0 else (255 if b > 255 else b)
    buf[i + 3] = 0 if a < 0 else (255 if a > 255 else a)


def _mix3(a, b, t):
    if t <= 0.0:
        return a
    if t >= 1.0:
        return b
    return (int(a[0] + (b[0] - a[0]) * t + 0.5),
            int(a[1] + (b[1] - a[1]) * t + 0.5),
            int(a[2] + (b[2] - a[2]) * t + 0.5))


# Per-cell shape: union of 2-3 irregular lobes (normalized cell coords
# cx, cy, rx, ry), radial harmonics and noise amplitude.  T-020 review:
# multi-lobe ragged puddles instead of one smooth oval/drop.
_PUDDLE_CELLS = (
    (((0.39, 0.45, 0.14, 0.13), (0.53, 0.54, 0.13, 0.11),
      (0.65, 0.43, 0.10, 0.10), (0.34, 0.60, 0.09, 0.08)),
     ((2, 0.20, 0.4), (3, 0.18, 1.7), (5, 0.10, 0.9), (7, 0.06, 2.1)),
     0.22),
    (((0.44, 0.52, 0.15, 0.12), (0.35, 0.42, 0.11, 0.11),
      (0.63, 0.57, 0.11, 0.09), (0.67, 0.43, 0.08, 0.08)),
     ((2, 0.22, 2.2), (3, 0.17, 0.3), (4, 0.10, 1.4), (6, 0.05, 2.6)),
     0.22),
    (((0.42, 0.47, 0.13, 0.13), (0.58, 0.54, 0.13, 0.11),
      (0.36, 0.60, 0.09, 0.08), (0.66, 0.38, 0.09, 0.09)),
     ((2, 0.18, 1.1), (3, 0.20, 2.7), (5, 0.10, 0.2), (7, 0.05, 1.2)),
     0.24),
    (((0.49, 0.54, 0.15, 0.11), (0.36, 0.44, 0.11, 0.10),
      (0.63, 0.44, 0.10, 0.10), (0.56, 0.65, 0.09, 0.08)),
     ((2, 0.20, 1.6), (3, 0.16, 0.5), (4, 0.10, 2.1), (6, 0.05, 0.9)),
     0.22),
)


def puddle(w: int, h: int, seed: int, p: dict):
    """2x2 atlas of ragged organic puddles with damp asphalt halo (T-020).

    Each cell is a union of 2-3 irregular harmonic+noise lobes: muted dark
    grey-blue water, a moderate overcast sky sheen, a dark wet rim and a
    broad irregular halo of darker damp asphalt whose outer edge dissolves
    via a stochastic alpha-test dither.  No smooth drop/capsule, no bright
    cyan fill, no black hole and no blood-red tint.
    """
    W, H = w, h
    cw, ch = W // 2, H // 2
    buf = bytearray(W * H * 4)
    water_dark = (33, 40, 44)
    water_mid = (43, 53, 57)
    sky_lo = (58, 69, 75)
    sky_hi = (76, 87, 93)
    rim = (30, 35, 37)
    wet_a = (30, 32, 31)
    wet_b = (43, 45, 43)
    for k in range(4):
        ox = (k % 2) * cw
        oy = (k // 2) * ch
        lobes, harms, namp = _PUDDLE_CELLS[k]
        cell_seed = seed ^ (0x51D1 + k * 7919)
        for y in range(ch):
            v = (y + 0.5) / float(ch)
            for x in range(cw):
                ux = (x + 0.5) / float(cw)
                f = -9.0
                for (lcx, lcy, lrx, lry) in lobes:
                    dx = (ux - lcx) / lrx
                    dy = (v - lcy) / lry
                    d = (dx * dx + dy * dy) ** 0.5
                    th = _math.atan2(dy, dx)
                    rad = 1.0
                    for (hn, ha, hp) in harms:
                        rad += ha * _math.sin(hn * th + hp + k * 0.7)
                    fl = rad - d
                    if fl > f:
                        f = fl
                nlo = (tc.fbm(x, y, cw, ch, 5, 3, cell_seed, 6101) - 128) / 128.0
                nhi = (tc.fbm(x, y, cw, ch, 24, 2, cell_seed, 6102) - 128) / 128.0
                f = f + nlo * namp + nhi * 0.10
                # outer border of the dark damp asphalt halo
                if f < -0.40:
                    continue
                cov = (f + 0.40) / 0.30
                if cov <= 0.0:
                    continue
                if f < -0.10 and cov < 1.0:
                    sp = tc.speckle(cell_seed, 6110, x, y) / 255.0
                    if sp > cov:
                        continue
                hn = (tc.fbm(x, y, cw, ch, 7, 2, cell_seed, 6104) - 128) / 128.0
                if f >= 0.0:
                    # water sheet: restrained grey-blue sheen, mostly dark
                    sh = (tc.fbm(x, y, cw, ch, 6, 2, cell_seed, 6103) - 128) / 128.0
                    refl = (0.20 + 0.28 * (1.0 - abs(v - 0.40) * 2.0)
                            + 0.22 * (ux - 0.5) + 0.42 * sh)
                    if refl < 0.0:
                        refl = 0.0
                    elif refl > 0.90:
                        refl = 0.90
                    if refl < 0.45:
                        col = _mix3(water_dark, water_mid, refl / 0.45)
                    elif refl < 0.78:
                        col = _mix3(water_mid, sky_lo, (refl - 0.45) / 0.33)
                    else:
                        col = _mix3(sky_lo, sky_hi, (refl - 0.78) / 0.12)
                    # darker damp rim at the water edge
                    if f < 0.10:
                        col = _mix3(col, rim, (0.10 - f) * 5.0)
                else:
                    # darker wet asphalt halo with subtle mottling
                    t = (hn + 0.6) * 1.4
                    if t < 0.0:
                        t = 0.0
                    elif t > 1.0:
                        t = 1.0
                    col = _mix3(wet_a, wet_b, int(t * 220))
                    # darker toward the water edge
                    if f > -0.14:
                        col = _mix3(col, rim, (f + 0.14) * 3.2)
                _put(buf, W, ox + x, oy + y, col[0], col[1], col[2], 255)
    return COLOR_RGBA, bytes(buf)


_CRACK_CELLS = (
    ((0.18, 0.24), (0.82, 0.72), 3),
    ((0.80, 0.20), (0.22, 0.78), 3),
    ((0.16, 0.78), (0.78, 0.26), 4),
    ((0.50, 0.12), (0.46, 0.88), 3),
)


def _draw_crack_line(buf, W, x0, y0, ang, length, width, rng, ink):
    x, y = float(x0), float(y0)
    a = ang
    for step in range(int(length)):
        if x < 12 or y < 12 or x >= W - 12 or y >= W - 12:
            break
        wd = max(1, int(round(width * (1.0 - 0.55 * step / max(1.0, length)))))
        xi, yi = int(x), int(y)
        for oy in range(-wd, wd + 1):
            for ox in range(-wd, wd + 1):
                if ox * ox + oy * oy <= wd * wd + 1:
                    d = (ox * ox + oy * oy) ** 0.5 / max(1.0, wd)
                    shade = int(255 - 70 * d)
                    _put(buf, W, xi + ox, yi + oy,
                         ink[0] * shade // 255, ink[1] * shade // 255,
                         ink[2] * shade // 255, 255)
        r = rng.rng(100)
        if r < 14:
            a += 0.22
        elif r < 28:
            a -= 0.22
        elif r < 33:
            a += 0.42
        elif r < 38:
            a -= 0.42
        x += _math.cos(a)
        y += _math.sin(a)
    return x, y, a


def crack_decal(w: int, h: int, seed: int, p: dict):
    """2x2 atlas of branching asphalt cracks (T-020).

    Each cell has one main meandering fracture with 2-4 forked branches,
    thin tapered strokes in muted dark grey (not pure black) and a few
    chipped flakes; no straight random confetti."""
    W, H = w, h
    cw, ch = W // 2, H // 2
    buf = bytearray(W * H * 4)
    ink = (44, 47, 48)
    ink2 = (58, 61, 60)
    for k in range(4):
        ox = (k % 2) * cw
        oy = (k // 2) * ch
        cell_buf = bytearray(cw * ch * 4)
        (sx, sy), (ex, ey), nbranch = _CRACK_CELLS[k]
        rng = tc.Rand(seed ^ (0xC4AC + k * 3571))
        x0, y0 = sx * cw, sy * ch
        ex_, ey_ = ex * cw, ey * ch
        ang0 = _math.atan2(ey_ - y0, ex_ - x0)
        main_len = ((ex_ - x0) ** 2 + (ey_ - y0) ** 2) ** 0.5
        stack = [(x0, y0, ang0, main_len, 2.0)]
        branches_left = nbranch
        while stack:
            x, y, a, ln, wd = stack.pop()
            ex2, ey2, a_end = _draw_crack_line(cell_buf, cw, x, y, a, ln,
                                               wd, rng, ink)
            if branches_left > 0 and ln > 30:
                for _ in range(2 if branches_left > 1 else 1):
                    if branches_left <= 0:
                        break
                    side = 1.0 if rng.rng(2) else -1.0
                    a2 = a_end + side * (0.45 + 0.25 * rng.rng(10) / 10.0)
                    bl = ln * (0.28 + 0.28 * rng.rng(10) / 10.0)
                    stack.append((x + (ex2 - x) * 0.3, y + (ey2 - y) * 0.3,
                                  a2, bl, max(1.0, wd - 0.8)))
                    branches_left -= 1
        for _ in range(10):
            cx = 20 + rng.rng(cw - 40)
            cy = 20 + rng.rng(ch - 40)
            r = 1 + rng.rng(3)
            for yy in range(-r, r + 1):
                for xx in range(-r, r + 1):
                    if xx * xx + yy * yy <= r * r:
                        _put(cell_buf, cw, cx + xx, cy + yy,
                             ink2[0], ink2[1], ink2[2], 255)
        for y in range(ch):
            src = y * cw * 4
            dst = ((oy + y) * W + ox) * 4
            buf[dst:dst + cw * 4] = cell_buf[src:src + cw * 4]
    return COLOR_RGBA, bytes(buf)


# --------------------------------------------------------------- weed atlas
def _draw_blade(c, x0, y0, h, bend, col, thick=1, seed=1, alias=1):
    x = x0
    for i in range(h):
        t = i / max(1, h - 1)
        xx = int(round(x0 + bend * t * t))
        yy = y0 - i
        c.set(xx, yy, col)
        if thick > 1 and i < h * 0.8:
            c.set(xx + 1, yy, col)
        if i % 7 == 0 and i > 2:
            # side seed spike
            side = (tc.speckle(seed, alias, i, x0) & 1) and 2 or -2
            c.set(xx + side, yy, col)
            c.set(xx + side * 2, yy - 1, col)


def _weed_cell(idx: int, seed: int) -> "tc.Canvas":
    S = 128
    c = tc.Canvas(S, S, 4, (0, 0, 0, 0))
    rng = tc.Rand(seed ^ (0x9E37 + idx * 7919))
    g1 = rgba("grass_dry")
    g2 = rgba("grass_light")
    g3 = rgba("grass_dusty")
    tw = rgba("twig")
    if idx < 4:  # tall weed / burdock stems
        count = 5 + idx
        for k in range(count):
            bx = 14 + (k * 104) // max(1, count - 1) + rng.rng(7) - 3
            hgt = 70 + rng.rng(45)
            col = (g1, g2, g3)[k % 3]
            _draw_blade(c, bx, 127, hgt, rng.rng(24) - 12, col,
                        2 if idx % 2 == 0 else 1, seed + k, idx)
            # seed head at top
            tx = bx + (rng.rng(17) - 8)
            ty = 127 - hgt
            for j in range(3):
                c.set(tx, ty + j, tw)
                c.set(tx + 1, ty + j, tw)
            if idx % 2 == 0:
                for j in range(5):
                    c.set(tx - 1 + (j % 3), ty - 2 - j // 2, col)
    elif idx < 8:  # bushes / twiggy dry shrubs
        cx, base_y = 64, 127
        branches = 7 + (idx - 4)
        for b in range(branches):
            ang = -1.1 + 2.2 * b / max(1, branches - 1)
            length = 40 + rng.rng(38)
            x0, y0 = cx + rng.rng(9) - 4, base_y
            x1 = int(cx + length * 0.75 * __import__("math").sin(ang))
            y1 = int(base_y - length * (0.55 + 0.45 * __import__("math").cos(ang)))
            c.line(x0, y0, x1, y1, tw, 2)
            # twigs
            for t in range(3):
                tt = 0.35 + t * 0.22
                mx = int(x0 + (x1 - x0) * tt)
                my = int(y0 + (y1 - y0) * tt)
                c.line(mx, my, mx + (rng.rng(15) - 7), my - 6 - rng.rng(8),
                       (g3 if t % 2 else tw), 1)
                if idx >= 5:
                    c.line(mx, my, mx + (rng.rng(11) - 5), my - 4 - rng.rng(6),
                           g1, 1)
    elif idx < 12:  # dry grass tufts low
        count = 10 + (idx - 8) * 3
        for k in range(count):
            bx = 8 + rng.rng(112)
            hgt = 24 + rng.rng(36)
            col = (g1, g2, g3)[k % 3]
            _draw_blade(c, bx, 127, hgt, rng.rng(14) - 7, col, 1, seed + k, idx)
            if k % 4 == 0:
                tx = bx + (rng.rng(9) - 4)
                for j in range(3):
                    c.set(tx, 127 - hgt - j, rgba("grass_light"))
    else:  # thistle / tumbleweed balls
        for k in range(2):
            cx = 46 + k * 38 + rng.rng(9) - 4
            cy = 82 + rng.rng(20) - 10
            R = 24 + rng.rng(10)
            for _ in range(70):
                a = rng.rng(360) * 0.0174533
                r = rng.rng(R)
                x = int(cx + r * __import__("math").cos(a))
                y = int(cy + r * __import__("math").sin(a))
                c.set(x, y, g1 if r > R - 6 else g3)
        c.line(64, 127, 60, 98, tw, 2)
    # deterministic wear: erase sparse pixels near edges to avoid square look
    for y in range(S):
        for x in range(S):
            px = c.get(x, y)
            if px is not None and px[3] > 0:
                if tc.speckle(seed, 6201 + idx, x, y) > 247:
                    c.set(x, y, (0, 0, 0, 0))
    return c


def weed_atlas(w: int, h: int, seed: int, p: dict):
    atlas = tc.Canvas(w, h, 4, (0, 0, 0, 0))
    cols, rows = 4, 4
    cw, chh = w // cols, h // rows
    for i in range(cols * rows):
        cell = _weed_cell(i, seed + i * 97)
        for y in range(chh):
            for x in range(cw):
                px = cell.get(x, y)
                if px is not None:
                    atlas.set((i % cols) * cw + x, (i // cols) * chh + y, px)
    return COLOR_RGBA, bytes(atlas.buf)


# ---------------------------------------------------------- soviet sign atlas
# 32 plates per docs/current_research/18_soviet_typography-nemotron-new-levels/
# plate_inventory.csv (recommended_plate / text / accent) rendered with OFL
# PT Sans Narrow Bold (main) and PT Mono (technical tag).
SIGN_CELLS = [
    # (lines, plate_key, text_key)
    (["ЦЕХ №1"], "enamel_blue", "enamel_ivory"),
    (["ПРОХОДНАЯ"], "enamel_blue", "enamel_ivory"),
    (["ЗАВОДОУПРАВЛЕНИЕ"], "enamel_blue", "enamel_ivory"),
    (["КОТЕЛЬНАЯ"], "plate_dark", "enamel_ivory"),
    (["СТОЛОВАЯ"], "enamel_green", "enamel_ivory"),
    (["ГАРАЖИ"], "enamel_blue", "enamel_ivory"),
    (["ГСМ", "ОГНЕОПАСНО"], "enamel_ivory", "ink_dark"),
    (["ПОСТОРОННИМ", "ВХОД ВОСПРЕЩЁН"], "enamel_ivory", "ink_dark"),
    (["НЕ ВЛЕЗАЙ", "УБЬЁТ!"], "warn_yellow", "ink_dark"),
    (["ОПАСНО", "ДЛЯ ЖИЗНИ"], "warn_yellow", "ink_dark"),
    (["ВЫСОКОЕ", "НАПРЯЖЕНИЕ"], "enamel_ivory", "ink_dark"),
    (["МЕДПУНКТ"], "enamel_green", "enamel_ivory"),
    (["РЕЖИМНЫЙ ОБЪЕКТ"], "enamel_ivory", "ink_dark"),
    (["ВОДОНАПОРНАЯ", "БАШНЯ"], "enamel_blue", "enamel_ivory"),
    (["СКЛАД", "ГОРЮЧЕГО"], "enamel_ivory", "ink_dark"),
    (["БЕТОННЫЕ", "ИЗДЕЛИЯ"], "plate_grey", "enamel_ivory"),
    (["ЗАВОД", "«ВОСХОД»"], "enamel_blue", "enamel_ivory"),
    (["ОСТАНОВКА", "«ЗАВОДСКАЯ»"], "enamel_blue", "enamel_ivory"),
    (["ТП №4"], "warn_yellow", "ink_dark"),
    (["АВТОПАРК"], "enamel_blue", "enamel_ivory"),
    (["ПОДЪЕЗД 1"], "enamel_blue", "enamel_ivory"),
    (["ДОМ 1"], "enamel_ivory", "ink_dark"),
    (["УЛ. ЗАВОДСКАЯ"], "enamel_blue", "enamel_ivory"),
    (["ПРОХОД ЗАПРЕЩЁН"], "enamel_ivory", "ink_dark"),
    (["ОПАСНАЯ ЗОНА"], "warn_yellow", "ink_dark"),
    (["ОГНЕОПАСНО"], "enamel_ivory", "ink_dark"),
    (["НЕ КУРИТЬ!"], "enamel_ivory", "ink_dark"),
    (["ПАР — ОПАСНО"], "warn_yellow", "ink_dark"),
    (["ВОДА"], "enamel_green", "enamel_ivory"),
    (["СКЛАД №2"], "enamel_blue", "enamel_ivory"),
    (["ПОГРУЗКА", "РАЗГРУЗКА"], "plate_grey", "enamel_ivory"),
    (["БОКС №1"], "plate_grey", "enamel_ivory"),
]

# per-cell accent / icon / font overrides (idx -> spec)
_SIGN_SPEC = {
    0: {"icon": None, "accent_line": 0},
    2: {"font": "pt", "max_frac": 0.92},
    6: {"accent_line": 1, "accent_color": "accent_red", "icon": "fire"},
    7: {"icon": "prohibit"},
    8: {"icon": "lightning"},
    9: {"icon": "hazard_stripe", "accent_line": None},
    10: {"icon": "lightning_red"},
    11: {"icon": "cross"},
    14: {"accent_line": 1, "accent_color": "accent_red"},
    18: {"font": "mono", "icon": "lightning"},
    23: {"icon": "prohibit"},
    24: {"icon": None, "hazard_border": True},
    25: {"accent_line": 0, "accent_color": "accent_red", "icon": "fire"},
    26: {"icon": "no_smoke"},
    27: {"icon": "steam"},
    31: {"font": "pt"},
}

_SIGN_FONT_BY_IDX = {18: "mono"}


def _li(v):
    return int(round(v))


def _rgb(key, a=255):
    r, g, b = tc.hexrgb(P[key])
    return (r, g, b, a)


def _shade(col, k):
    return (max(0, min(255, _li(col[0] * k))),
            max(0, min(255, _li(col[1] * k))),
            max(0, min(255, _li(col[2] * k))),
            col[3] if len(col) > 3 else 255)


def _draw_icon(draw, kind, cx, cy, r, ink, accent, img_w, img_h):
    """Simple deterministic GOST-style pictograms (line art, no red fill)."""
    if kind is None:
        return
    if kind == "prohibit":
        # red ring + diagonal bar (white/ivory interior, GOST 12.4.026)
        w = max(3, _li(r * 0.28))
        draw.ellipse((cx - r, cy - r, cx + r, cy + r), outline=accent, width=w)
        d = int(r * 0.70)
        draw.line((cx - d, cy - d, cx + d, cy + d), fill=accent,
                  width=max(2, _li(r * 0.24)))
        return
    if kind == "lightning":
        pts = [(cx + r * 0.10, cy - r * 0.95),
               (cx - r * 0.55, cy + r * 0.05),
               (cx - r * 0.05, cy + r * 0.05),
               (cx - r * 0.20, cy + r * 0.95),
               (cx + r * 0.60, cy - r * 0.15),
               (cx + r * 0.10, cy - r * 0.15)]
        draw.polygon(pts, fill=ink)
        return
    if kind == "lightning_red":
        pts = [(cx + r * 0.10, cy - r * 0.95),
               (cx - r * 0.55, cy + r * 0.05),
               (cx - r * 0.05, cy + r * 0.05),
               (cx - r * 0.20, cy + r * 0.95),
               (cx + r * 0.60, cy - r * 0.15),
               (cx + r * 0.10, cy - r * 0.15)]
        draw.polygon(pts, fill=accent)
        return
    if kind == "hazard_stripe":
        # small black/yellow triangle with exclamation mark
        pts = [(cx, cy - r * 0.95),
               (cx - r * 0.95, cy + r * 0.75),
               (cx + r * 0.95, cy + r * 0.75)]
        draw.polygon(pts, fill=ink)
        inner = [(cx, cy - r * 0.45),
                 (cx - r * 0.52, cy + r * 0.48),
                 (cx + r * 0.52, cy + r * 0.48)]
        draw.polygon(inner, fill=_rgb("warn_yellow"))
        draw.rectangle((cx - max(1, _li(r * 0.09)), cy - r * 0.12,
                        cx + max(1, _li(r * 0.09)), cy + r * 0.25), fill=ink)
        draw.ellipse((cx - max(1, _li(r * 0.10)),
                      cy + r * 0.33,
                      cx + max(1, _li(r * 0.10)),
                      cy + r * 0.50), fill=ink)
        return
    if kind == "fire":
        # stylised flame (accent red, thin)
        pts = [(cx, cy - r * 0.95),
               (cx - r * 0.45, cy - r * 0.20),
               (cx - r * 0.30, cy + r * 0.55),
               (cx + r * 0.05, cy + r * 0.85),
               (cx + r * 0.55, cy + r * 0.35),
               (cx + r * 0.40, cy - r * 0.35),
               (cx + r * 0.15, cy + r * 0.05),
               (cx + r * 0.05, cy - r * 0.45)]
        draw.polygon(pts, fill=accent)
        inner = [(cx - r * 0.02, cy - r * 0.15),
                 (cx - r * 0.16, cy + r * 0.30),
                 (cx + r * 0.04, cy + r * 0.55),
                 (cx + r * 0.22, cy + r * 0.20),
                 (cx + r * 0.10, cy + r * 0.02)]
        draw.polygon(inner, fill=_rgb("enamel_ivory"))
        return
    if kind == "cross":
        # medical cross (ivory on green plate)
        t = r * 0.34
        draw.rectangle((cx - t, cy - r * 0.9, cx + t, cy + r * 0.9),
                       fill=ink)
        draw.rectangle((cx - r * 0.9, cy - t, cx + r * 0.9, cy + t),
                       fill=ink)
        return
    if kind == "no_smoke":
        # prohibition ring + cigarette
        w = max(3, _li(r * 0.24))
        draw.ellipse((cx - r, cy - r, cx + r, cy + r), outline=accent, width=w)
        draw.rectangle((cx - r * 0.62, cy - r * 0.10,
                        cx + r * 0.35, cy + r * 0.12), fill=ink)
        draw.rectangle((cx + r * 0.40, cy - r * 0.10,
                        cx + r * 0.55, cy + r * 0.12), fill=ink)
        d = int(r * 0.70)
        draw.line((cx - d, cy - d, cx + d, cy + d), fill=accent,
                  width=max(2, _li(r * 0.22)))
        return
    if kind == "steam":
        # three wavy steam lines
        for k in (-0.45, 0.0, 0.45):
            x0 = cx + r * k
            pts = []
            for i in range(9):
                yy = cy - r * 0.8 + i * r * 0.2
                pts.append((x0 + (r * 0.18 if i % 2 else -r * 0.18), yy))
            draw.line(pts, fill=ink, width=max(2, _li(r * 0.13)))
        return


def _sign_cell(idx: int, seed: int):
    """Render one 256x128 enamel plate as RGBA bytes (deterministic)."""
    Image, ImageDraw, _ = _pil()
    CW, CH = 256, 128
    lines, plate_k, text_k = SIGN_CELLS[idx % len(SIGN_CELLS)]
    spec = _SIGN_SPEC.get(idx, {})
    img = Image.new("RGBA", (CW, CH), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)
    plate = _rgb(plate_k)
    ink = _rgb(text_k)
    accent = _rgb("accent_red")
    border_dark = _shade(plate, 0.62)
    border_hi = _shade(plate, 1.18)

    # plate body with dark rim and bevel
    draw.rectangle((3, 3, CW - 4, CH - 4), fill=(18, 20, 21, 255))
    draw.rectangle((6, 6, CW - 7, CH - 7), fill=border_dark)
    draw.rectangle((9, 9, CW - 10, CH - 10), fill=plate)
    draw.rectangle((9, 9, CW - 10, 13), fill=border_hi)
    draw.rectangle((9, CH - 14, CW - 10, CH - 10), fill=border_dark)
    if spec.get("hazard_border"):
        # black-yellow warning border (GOST 12.4.026)
        for x in range(10, CW - 12, 16):
            draw.rectangle((x, 9, x + 8, 14), fill=_rgb("ink_dark"))
            draw.rectangle((x, CH - 15, x + 8, CH - 10),
                           fill=_rgb("ink_dark"))

    # chipped corners / wear along the rim only (never over the text)
    for (x0, y0, w, h) in ((6, 6, 9, 4), (CW - 17, 6, 8, 4),
                           (6, CH - 12, 7, 5), (CW - 16, CH - 13, 9, 5)):
        draw.rectangle((x0, y0, x0 + w, y0 + h), fill=_rgb("rich_rust"))
    for (x0, y0) in ((16, 15), (CW - 18, 15), (16, CH - 17),
                     (CW - 18, CH - 17)):
        draw.ellipse((x0 - 3, y0 - 3, x0 + 3, y0 + 3),
                     fill=_rgb("ink_dark"))
        draw.ellipse((x0 - 2, y0 - 2, x0 + 0, y0 + 0),
                     fill=_rgb("plate_grey"))

    # icon block on the left/right where present
    icon = spec.get("icon")
    text_x0, text_x1 = 16, CW - 16
    icon_cx = None
    if icon in ("prohibit", "lightning", "lightning_red", "hazard_stripe",
                "fire", "cross", "no_smoke", "steam"):
        r_icon = 26 if icon != "steam" else 24
        if idx in (25, 11):  # single-line text + left icon
            icon_cx = 42
            text_x0 = 74
        elif idx in (6, 14):  # two lines, icon top-left small
            icon_cx = 36
            text_x0 = 62
            r_icon = 19
        else:
            icon_cx = 44
            text_x0 = 78
        _draw_icon(draw, icon, icon_cx, CH // 2, r_icon, ink, accent, CW, CH)

    # text with optional per-line accent colour
    font_kind = spec.get("font") or _SIGN_FONT_BY_IDX.get(idx, "pt")
    max_w = text_x1 - text_x0
    max_h = CH - 34
    fnt, boxes, gap = _fit_lines(lines, font_kind, max_w, max_h,
                                 max_size=46 if len(lines) == 1 else 34,
                                 min_size=12, line_gap=0.10)
    heights = [b[3] - b[1] for b in boxes]
    total_h = sum(heights) + gap * (len(lines) - 1)
    y = (CH - total_h) / 2.0
    cx = (text_x0 + text_x1) / 2.0
    for li, (ln, b, h) in enumerate(zip(lines, boxes, heights)):
        col = ink
        if spec.get("accent_line") == li and spec.get("accent_color"):
            col = _rgb(spec["accent_color"])
        draw.text((cx, y + h / 2.0), ln, font=fnt, fill=col, anchor="mm")
        y += h + gap

    # subtle deterministic wear specks, rim-biased (no text damage)
    px = img.load()
    for yy in range(6, CH - 6):
        for xx in range(6, CW - 6):
            d = min(xx - 6, CW - 7 - xx, yy - 6, CH - 7 - yy)
            if d < 16 and tc.speckle(seed, 6301 + idx, xx, yy) > 250:
                r, g, b, a = px[xx, yy]
                if a > 0:
                    px[xx, yy] = (max(0, r - 22), max(0, g - 22),
                                  max(0, b - 22), a)
    return img


def _paste_cell(atlas, cell, x0, y0):
    """Paste an RGBA PIL image into an RGBA bytearray at (x0,y0)."""
    cw, ch = cell.size
    raw = cell.tobytes()
    W = atlas.w
    # tc.Canvas stores RGBA tightly in buf
    buf = atlas.buf
    for yy in range(ch):
        dst = ((y0 + yy) * W + x0) * 4
        src = yy * cw * 4
        buf[dst:dst + cw * 4] = raw[src:src + cw * 4]


def soviet_signs_atlas(w: int, h: int, seed: int, p: dict):
    atlas = tc.Canvas(w, h, 4, (0, 0, 0, 0))
    cols, rows = 4, 8
    cw, chh = w // cols, h // rows
    for i in range(cols * rows):
        cell = _sign_cell(i, seed + i * 41)
        if cell.size != (cw, chh):
            cell = cell.resize((cw, chh))
        _paste_cell(atlas, cell, (i % cols) * cw, (i // cols) * chh)
    return COLOR_RGBA, bytes(atlas.buf)


# ------------------------------------------------------- hero ЦЕХ №1 strip
def sign_cex1_hero(w: int, h: int, seed: int, p: dict):
    """1024x256 hero facade strip «ЦЕХ №1» (Russo One, blue enamel)."""
    Image, ImageDraw, _ = _pil()
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)
    plate = _rgb("enamel_blue")
    ivory = _rgb("enamel_ivory")
    ink = _rgb("ink_dark")
    m = 6
    draw.rectangle((0, 0, w - 1, h - 1), fill=(18, 20, 21, 255))
    draw.rectangle((m, m, w - 1 - m, h - 1 - m), fill=_shade(plate, 0.62))
    draw.rectangle((m + 4, m + 4, w - m - 5, h - m - 5), fill=plate)
    draw.rectangle((m + 4, m + 4, w - m - 5, m + 9),
                   fill=_shade(plate, 1.20))
    draw.rectangle((m + 4, h - m - 10, w - m - 5, h - m - 5),
                   fill=_shade(plate, 0.72))
    # thin inner ivory pinstripe
    draw.rectangle((m + 16, m + 16, w - m - 17, h - m - 17),
                   outline=_shade(plate, 0.72), width=2)
    # rivets in the corners
    for (x0, y0) in ((28, 28), (w - 29, 28), (28, h - 29),
                     (w - 29, h - 29)):
        draw.ellipse((x0 - 6, y0 - 6, x0 + 6, y0 + 6), fill=ink)
        draw.ellipse((x0 - 4, y0 - 4, x0 - 1, y0 - 1), fill=_rgb("plate_grey"))
    _draw_lines(draw, w // 2, h // 2, ["ЦЕХ №1"], "russo", ivory,
                w - 150, h - 56, 178, line_gap=0.0)
    # rim wear: corners only
    for (x0, y0, ww, hh) in ((6, 6, 22, 8), (w - 28, 6, 22, 8),
                             (6, h - 14, 18, 8), (w - 24, h - 14, 18, 8)):
        draw.rectangle((x0, y0, x0 + ww, y0 + hh), fill=_rgb("rich_rust"))
    return COLOR_RGBA, img.tobytes()


# ------------------------------------------------------------ posters atlas
POSTER_CELLS = [
    (["ОБЪЯВЛЕНИЕ"], "paper", "ink_dark"),
    (["ВОДЫ", "НЕТ"], "paper2", "accent_red"),
    (["ДОСКА", "ПОЧЁТА"], "paper", "ink_dark"),
    (["РАСПИСАНИЕ", "РАБОТЫ"], "paper", "ink_dark"),
    (["ПРОФКОМ"], "paper2", "ink_dark"),
    (["ДИРЕКЦИЯ"], "paper", "ink_dark"),
    (["СУББОТНИК"], "paper2", "ink_dark"),
    (["ОСТОРОЖНО"], "paper", "ink_dark"),
    (["КУРИТЬ", "ЗАПРЕЩЕНО"], "paper", "ink_dark"),
    (["НЕ ШУМЕТЬ"], "paper2", "ink_dark"),
    (["ПРИЁМ", "ГРАЖДАН"], "paper", "ink_dark"),
    (["ТЕЛЕФОН", "НЕ РАБОТАЕТ"], "paper2", "ink_dark"),
    (["ВЫХОД"], "enamel_green", "enamel_ivory"),
    (["ВХОД"], "enamel_green", "enamel_ivory"),
    (["ПЛАН", "ЭВАКУАЦИИ"], "paper", "ink_dark"),
    (["ОПЛАЧЕНО"], "paper2", "ink_dark"),
]


def _poster_cell(idx: int, seed: int):
    Image, ImageDraw, _ = _pil()
    S = 128
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)
    lines, bg_k, text_k = POSTER_CELLS[idx % len(POSTER_CELLS)]
    bg = _rgb(bg_k)
    ink = _rgb(text_k)
    draw.rectangle((5, 5, S - 6, S - 6), fill=(30, 32, 32, 255))
    draw.rectangle((8, 8, S - 9, S - 9), fill=bg)
    is_plate = bg_k in ("enamel_green", "enamel_blue")
    if is_plate:
        draw.rectangle((11, 11, S - 12, S - 12), outline=_shade(bg, 0.65),
                       width=2)
        _draw_lines(draw, S // 2, S // 2, lines, "pt", ink,
                    S - 34, S - 44, 34, min_size=12)
    else:
        # paper notice: dark header bar + text + scribble lines
        draw.rectangle((16, 15, S - 17, 21), fill=_rgb("ink_dark"))
        fnt = None
        if idx in (1, 11, 8, 14, 15):
            _draw_lines(draw, S // 2, S // 2 - 6, lines, "pt", ink,
                        S - 34, S - 52, 26, min_size=11)
        else:
            _draw_lines(draw, S // 2, S // 2 + 4, lines, "pt", ink,
                        S - 32, S - 52, 32, min_size=12)
        for k in range(3):
            yy = 92 + k * 8
            wdt = 34 + ((tc.cell_hash(seed, 6401, idx, k) & 31))
            draw.rectangle((20, yy, 20 + wdt, yy + 2),
                           fill=(60, 56, 48, 255))
        # a couple of small red-accent lines (never a red plate)
        if idx in (1, 8):
            draw.rectangle((20, 86, 58, 88), fill=_rgb("accent_red"))
    # torn corner (deterministic)
    px = img.load()
    for yy in range(S - 20, S - 8):
        for xx in range(8, 28):
            if xx + yy > S + 30:
                px[xx, yy] = (0, 0, 0, 0)
    # paper grain
    for yy in range(8, S - 8):
        for xx in range(8, S - 8):
            if tc.speckle(seed, 6402 + idx, xx, yy) > 249:
                r, g, b, a = px[xx, yy]
                if a > 0:
                    px[xx, yy] = (max(0, r - 18), max(0, g - 18),
                                  max(0, b - 18), a)
    return img


def posters_atlas(w: int, h: int, seed: int, p: dict):
    atlas = tc.Canvas(w, h, 4, (0, 0, 0, 0))
    cols = rows = 4
    cw = chh = w // cols
    for i in range(cols * rows):
        cell = _poster_cell(i, seed + i * 53)
        if cell.size != (cw, chh):
            cell = cell.resize((cw, chh))
        _paste_cell(atlas, cell, (i % cols) * cw, (i // cols) * chh)
    return COLOR_RGBA, bytes(atlas.buf)
