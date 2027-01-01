#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""bv3_atlases.py - non-tileable atlas/decal generators for bando_v3 (T-011).

All lettering is Russian (Cyrillic), drawn with the project 5x7 pixel font
plus local extra glyphs (№ « » „ “ —).  No Latin text, no neon.
Provides: bv3_puddle, bv3_crack_decal, bv3_weed_atlas (4x4 cells),
bv3_soviet_signs_atlas (4x8 cells of 256x128 = 32 sign plates),
bv3_posters_atlas (4x4 cells of 128x128 = 16 paper notices).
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
from mtgen import font5x7 as f5  # noqa: E402

COLOR_RGB = tc.COLOR_RGB
COLOR_RGBA = tc.COLOR_RGBA

# muted post-soviet palette (palette.md)
P = {
    "plate_dark": "#2e3536", "plate_blue": "#3f5560",
    "plate_green": "#4c5f50", "plate_grey": "#6c716e",
    "plate_white": "#d8d4c4", "plate_yellow": "#c9a646",
    "plate_red": "#b23a2e", "ink": "#1c2022",
    "text_white": "#e2ddcd", "text_dark": "#22262a",
    "text_yellow": "#d6b55a", "text_red": "#c44a3a",
    "grass_dry": "#8a7f52", "grass_light": "#9b8f63",
    "grass_dusty": "#6e6f4a", "twig": "#5c5140",
    "puddle": "#2f3a3d", "crack": "#222526",
    "paper": "#cfc9b6", "paper2": "#bdb6a2",
    "rust": "#7a4526",
}

_EXTRA = {
    "№": ("##..#", "#.#.#", "#.#.#", "#.#.#", "#.#.#", "##.#.", "....."),
    "«": ("...#.", "..#..", ".#...", "..#..", "...#.", ".....", "....."),
    "»": (".#...", "..#..", "...#.", "..#..", ".#...", ".....", "....."),
    "„": (".....", ".....", ".....", ".....", ".#.#.", ".#.#.", "....."),
    "“": (".....", ".#.#.", ".#.#.", ".....", ".....", ".....", "....."),
    "—": (".....", ".....", ".....", "#####", ".....", ".....", "....."),
    "–": (".....", ".....", ".....", "#####", ".....", ".....", "....."),
    '"': (".#.#.", ".#.#.", ".....", ".....", ".....", ".....", "....."),
    "(": ("...#.", "..#..", ".#...", ".#...", ".#...", "..#..", "...#."),
    ")": (".#...", "..#..", "...#.", "...#.", "...#.", "..#..", ".#..."),
    "%": ("##..#", "##..#", "...#.", "..#..", ".#...", "#..##", "#..##"),
}


def _glyph(ch):
    if ch in _EXTRA:
        return _EXTRA[ch]
    return f5.glyph(ch)


def text_width(text: str, scale: int) -> int:
    s = str(text)
    if not s:
        return 0
    return len(s) * 6 * scale - scale


def draw_text(c: "tc.Canvas", x: int, y: int, text: str, col, scale: int = 1,
              anchor: str = "left") -> None:
    s = str(text)
    if not s:
        return
    if anchor == "center":
        x = x - text_width(s, scale) // 2
    elif anchor == "right":
        x = x - text_width(s, scale)
    cw = 6 * scale
    for ci, ch in enumerate(s):
        rows = _glyph(ch)
        gx = x + ci * cw
        for ry, row in enumerate(rows):
            for rx, bit in enumerate(row):
                if bit == "#":
                    px = gx + rx * scale
                    py = y + ry * scale
                    for yy in range(py, py + scale):
                        for xx in range(px, px + scale):
                            c.set(xx, yy, col)


def fit_scale(lines, max_w, max_h, max_scale=4):
    """Largest integer scale fitting all lines in max_w x max_h."""
    for s in range(max_scale, 0, -1):
        if all(text_width(ln, s) <= max_w for ln in lines):
            line_h = 7 * s
            gap = max(2, 2 * s)
            total_h = len(lines) * line_h + (len(lines) - 1) * gap
            if total_h <= max_h:
                return s, line_h, gap
    return 1, 7, 2


def draw_text_block(c, cx, cy, lines, col, max_w, max_h, max_scale=4):
    s, line_h, gap = fit_scale(lines, max_w, max_h, max_scale)
    total_h = len(lines) * line_h + (len(lines) - 1) * gap
    y = cy - total_h // 2
    for ln in lines:
        draw_text(c, cx, y, ln, col, s, "center")
        y += line_h + gap


def hx(key: str):
    return tc.hexrgb(P[key])


def rgba(key: str, a: int = 255):
    r, g, b = hx(key)
    return (r, g, b, a)


# ------------------------------------------------------------------ puddle
def puddle(w: int, h: int, seed: int, p: dict):
    """Irregular flat puddle decal: dark bluish-grey water with soft edge."""
    c = tc.Canvas(w, h, 4, (0, 0, 0, 0))
    base = hx("puddle")
    rng = tc.Rand(seed ^ 0x51D1)
    cx, cy = w // 2, h // 2
    # a few overlapping elliptical lobes
    lobes = [(cx, cy, w * 0.36, h * 0.28)]
    for _ in range(4):
        lobes.append((cx + rng.rng(w // 3) - w // 6,
                      cy + rng.rng(h // 3) - h // 6,
                      w * (0.12 + rng.rng(10) / 100.0),
                      h * (0.1 + rng.rng(8) / 100.0)))
    for y in range(h):
        for x in range(w):
            inside = False
            edge = 0.0
            for (lx, ly, rx, ry) in lobes:
                dx = (x - lx) / max(1.0, rx)
                dy = (y - ly) / max(1.0, ry)
                d = dx * dx + dy * dy
                n = tc.fbm(x, y, w, h, 6, 2, seed, 6101)
                if d < 1.0 + (n - 128) / 420.0:
                    inside = True
                    edge = max(edge, 1.0 - d)
            if inside:
                n = tc.fbm(x, y, w, h, 5, 2, seed, 6102)
                col = tc.scale(base, 150 + n // 3)
                a = 215
                if edge < 0.12:
                    a = 120 + int(max(0.0, edge) * 700)
                # faint sky reflection band
                r = tc.fbm_aniso(x, y, w, h, 32, 3, 2, seed, 6103)
                if r > 170:
                    col = tc.mix(col, hx("plate_grey"), (r - 170) * 2)
                c.set(x, y, (col[0], col[1], col[2], min(235, a)))
    return COLOR_RGBA, bytes(c.buf)


# --------------------------------------------------------------- crack decal
def crack_decal(w: int, h: int, seed: int, p: dict):
    c = tc.Canvas(w, h, 4, (0, 0, 0, 0))
    ink = rgba("crack")
    rng = tc.Rand(seed ^ 0xC4AC)
    dxs = (1, 1, 0, -1, -1, -1, 0, 1)
    dys = (0, 1, 1, 1, 0, -1, -1, -1)
    for _ in range(9):
        x = rng.rng(w)
        y = rng.rng(h)
        ang = rng.rng(8)
        length = 30 + rng.rng(70)
        for _step in range(length):
            if 0 <= x < w and 0 <= y < h:
                c.set(x, y, ink)
                if 0 <= x + 1 < w:
                    c.set(x + 1, y, ink)
                    c.set(x + 1, y, (30, 34, 36, 190))
            d = rng.rng(10)
            if d < 3:
                ang = (ang + 1) & 7
            elif d < 6:
                ang = (ang + 7) & 7
            x += dxs[ang]
            y += dys[ang]
            if x < 0 or y < 0 or x >= w or y >= h:
                break
    # a few small chips
    for _ in range(24):
        cx = rng.rng(w)
        cy = rng.rng(h)
        r = 2 + rng.rng(3)
        for yy in range(-r, r + 1):
            for xx in range(-r, r + 1):
                if xx * xx + yy * yy <= r * r:
                    c.set(cx + xx, cy + yy, (46, 48, 48, 150))
    return COLOR_RGBA, bytes(c.buf)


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
SIGN_CELLS = [
    # (lines, plate_key, text_key)
    (["ЦЕХ №1"], "plate_blue", "text_white"),
    (["ПРОХОДНАЯ"], "plate_blue", "text_white"),
    (["ЗАВОДОУПРАВЛЕНИЕ"], "plate_blue", "text_white"),
    (["КОТЕЛЬНАЯ"], "plate_dark", "text_white"),
    (["СТОЛОВАЯ"], "plate_green", "text_white"),
    (["ГАРАЖИ"], "plate_green", "text_white"),
    (["ГСМ", "ОГНЕОПАСНО"], "plate_red", "text_white"),
    (["ПОСТОРОННИМ", "ВХОД ВОСПРЕЩЁН"], "plate_white", "text_red"),
    (["НЕ ВЛЕЗАЙ", "УБЬЁТ!"], "plate_yellow", "text_dark"),
    (["ОПАСНО", "ДЛЯ ЖИЗНИ"], "plate_yellow", "text_dark"),
    (["ВЫСОКОЕ", "НАПРЯЖЕНИЕ"], "plate_red", "text_white"),
    (["ШТРАФ"], "plate_red", "text_white"),
    (["РЕЖИМНЫЙ ОБЪЕКТ"], "plate_white", "text_dark"),
    (["ВОДОНАПОРНАЯ", "БАШНЯ"], "plate_blue", "text_white"),
    (["СКЛАД", "ГОРЮЧЕГО"], "plate_red", "text_white"),
    (["БЕТОННЫЕ", "ИЗДЕЛИЯ"], "plate_grey", "text_white"),
    (["ЗАВОД", "«ВОСХОД»"], "plate_blue", "text_white"),
    (["ОСТАНОВКА", "«ЗАВОДСКАЯ»"], "plate_blue", "text_white"),
    (["ТП №4"], "plate_yellow", "text_dark"),
    (["АВТОПАРК"], "plate_green", "text_dark"),
    (["ПОДЪЕЗД 1"], "plate_blue", "text_white"),
    (["ДОМ 1"], "plate_white", "text_dark"),
    (["УЛ. ЗАВОДСКАЯ"], "plate_blue", "text_white"),
    (["ПРОХОД ЗАПРЕЩЁН"], "plate_red", "text_white"),
    (["ОПАСНАЯ ЗОНА"], "plate_yellow", "text_dark"),
    (["ОГНЕОПАСНО"], "plate_red", "text_white"),
    (["НЕ КУРИТЬ!"], "plate_white", "text_red"),
    (["ПАР — ОПАСНО"], "plate_yellow", "text_dark"),
    (["ВОДА"], "plate_blue", "text_white"),
    (["СКЛАД №2"], "plate_green", "text_white"),
    (["ПОГРУЗКА", "РАЗГРУЗКА"], "plate_grey", "text_white"),
    (["БОКС №1"], "plate_white", "text_dark"),
]

_SIGN_KEYS = ["plates"]


def _sign_cell(idx: int, seed: int) -> "tc.Canvas":
    CW, CH = 256, 128
    c = tc.Canvas(CW, CH, 4, (0, 0, 0, 0))
    lines, plate_k, text_k = SIGN_CELLS[idx % len(SIGN_CELLS)]
    plate = rgba(plate_k)
    text = rgba(text_k)
    # plate with border
    c.fill_rect(4, 4, CW - 5, CH - 5, rgba("ink"))
    c.fill_rect(7, 7, CW - 8, CH - 8, plate)
    c.fill_rect(11, 11, CW - 12, 14, tc.scale(hx(plate_k), 120)[:3] + (255,))
    # chipped/worn corners
    for (x0, y0, w, h) in ((7, 7, 6, 3), (CW - 13, 7, 4, 3),
                           (7, CH - 11, 4, 4), (CW - 12, CH - 12, 5, 3)):
        c.fill_rect(x0, y0, x0 + w, y0 + h, rgba("rich_rust"))
    # rivets
    for rx, ry in ((15, 15), (CW - 16, 15), (15, CH - 16), (CW - 16, CH - 16)):
        c.fill_rect(rx - 2, ry - 2, rx + 2, ry + 2, rgba("ink"))
        c.set(rx - 1, ry - 1, rgba("plate_grey"))
    draw_text_block(c, CW // 2, CH // 2, lines, text, CW - 40, CH - 34, 4)
    # subtle wear specks
    for y in range(8, CH - 8):
        for x in range(8, CW - 8):
            if tc.speckle(seed, 6301 + idx, x, y) > 249:
                px = c.get(x, y)
                if px and px[3] > 0:
                    c.set(x, y, (max(0, px[0] - 26), max(0, px[1] - 26),
                                 max(0, px[2] - 26), px[3]))
    return c


def soviet_signs_atlas(w: int, h: int, seed: int, p: dict):
    atlas = tc.Canvas(w, h, 4, (0, 0, 0, 0))
    cols, rows = 4, 8
    cw, chh = w // cols, h // rows
    for i in range(cols * rows):
        cell = _sign_cell(i, seed + i * 41)
        for y in range(chh):
            for x in range(cw):
                px = cell.get(x, y)
                if px is not None:
                    atlas.set((i % cols) * cw + x, (i // cols) * chh + y, px)
    return COLOR_RGBA, bytes(atlas.buf)


# ------------------------------------------------------------ posters atlas
POSTER_CELLS = [
    (["ОБЪЯВЛЕНИЕ"], "paper", "text_dark"),
    (["ВОДЫ", "НЕТ"], "paper2", "text_red"),
    (["ДОСКА", "ПОЧЁТА"], "paper", "text_dark"),
    (["РАСПИСАНИЕ", "РАБОТЫ"], "paper", "text_dark"),
    (["ПРОФКОМ"], "paper2", "text_dark"),
    (["ДИРЕКЦИЯ"], "paper", "text_dark"),
    (["СУББОТНИК"], "paper2", "text_dark"),
    (["ОСТОРОЖНО"], "paper", "text_red"),
    (["КУРИТЬ", "ЗАПРЕЩЕНО"], "paper", "text_red"),
    (["НЕ ШУМЕТЬ"], "paper2", "text_dark"),
    (["ПРИЁМ", "ГРАЖДАН"], "paper", "text_dark"),
    (["ТЕЛЕФОН", "НЕ РАБОТАЕТ"], "paper2", "text_dark"),
    (["ВЫХОД"], "plate_green", "text_white"),
    (["ВХОД"], "plate_green", "text_white"),
    (["ПЛАН", "ЭВАКУАЦИИ"], "paper", "text_dark"),
    (["ОПЛАЧЕНО"], "paper2", "text_dark"),
]


def _poster_cell(idx: int, seed: int) -> "tc.Canvas":
    S = 128
    c = tc.Canvas(S, S, 4, (0, 0, 0, 0))
    lines, bg_k, text_k = POSTER_CELLS[idx % len(POSTER_CELLS)]
    bg = rgba(bg_k)
    c.fill_rect(6, 6, S - 7, S - 7, (30, 32, 32, 255))
    c.fill_rect(8, 8, S - 9, S - 9, bg)
    # header line / icon placeholder
    if idx in (1,):
        draw_text_block(c, S // 2, S // 2, lines, rgba(text_k), S - 28, S - 34, 3)
    elif idx == 12 or idx == 13:
        # exit / entrance arrow
        col = rgba("plategreen" if False else "plate_green")
        draw_text_block(c, S // 2, S // 2, lines, rgba(text_k), S - 28, S - 34, 3)
    else:
        c.fill_rect(16, 16, S - 17, 18, rgba("ink"))
        draw_text_block(c, S // 2, S // 2 + 6, lines, rgba(text_k), S - 26, S - 38, 2)
        # handwritten scribble lines
        for k in range(3):
            yy = 86 + k * 9
            c.fill_rect(18, yy, 50 + ((tc.cell_hash(seed, 6401, idx, k) & 31)), yy + 1, (60, 56, 48, 255))
    # torn corner
    for y in range(S - 18, S - 8):
        for x in range(8, 26):
            if x + y > S + 32:
                c.set(x, y, (0, 0, 0, 0))
    for y in range(8, S - 8):
        for x in range(8, S - 8):
            if tc.speckle(seed, 6402 + idx, x, y) > 248:
                px = c.get(x, y)
                if px and px[3] > 0:
                    c.set(x, y, (max(0, px[0] - 24), max(0, px[1] - 24),
                                 max(0, px[2] - 24), px[3]))
    return c


def posters_atlas(w: int, h: int, seed: int, p: dict):
    atlas = tc.Canvas(w, h, 4, (0, 0, 0, 0))
    cols = rows = 4
    cw = chh = w // cols
    for i in range(cols * rows):
        cell = _poster_cell(i, seed + i * 53)
        for y in range(chh):
            for x in range(cw):
                px = cell.get(x, y)
                if px is not None:
                    atlas.set((i % cols) * cw + x, (i // cols) * chh + y, px)
    return COLOR_RGBA, bytes(atlas.buf)


# fix missing palette key used in _sign_cell
P["rich_rust"] = "#7a4526"
