#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""gen_bv3_textures.py - deterministic texture source generator for bando_v3.

Generates every committed PNG source for the muted post-Soviet palette of
"Завод „Восход“" (docs/current_research/17_bando_v3_soviet/palette.md):
broken asphalt, dirt/tracks, dry grass/steppe, grey concrete, old brick,
rust, peeling Soviet paint, slate, roof iron, wood fence, broken glass,
signs/weeds/decals atlases.

Procedural textures: pure stdlib + project `tools/mtgen/texcore.py`.  Sign /
poster / hero atlases are rendered offline by `bv3_atlases.py` from the
vendored OFL-1.1 fonts in `src/textures/fonts/` (ADR-003; Pillow authoring
dependency, generated PNGs + manifest are committed, tests never call this
script).  No network, no clock/random: every pixel is a pure function of the
fixed seed, so two runs produce byte-identical PNGs and
`texture_manifest.json`.  All lettering in atlases is Russian (Cyrillic); no
Latin text, no neon, no 5x7 pixel font.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent


def _find_repo_root(start: Path) -> Path:
    p = start
    for _ in range(8):
        if (p / "tools" / "mtool.py").is_file():
            return p
        p = p.parent
    raise SystemExit("gen_bv3_textures: cannot locate repo root")


REPO_ROOT = _find_repo_root(HERE)
_TOOLS = REPO_ROOT / "tools"
if str(_TOOLS) not in sys.path:
    sys.path.insert(0, str(_TOOLS))
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

from mtgen import texcore as tc  # noqa: E402
import bv3_atlases as BA  # noqa: E402

COLOR_RGB = tc.COLOR_RGB
COLOR_RGBA = tc.COLOR_RGBA

C = {
    "concrete": "#8c8d88", "concrete_light": "#a09f97",
    "concrete_dark": "#666762",
    "asphalt": "#3f4143", "asphalt_worn": "#56585a",
    "asphalt_patch": "#2f3133",
    "dirt": "#5c4f3e", "dirt_dry": "#6b5d48", "dirt_wet": "#433b31",
    "grass": "#8a7f52", "grass_light": "#9b8f63", "grass_dusty": "#6e6f4a",
    "brick": "#7f4c3a", "brick_light": "#8a5a45", "brick_burnt": "#6e4334",
    "mortar": "#6a655c",
    "rust": "#7a4526", "rust_light": "#a05a2c", "roof_rust": "#5a4634",
    "paint_green": "#5f7a63", "paint_blue": "#5b7d8c",
    "paint_yellow": "#b9a45a", "corr_teal": "#6f8a8c",
    "slate": "#6c7375", "metal": "#4a5054", "galvanized": "#8b9296",
    "wood_fence": "#6b5a45", "wood_grey": "#7a7062", "wood_dark": "#4f4335",
    "glass": "#2b3336", "haz_yellow": "#c9a646", "haz_dark": "#23262a",
    "primer": "#6d5a4f", "oil": "#2b2b27", "soot": "#3a3733",
}


def _clamp(v):
    return 0 if v < 0 else (255 if v > 255 else int(v))


def _wave(x: int, period: int) -> int:
    wave16 = (64, 120, 176, 220, 248, 255, 240, 205,
              150, 95, 45, 10, 0, 10, 30, 45)
    return wave16[((x & (period - 1)) * 16) // period]


# ------------------------------------------------------------ concrete wall
def concrete_wall(w: int, h: int, seed: int, p: dict):
    """Stationary weathered cast concrete (T-020).

    Repetition on 120 m walls is hidden by keeping the tile statistically
    uniform: only low-contrast isotropic mottling, a light grain and very
    weak broad weathering; the old localized vertical drips and hairline
    strokes repeated identically every tile (A-19 video review).
    """
    base = tc.hexrgb(p.get("base", C["concrete"]))
    mid = tc.hexrgb(p.get("mid", C["concrete_dark"]))
    light = tc.hexrgb(p.get("light", C["concrete_light"]))
    rust = tc.hexrgb(p.get("rust", C["rust"]))
    dark = tc.hexrgb(p.get("dark", "#5c5d59"))
    streak = int(p.get("streak", 204))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            # very gentle isotropic discolouration (no localized shapes;
            # even a 3% cloud smears into wavy streaks at grazing angles)
            n = tc.fbm(x, y, w, h, 10, 3, seed, 1101)
            col = tc.mix(mid, base, 156 + (n - 128) // 3)
            # fine stationary grain so mip-mapped far walls stay even
            f = tc.fbm(x, y, w, h, 30, 2, seed, 1106)
            col = tc.scale(col, 238 + f * 16 // 255)
            ef = tc.fbm(x, y, w, h, 3, 2, seed, 1103)
            if ef > 220:
                col = tc.mix(col, light, _clamp((ef - 220) // 2))
            elif ef < 38:
                col = tc.mix(col, dark, _clamp((38 - ef) // 2))
            # very weak broad vertical weathering (no distinct drip shapes)
            st = tc.fbm_aniso((x + (n >> 5)) % w, y, w, h, 6, 3, 2,
                              seed, 1102)
            if st > streak + 16:
                col = tc.mix(col, rust, _clamp((st - streak - 16) // 2))
            s = tc.speckle(seed, 1104, x, y)
            if s > 250:
                col = tc.scale(col, 228)
            elif s < 5:
                col = tc.scale(col, 210)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ----------------------------------------------------------- concrete floor
def concrete_floor(w: int, h: int, seed: int, p: dict):
    """Stationary concrete floor (T-020): uniform grain, no localized oil
    stamps / crack lines that repeated every 7-8 m on the CEX floor (A-19)."""
    base = tc.hexrgb(p.get("base", "#777873"))
    dark = tc.hexrgb(p.get("dark", "#5c5d58"))
    dust = tc.hexrgb(p.get("dust", "#8e8d81"))
    oil = tc.hexrgb(p.get("oil", C["oil"]))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            # T-020: almost uniform fine concrete grain; grazing-angle views
            # of a 120 m hall turned any low-frequency cloud into visible
            # wavy streaks, so only +-3% mottle survives.
            n = tc.fbm(x, y, w, h, 12, 3, seed, 1201)
            col = tc.mix(dark, base, 150 + (n - 128) // 3)
            f = tc.fbm(x, y, w, h, 30, 2, seed, 1206)
            col = tc.scale(col, 238 + f * 16 // 255)
            du = tc.fbm(x, y, w, h, 5, 2, seed, 1203)
            if du > 226:
                col = tc.mix(col, dust, _clamp((du - 226) // 2))
            ol = tc.fbm(x, y, w, h, 6, 2, seed, 1202)
            if ol > 242:
                col = tc.mix(col, oil, _clamp((ol - 242)))
            s = tc.speckle(seed, 1205, x, y)
            if s > 248:
                col = tc.scale(col, 214)
            elif s < 6:
                col = tc.scale(col, 218)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ----------------------------------------------------------- concrete block
def concrete_block(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", "#858680"))
    mid = tc.hexrgb(p.get("mid", "#6f706b"))
    mortar = tc.hexrgb(p.get("mortar", "#666660"))
    rows, per_row = 8, 4
    bh = h // rows
    bw = w // per_row
    mpx = 3
    buf = bytearray(w * h * 3)
    for y in range(h):
        row = y // bh
        ry = y % bh
        shift = (bw // 2) if (row & 1) else 0
        for x in range(w):
            xs = (x + shift) % w
            col_i = xs // bw
            lx = xs % bw
            dx = lx if lx < bw - lx else bw - lx
            dy = ry if ry < bh - ry else bh - ry
            d = min(dx, dy) - mpx // 2
            if d < 0:
                col = tc.scale(mortar, 200 + (tc.speckle(seed, 1301, x, y) & 31))
            else:
                tone = tc.cell_hash(seed, 1302, col_i, row) & 0xFF
                col = tc.mix(mid, base, tone)
                n = tc.fbm(x, y, w, h, 5, 3, seed, 1303)
                col = tc.scale(col, 196 + n * 58 // 255)
                if d < 2:
                    col = tc.scale(col, 182)
                st = tc.fbm_aniso(x, y, w, h, 40, 2, 3, seed, 1304)
                if st > 192:
                    col = tc.mix(col, tc.hexrgb(C["rust"]),
                                 _clamp((st - 192) * 3))
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ----------------------------------------------------------------- asphalt
def asphalt(w: int, h: int, seed: int, p: dict):
    """Stationary broken asphalt (T-020).

    The former per-tile horizontal wheel band was a repeating stripe every
    9 m on every road and the dense high-contrast blocks read as TV snow
    (C-25/C-26).  Now only uniform fine aggregate, gentle mottling and very
    weak crack/moisture variation: tiling is invisible and potholes/patches
    are organic geometry masks in bv3_ground, not texture stamps."""
    base = tc.hexrgb(p.get("base", C["asphalt"]))
    worn = tc.hexrgb(p.get("worn", C["asphalt_worn"]))
    stone = tc.hexrgb(p.get("stone", "#626464"))
    cracked = bool(p.get("cracked", False))
    ruts = bool(p.get("ruts", False))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 8, 3, seed, 1401)
            col = tc.mix(base, tc.scale(base, 168), _clamp((n - 86)))
            f = tc.fbm(x, y, w, h, 26, 2, seed, 1408)
            col = tc.scale(col, 228 + f * 28 // 255)
            # fine stone aggregate grain (low contrast)
            s = tc.speckle(seed, 1402, x, y)
            if s > 236:
                col = tc.mix(col, stone, _clamp((s - 236)))
            elif s < 20:
                col = tc.scale(col, 202)
            wp = tc.fbm(x, y, w, h, 4, 3, seed, 1403)
            if wp > 200:
                col = tc.mix(col, worn, _clamp((wp - 200)))
            # faint sparse cracks (no dense blob network)
            if cracked:
                cr = tc.fbm_aniso(x, y, w, h, 18, 9, 2, seed, 1405)
                if cr > 240:
                    col = tc.scale(col, 212)
                cr2 = tc.fbm_aniso(x, y, w, h, 7, 27, 2, seed, 1407)
                if cr2 > 244:
                    col = tc.scale(col, 220)
            if ruts:
                rt = tc.fbm(x, y, w, h, 5, 2, seed, 1406)
                if rt < 44:
                    col = tc.mix(col, tc.hexrgb("#34383a"),
                                 _clamp((44 - rt) * 2))
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ------------------------------------------------------------------- gravel
def gravel(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", "#67625a"))
    peb = tc.hexrgb(p.get("pebble", "#857f73"))
    dark = tc.hexrgb(p.get("dark", "#545048"))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 8, 3, seed, 1501)
            col = tc.mix(dark, base, _clamp((n - 66) * 3 // 2))
            cell = tc.cell_hash(seed, 1502, x // 4, y // 4) & 0xFF
            if cell > 192:
                col = tc.mix(col, peb, _clamp((cell - 192) * 2))
            elif cell < 36:
                col = tc.scale(col, 178)
            s = tc.speckle(seed, 1503, x, y)
            if s > 244:
                col = tc.scale(col, 224)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ---------------------------------------------------------------- soil/dirt
def ground_dirt(w: int, h: int, seed: int, p: dict):
    """Stationary packed dirt (T-020): low-contrast isotropic grain.

    The old 10 m tiles had big fbm clouds that repeated as a wavy pattern
    on every field (C-25); now only fine grain and gentle mottling remain,
    macro variation comes from the mesh vertex ``ca`` and warped UVs."""
    base = tc.hexrgb(p.get("base", C["dirt"]))
    dry = tc.hexrgb(p.get("dry", C["dirt_dry"]))
    wet = tc.hexrgb(p.get("wet", C["dirt_wet"]))
    grass = tc.hexrgb(p.get("grass", C["grass_dusty"]))
    wet_mode = bool(p.get("wet", False))
    dry_mode = bool(p.get("dry_mode", False))
    grass_amt = int(p.get("grass_amt", 0))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 8, 3, seed, 1601)
            col = tc.mix(base, tc.scale(base, 190), _clamp((n - 86)))
            f2 = tc.fbm(x, y, w, h, 22, 3, seed, 1606)
            f3 = tc.fbm(x, y, w, h, 46, 2, seed, 1607)
            if f2 > 158:
                col = tc.mix(col, tc.scale(base, 222), _clamp((f2 - 158)) // 2)
            elif f2 < 100:
                col = tc.mix(col, tc.scale(col, 208), _clamp((100 - f2)) // 2)
            if f3 > 172:
                col = tc.mix(col, tc.scale(col, 228), (f3 - 172) // 3)
            elif f3 < 84:
                col = tc.scale(col, 230)
            if wet_mode:
                wt = tc.fbm(x, y, w, h, 5, 2, seed, 1602)
                if wt < 80:
                    col = tc.mix(col, wet, _clamp((80 - wt) * 2))
            elif dry_mode:
                dr = tc.fbm(x, y, w, h, 5, 2, seed, 1603)
                if dr > 172:
                    col = tc.mix(col, dry, _clamp((dr - 172)))
            st = tc.speckle(seed, 1604, x, y)
            if st > 248:
                col = tc.mix(col, tc.hexrgb("#8a8173"), 90)
            elif st < 8:
                col = tc.scale(col, 196)
            if grass_amt:
                g = tc.fbm(x, y, w, h, 8, 3, seed, 1605)
                if g > 256 - grass_amt:
                    col = tc.mix(col, grass,
                                 _clamp((g - (256 - grass_amt)) * 2))
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# -------------------------------------------------------------- dry grass
def grass_dry(w: int, h: int, seed: int, p: dict):
    """Stationary muted dry grass (T-020): continuous fine grain only.

    No thresholded clumps/soil blobs that repeat like wallpaper on the
    large steppe and field tiles (C-25, D-12); the large-scale variation is
    supplied by the mesh vertex ca and the warped world UVs."""
    base = tc.hexrgb(p.get("base", "#817a55"))
    light = tc.hexrgb(p.get("light", "#948b62"))
    dusty = tc.hexrgb(p.get("dusty", C["grass_dusty"]))
    soil = tc.hexrgb(p.get("soil", C["dirt"]))
    soil_amt = int(p.get("soil_amt", 60))
    gentle = bool(p.get("gentle", False))
    macro = int(p.get("macro", 0))
    patch_soil = tc.hexrgb(p.get("patch_soil", "#4f4839"))
    patch_dry = tc.hexrgb(p.get("patch_dry", "#7a7253"))
    k1 = 24 if gentle else 34
    k2 = 42 if gentle else 58
    k3 = 16 if gentle else 22
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n1 = tc.fbm(x, y, w, h, 6, 3, seed, 1701)
            n2 = tc.fbm(x, y, w, h, 15, 3, seed, 1705)
            n4 = tc.fbm(x, y, w, h, 36, 2, seed, 1706)
            d = ((n2 - 128) * k1 + (n4 - 128) * k2
                 + (n1 - 128) * k3) // 100
            if d >= 0:
                col = tc.mix(base, light, _clamp(d))
            else:
                col = tc.mix(base, tc.scale(base, 224), _clamp(-d))
            # sparse muted soil patches (very gentle, no hard clumps)
            sv = tc.fbm(x, y, w, h, 5, 2, seed, 1703)
            if sv < soil_amt // 3:
                col = tc.mix(col, soil, _clamp((soil_amt // 3 - sv)))
            if not gentle:
                d2 = tc.fbm(x, y, w, h, 9, 2, seed, 1702)
                if d2 > 190:
                    col = tc.mix(col, dusty, _clamp((d2 - 190) // 2))
            if macro:
                # large irregular dry-grass / bare-soil patches for steppe
                # slopes (T-020 review: hills must read as terrain, not a
                # flat yellow fill).  Soft thresholds keep edges organic.
                m1 = tc.fbm(x, y, w, h, 4, 3, seed, 1707)
                m2 = tc.fbm(x, y, w, h, 9, 2, seed, 1708)
                mv = ((m1 - 124) * 2 + (m2 - 128)) * macro // 100
                if mv > 0:
                    col = tc.mix(col, patch_soil, _clamp(mv))
                elif mv < 0:
                    col = tc.mix(col, patch_dry, _clamp(-mv))
            s = tc.speckle(seed, 1704, x, y)
            if s > 247:
                col = tc.mix(col, light, 80)
            elif s < 8:
                col = tc.scale(col, 214)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# --------------------------------------------------------------- corrugated
def corrugated(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", "#6c6f6e"))
    alt = tc.hexrgb(p.get("alt", "#575a58"))
    paint = p.get("paint")
    primer = tc.hexrgb(p.get("primer", C["primer"]))
    rust_a = tc.hexrgb(p.get("rust_a", C["rust"]))
    rust_b = tc.hexrgb(p.get("rust_b", C["rust_light"]))
    period = int(p.get("period", 16))
    rust_amt = int(p.get("rust", 172))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 4, 3, seed, 1801)
            col = tc.mix(alt, base, _clamp((n - 90) * 2))
            if paint:
                pc = tc.hexrgb(paint)
                col = tc.mix(col, pc, 150)
            wave = _wave(x, period)
            col = tc.scale(col, 150 + wave * 100 // 255)
            # peeling paint -> primer/rust on rib crests
            chip = tc.fbm(x, y, w, h, 8, 3, seed, 1806)
            if wave > 160 and chip > 160:
                col = tc.mix(col, primer, _clamp((chip - 160) * 5))
            elif chip > 214:
                col = tc.mix(col, primer, _clamp((chip - 214) * 8))
            st = tc.fbm_aniso(x, y, w, h, 48, 2, 3, seed, 1802)
            if st > rust_amt:
                rc = rust_a if st > rust_amt + 28 else rust_b
                col = tc.mix(col, rc, _clamp((st - rust_amt) * 4))
            # sheet overlap seams
            ry = y % 128
            if ry in (62, 63, 64):
                col = tc.scale(col, 164)
            elif ry == 66:
                col = tc.scale(col, 218)
            s = tc.speckle(seed, 1804, x, y)
            if s > 244:
                col = tc.scale(col, 205)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ---------------------------------------------------------- container side
def container_side(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", "#5f7468"))
    alt = tc.hexrgb(p.get("alt", "#4c5e55"))
    rust = tc.hexrgb(p.get("rust", C["rust"]))
    period = 32
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 4, 3, seed, 1901)
            col = tc.mix(alt, base, _clamp((n - 92) * 2))
            wave = _wave(x, period)
            col = tc.scale(col, 158 + wave * 92 // 255)
            ry = y % 128
            if ry in (62, 63, 64):
                col = tc.scale(col, 150)
            elif ry == 66:
                col = tc.scale(col, 214)
            st = tc.fbm_aniso(x, y, w, h, 40, 2, 3, seed, 1902)
            if st > 176:
                col = tc.mix(col, rust, _clamp((st - 176) * 5))
            pp = tc.fbm(x, y, w, h, 3, 2, seed, 1903)
            if pp > 190:
                col = tc.scale(col, 222)
            if (y % 128) in (58, 70) and (x % 64) in (30, 31, 32, 33):
                col = tc.scale(col, 150)
            s = tc.speckle(seed, 1904, x, y)
            if s > 245:
                col = tc.scale(col, 210)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# --------------------------------------------------------------- metal plate
def metal_plate(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", "#565b5d"))
    alt = tc.hexrgb(p.get("alt", "#494e50"))
    hi = tc.hexrgb(p.get("hi", "#7c8184"))
    rust = tc.hexrgb(p.get("rust", C["rust"]))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm_aniso(x, y, w, h, 2, 48, 3, seed, 2001)
            col = tc.mix(alt, base, _clamp((n - 90) * 2))
            if not (2 <= x <= w - 3 and 2 <= y <= h - 3):
                col = tc.scale(col, 168)
            if x in (3, 4) or y in (3, 4):
                col = tc.scale(col, 214)
            sc = tc.fbm_aniso(x, y, w, h, 2, 64, 2, seed, 2002)
            if sc > 205 and (y & 1):
                col = tc.mix(col, hi, 90)
            rx = (x - 16) % 32
            ry = (y - 16) % 32
            if rx <= 3 and ry <= 3:
                d2 = (rx - 1) ** 2 + (ry - 1) ** 2
                if d2 <= 4:
                    col = tc.scale(col, 235 if d2 <= 1 else 175)
            rb = tc.fbm_aniso(x, y, w, h, 24, 2, 2, seed, 2003)
            if rb > 198 and (x < 12 or x > w - 13 or y < 12 or y > h - 13):
                col = tc.mix(col, rust, _clamp((rb - 198) * 4))
            s = tc.speckle(seed, 2004, x, y)
            if s > 246:
                col = tc.scale(col, 200)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ---------------------------------------------------------------- metal grate
def metal_grate(w: int, h: int, seed: int, p: dict):
    bar = tc.hexrgb(p.get("bar", "#4c5154"))
    hi = tc.hexrgb(p.get("hi", "#7d8386"))
    hole = tc.hexrgb(p.get("hole", "#1d2022"))
    rust = tc.hexrgb(p.get("rust", C["rust"]))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            bx = x % 16
            by = y % 32
            on_bar = bx < 4
            on_cross = by < 3
            if on_bar or on_cross:
                col = bar
                if on_bar and bx == 0:
                    col = hi
                if on_cross and by == 0:
                    col = tc.mix(col, hi, 120)
                n = tc.fbm(x, y, w, h, 6, 3, seed, 2101)
                if n > 182:
                    col = tc.mix(col, rust, _clamp((n - 182) * 5))
                s = tc.speckle(seed, 2102, x, y)
                if s > 240:
                    col = tc.scale(col, 210)
            else:
                col = tc.scale(hole, 120 + (bx * 6) + (by * 3))
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ------------------------------------------------------------------- shutter
def shutter(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", "#59605d"))
    alt = tc.hexrgb(p.get("alt", "#474d4b"))
    hi = tc.hexrgb(p.get("hi", "#818886"))
    rust = tc.hexrgb(p.get("rust", C["rust"]))
    slat = 16
    buf = bytearray(w * h * 3)
    for y in range(h):
        sy = y % slat
        for x in range(w):
            n = tc.fbm(x, y, w, h, 4, 3, seed, 2201)
            col = tc.mix(alt, base, _clamp((n - 92) * 2))
            if sy == 0:
                col = tc.mix(col, hi, 150)
            elif sy in (1, 2):
                col = tc.scale(col, 112)
            elif sy == slat - 1:
                col = tc.scale(col, 150)
            else:
                col = tc.scale(col, min(255, 200 + sy * 3))
            st = tc.fbm_aniso(x, y, w, h, 40, 2, 3, seed, 2202)
            if st > 176:
                col = tc.mix(col, rust, _clamp((st - 176) * 4))
            s = tc.speckle(seed, 2203, x, y)
            if s > 245:
                col = tc.scale(col, 205)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ----------------------------------------------------------------- old brick
def brick_old(w: int, h: int, seed: int, p: dict):
    brick_a = tc.hexrgb(p.get("brick_a", C["brick"]))
    brick_b = tc.hexrgb(p.get("brick_b", C["brick_light"]))
    mortar = tc.hexrgb(p.get("mortar", C["mortar"]))
    soot = tc.hexrgb(p.get("soot", C["soot"]))
    hi = tc.hexrgb(p.get("hi", C["concrete_light"]))
    soot_amt = int(p.get("soot_amt", 168))
    rows = int(p.get("rows", 16))
    per_row = int(p.get("per_row", 8))
    bh = h // rows
    bw = w // per_row
    mpx = 3
    buf = bytearray(w * h * 3)
    for y in range(h):
        row = y // bh
        ry = y % bh
        shift = (bw // 2) if (row & 1) else 0
        for x in range(w):
            xs = (x + shift) % w
            col_i = xs // bw
            lx = xs % bw
            dx = lx if lx < bw - lx else bw - lx
            dy = ry if ry < bh - ry else bh - ry
            d = min(dx, dy) - mpx // 2
            if d < 0:
                col = tc.scale(mortar, 208 + (tc.speckle(seed, 2301, x, y) & 31))
            else:
                tone = tc.cell_hash(seed, 2302, col_i, row) & 0xFF
                col = tc.mix(brick_a, brick_b, tone)
                n = tc.fbm(x, y, w, h, 6, 3, seed, 2303)
                col = tc.scale(col, 194 + n * 60 // 255)
                if d < 2:
                    col = tc.scale(col, 180)
                so = tc.fbm(x, y, w, h, 3, 3, seed, 2304)
                if so > soot_amt:
                    col = tc.mix(col, soot, _clamp((so - soot_amt) * 3))
                if tc.speckle(seed, 2305, x, y) > 244:
                    col = tc.mix(col, hi, 110)
                if tc.speckle(seed, 2306, x, y) > 249:
                    col = tc.scale(col, 172)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ------------------------------------------------------------------ old wood
def wood_old(w: int, h: int, seed: int, p: dict):
    light = tc.hexrgb(p.get("light", "#7a6a54"))
    mid = tc.hexrgb(p.get("mid", C["wood_fence"]))
    dark = tc.hexrgb(p.get("dark", C["wood_dark"]))
    grey = tc.hexrgb(p.get("grey", C["wood_grey"]))
    planks = int(p.get("planks", 8))
    pw = w // planks
    r = tc.Rand(seed ^ 0x77A5)
    knots = [(r.rng(w), r.rng(h), 5 + r.rng(4)) for _ in range(4)]
    nails = [(r.rng(w), r.rng(h)) for _ in range(12)]
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            plank = x // pw
            lx = x % pw
            tone = tc.cell_hash(seed, 2401, plank, 0) & 0xFF
            g = tc.fbm_aniso(x, y, w, h, 32, 2, 3, seed, 2402)
            tt = _clamp((g + tone) // 2)
            col = tc.mix(dark, light, tt)
            if tt > 150:
                col = tc.mix(col, mid, 90)
            gw = tc.fbm_aniso(x, y, w, h, 16, 2, 2, seed, 2405)
            if gw > 176:
                col = tc.mix(col, grey, _clamp((gw - 176) * 3))
            if lx < 2:
                col = tc.scale(col, 134)
            cr = tc.fbm_aniso(x, y, w, h, 64, 3, 2, seed, 2403)
            if cr > 200 and (x & 3) == 0:
                col = tc.scale(col, 172)
            for kx, ky, kr in knots:
                dx = x - kx
                if dx > w // 2:
                    dx -= w
                elif dx < -w // 2:
                    dx += w
                dy = y - ky
                if dx * dx + dy * dy < kr * kr:
                    col = tc.scale(col, 158)
            for nx, ny in nails:
                if abs(x - nx) <= 1 and abs(y - ny) <= 1:
                    col = tc.scale(col, 148)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# -------------------------------------------------------------- fence boards
def fence_wood(w: int, h: int, seed: int, p: dict):
    """Weathered dark grey-brown fence boards (T-020 review).

    1024x512 spans 8 m x 6 m (32 boards of 0.25 m).  No bright white or
    green paint patches: muted grey-brown longitudinal grain, subtle
    per-board tone shifts, a few dull knots/cracks and faint lower-edge
    damp moss.  Low contrast keeps the 8 m repeat invisible along the
    perimeter; the fence UVs are continuous world-space.
    """
    base = tc.hexrgb(p.get("base", "#564d42"))
    grey = tc.hexrgb(p.get("grey", "#625b50"))
    dark = tc.hexrgb(p.get("dark", "#37312a"))
    light = tc.hexrgb(p.get("light", "#6c6356"))
    moss = tc.hexrgb(p.get("moss", "#4c4f45"))
    boards = int(p.get("boards", 32))
    bw = max(1, w // boards)
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            b = x // bw
            lx = x % bw
            # narrow dark gap between boards (wraps at the U seam)
            if lx < 2:
                col = tc.scale(dark, 196)
                i = (y * w + x) * 3
                buf[i], buf[i + 1], buf[i + 2] = col
                continue
            tone = tc.cell_hash(seed, 2501, b, 0) & 0xFF
            # fine vertical grain: fast across boards, slow along height
            g1 = tc.fbm_aniso(x, y, w, h, 96, 2, 3, seed, 2502)
            g2 = tc.fbm_aniso(x, y, w, h, 36, 1, 2, seed, 2506)
            val = 108 + (tone - 128) // 5 + (g1 - 128) // 6 + (g2 - 128) // 9
            col = tc.mix(dark, base, _clamp(val))
            # gentle sun-bleached grey variation along the boards
            gw = tc.fbm_aniso(x, y, w, h, 18, 1, 2, seed, 2503)
            if gw > 150:
                col = tc.mix(col, grey, _clamp((gw - 150) // 3))
            # faint lighter grain streaks (very low contrast, not white)
            if g1 > 188:
                col = tc.mix(col, light, _clamp((g1 - 188) // 3))
            # sparse dark cracks / old knots (irregular, muted)
            cr = tc.fbm_aniso(x, y, w, h, 64, 4, 2, seed, 2505)
            if cr > 224:
                col = tc.scale(col, 202)
            kn = tc.fbm(x, y, w, h, 11, 2, seed, 2504)
            if kn > 243:
                col = tc.mix(col, dark, 110)
            # faint damp moss only near the bottom, desaturated
            if y > h * 2 // 3:
                ms = tc.fbm(x, y, w, h, 6, 2, seed, 2507)
                if ms > 172:
                    col = tc.mix(col, moss, 46)
            # occasional dull nail heads at the rails
            if (y % 256) in (58, 59, 60, 61) and lx in (5, 6, bw - 7, bw - 6):
                col = tc.scale(col, 150)
            # subtle edge shade on the board arris
            if lx == 2 or lx == bw - 1:
                col = tc.scale(col, 232)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ------------------------------------------------------------- roof bitumen
def roof_bitumen(w: int, h: int, seed: int, p: dict):
    a = tc.hexrgb(p.get("a", "#4d4842"))
    b = tc.hexrgb(p.get("b", "#3c3833"))
    grav = tc.hexrgb(p.get("grav", "#6e685c"))
    patch = tc.hexrgb(p.get("patch", "#2e2c28"))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 4, 4, seed, 2601)
            col = tc.mix(b, a, _clamp((n - 100) * 2))
            s = tc.speckle(seed, 2602, x, y)
            if s > 205:
                col = tc.mix(col, grav, _clamp((s - 205) * 3))
            elif s < 45:
                col = tc.mix(col, tc.scale(grav, 150), _clamp((45 - s) * 3))
            if (y % 64) in (31, 32):
                col = tc.scale(col, 150)
            pp = tc.fbm(x, y, w, h, 3, 2, seed, 2603)
            if pp > 174:
                col = tc.mix(col, patch, _clamp((pp - 174) * 3))
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ---------------------------------------------------------------- roof iron
def roof_rust(w: int, h: int, seed: int, p: dict):
    """Stationary weathered roof iron (T-020).

    The huge CEX shed roof showed smeared bands/moire from the former seam
    noise and high-contrast rust clusters repeating every tile (D-12);
    now only low-contrast isotropic mottling and faint random rust flecks.
    """
    base = tc.hexrgb(p.get("base", "#57534e"))
    alt = tc.hexrgb(p.get("alt", "#4b4843"))
    rust = tc.hexrgb(p.get("rust", C["roof_rust"]))
    rust_l = tc.hexrgb(p.get("rust_l", C["rust"]))
    hi = tc.hexrgb(p.get("hi", "#6d6861"))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 8, 3, seed, 2701)
            col = tc.mix(alt, base, _clamp((n - 62) * 3 // 2))
            f = tc.fbm(x, y, w, h, 28, 2, seed, 2706)
            col = tc.scale(col, 232 + f * 22 // 255)
            rc = tc.fbm(x, y, w, h, 7, 2, seed, 2702)
            if rc > 210:
                col = tc.mix(col, rust, _clamp((rc - 210)))
            st = tc.fbm_aniso(x, y, w, h, 12, 5, 2, seed, 2703)
            if st > 224:
                col = tc.mix(col, rust_l, _clamp((st - 224)))
            s = tc.speckle(seed, 2704, x, y)
            if s > 250:
                col = tc.mix(col, hi, 70)
            elif s < 5:
                col = tc.scale(col, 216)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# --------------------------------------------------------------------- slate
def slate(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", C["slate"]))
    alt = tc.hexrgb(p.get("alt", "#5b6264"))
    lich = tc.hexrgb(p.get("lich", "#7c816a"))
    dark = tc.hexrgb(p.get("dark", "#4a5052"))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 5, 3, seed, 2801)
            col = tc.mix(alt, base, _clamp((n - 90) * 2))
            # corrugation wave (slate sheets are wavy)
            wave = _wave(x, 32)
            col = tc.scale(col, 176 + wave * 76 // 255)
            # horizontal sheet overlap every 128 px
            if (y % 128) in (0, 1):
                col = tc.scale(col, 142)
            elif (y % 128) == 2:
                col = tc.scale(col, 216)
            # fibre streaks
            fb = tc.fbm_aniso(x, y, w, h, 2, 64, 2, seed, 2802)
            if fb > 196:
                col = tc.mix(col, dark, 120)
            # lichen/moss spots
            lc = tc.fbm(x, y, w, h, 7, 3, seed, 2803)
            if lc > 206:
                col = tc.mix(col, lich, _clamp((lc - 206) * 4))
            s = tc.speckle(seed, 2804, x, y)
            if s > 244:
                col = tc.scale(col, 206)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ------------------------------------------------------------- peeled paint
def peeled_paint(w: int, h: int, seed: int, p: dict):
    paint = tc.hexrgb(p.get("paint", C["paint_green"]))
    paint_l = tc.hexrgb(p.get("paint_light", "#6a8270"))
    primer = tc.hexrgb(p.get("primer", C["primer"]))
    rust = tc.hexrgb(p.get("rust", C["rust"]))
    wood = tc.hexrgb(p.get("under", "#6b5a45"))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 5, 3, seed, 2901)
            col = tc.mix(paint, paint_l, _clamp((n - 90) * 2))
            # peeling chips: fbm threshold reveals primer/rust/wood
            chip = tc.fbm(x, y, w, h, 7, 4, seed, 2902)
            if chip > 170:
                col = tc.mix(col, primer, _clamp((chip - 170) * 4))
                if chip > 200:
                    col = tc.mix(col, rust, _clamp((chip - 200) * 5))
            elif chip > 160:
                col = tc.scale(col, 196)
            scr = tc.fbm_aniso(x, y, w, h, 40, 2, 2, seed, 2903)
            if scr > 212:
                col = tc.mix(col, wood, 140)
            if tc.speckle(seed, 2904, x, y) > 246:
                col = tc.scale(col, 190)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


def rust_streaks(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", "#4a4a48"))
    rust = tc.hexrgb(p.get("rust", C["rust"]))
    rust_l = tc.hexrgb(p.get("rust_l", C["rust_light"]))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 5, 3, seed, 3001)
            col = tc.mix(base, tc.scale(base, 140), _clamp((n - 90) * 2))
            st = tc.fbm_aniso(x, y, w, h, 48, 2, 4, seed, 3002)
            if st > 160:
                col = tc.mix(col, rust, _clamp((st - 160) * 3))
            if st > 204:
                col = tc.mix(col, rust_l, _clamp((st - 204) * 4))
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


def rust(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", C["rust"]))
    light = tc.hexrgb(p.get("light", C["rust_light"]))
    dark = tc.hexrgb(p.get("dark", "#4f2f1c"))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 6, 4, seed, 3101)
            col = tc.mix(dark, base, _clamp((n - 70) * 2))
            if n > 170:
                col = tc.mix(col, light, _clamp((n - 170) * 3))
            s = tc.speckle(seed, 3102, x, y)
            if s > 232:
                col = tc.scale(col, 160)
            elif s < 22:
                col = tc.mix(col, light, 120)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


def glass_broken(w: int, h: int, seed: int, p: dict):
    """Dark broken glass (T-020): stationary mottling, no repeated 2x2
    frame grid (the regular grid read as a window lattice on long ribbon
    glazing, D-12).  Model geometry already carries real mullions."""
    base = tc.hexrgb(p.get("base", C["glass"]))
    shard = tc.hexrgb(p.get("shard", "#55646a"))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 8, 3, seed, 3202)
            col = tc.mix(base, tc.scale(base, 168), _clamp((n - 86)))
            f = tc.fbm(x, y, w, h, 26, 2, seed, 3204)
            col = tc.scale(col, 228 + f * 26 // 255)
            cr = tc.fbm(x, y, w, h, 11, 3, seed, 3203)
            if cr > 214:
                col = tc.mix(col, shard, _clamp((cr - 214) * 2))
            # gentle dirt gradient lower part (wrapped so the tile stays seamless)
            d = y / float(h)
            if d > 0.62:
                col = tc.scale(col, 196)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


def hazard(w: int, h: int, seed: int, p: dict):
    yellow = tc.hexrgb(p.get("yellow", C["haz_yellow"]))
    dark = tc.hexrgb(p.get("dark", C["haz_dark"]))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            band = ((x + y) // 32) & 1
            col = yellow if band else dark
            n = tc.fbm(x, y, w, h, 4, 3, seed, 3301)
            if n > 166:
                col = tc.scale(col, 204)
            s = tc.speckle(seed, 3302, x, y)
            if s > 236:
                col = tc.scale(col, 172)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


def rail(w: int, h: int, seed: int, p: dict):
    ballast = tc.hexrgb(p.get("ballast", "#55514a"))
    sleeper = tc.hexrgb(p.get("sleeper", "#4d4136"))
    steel = tc.hexrgb(p.get("steel", "#6d7376"))
    rust = tc.hexrgb(p.get("rust", C["rust"]))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 8, 3, seed, 3401)
            col = tc.mix(ballast, tc.scale(ballast, 140), _clamp((n - 80) * 2))
            st = tc.speckle(seed, 3402, x // 2, y // 2)
            if st > 210:
                col = tc.mix(col, tc.hexrgb("#7a7365"), _clamp((st - 210) * 3))
            # sleepers across (vertical bars) every 64 px along X
            if (x % 64) < 18:
                col = tc.mix(sleeper, tc.scale(sleeper, 140),
                             tc.cell_hash(seed, 3403, x // 64, y // 32) & 0xFF)
            # two rails along X at y bands
            for ry in (h // 4, 3 * h // 4):
                d = abs(y - ry)
                if d < 6:
                    col = steel if d < 3 else tc.scale(steel, 150)
                    if d == 0:
                        col = tc.mix(col, tc.hexrgb("#9aa1a4"), 150)
                elif d < 12:
                    col = tc.mix(col, rust, _clamp((12 - d) * 24))
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


def detail_noise(w: int, h: int, seed: int, p: dict):
    freq = int(p.get("freq", 28))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, freq, 3, seed, 3501)
            s = tc.speckle(seed, 3502, x, y)
            v = _clamp(128 + (n - 128) * 52 // 100 + (s - 128) * 18 // 100)
            i = (y * w + x) * 3
            buf[i] = buf[i + 1] = buf[i + 2] = v
    return COLOR_RGB, bytes(buf)


def car_paint(w: int, h: int, seed: int, p: dict):
    """Baked colour atlas of the CC0 Grab3D rusty-car model.

    T-016 item 5: the car was rendered in the generic tiling bv3_rust
    texture (mat_car_rust); this re-packs the model's own colour atlas
    (blue-grey body paint, glass, tyres, trim) as a level texture source.
    """
    import asset_import as ai
    src = Path(p.get("src", ""))
    if not src.is_file():
        # resolve relative to repo root
        src = REPO_ROOT / str(p.get("src", ""))
    raw = src.read_bytes()
    sw, sh, rgba, _alpha = ai.decode_png_rgba(raw)
    if (sw, sh) != (w, h):
        raise SystemExit("car_paint: unexpected source size %dx%d" % (sw, sh))
    out = bytearray(w * h * 3)
    for i in range(w * h):
        out[i * 3] = rgba[i * 4]
        out[i * 3 + 1] = rgba[i * 4 + 1]
        out[i * 3 + 2] = rgba[i * 4 + 2]
    return COLOR_RGB, bytes(out)


def glass_blocks(w: int, h: int, seed: int, p: dict):
    """Soviet glass-block wall: 8x8 square glass blocks with cement joints.

    T-023: muted green-grey ribbed glass, per-block brightness variation,
    a few cracked / bricked-in replacements (1990s repairs). Tileable.
    """
    cols = rows = 8
    joint = max(2, w // 96)          # 3 px cement joint on 256 px
    buf = bytearray(w * h * 3)
    for by in range(rows):
        for bx in range(cols):
            hsh = ((bx + 13) * 73856093 ^ (by + 29) * 19349663
                   ^ (seed + 7) * 83492791) & 0xFFFFFFFF
            hsh ^= hsh >> 13
            hsh = (hsh * 1274126177) & 0xFFFFFFFF
            r = (hsh >> 8) & 0xFF
            kind = r % 23
            # 0..20 intact greenish glass, 21 bricked-in, 22 dark broken
            if kind == 21:
                base = (104, 72, 56)
                alt = (86, 58, 45)
                rib = 10
            elif kind == 22:
                base = (46, 58, 60)
                alt = (34, 44, 46)
                rib = 14
            else:
                g = 108 + (r % 29)
                base = (g - 14, g + 8, g + 4)
                alt = (g - 26, g - 4, g - 6)
                rib = 18 + (r >> 4) % 14
            x0 = bx * w // cols
            x1 = (bx + 1) * w // cols
            y0 = by * h // rows
            y1 = (by + 1) * h // rows
            for y in range(y0, y1):
                for x in range(x0, x1):
                    i = (y * w + x) * 3
                    if (x - x0 < joint or x1 - 1 - x < joint
                            or y - y0 < joint or y1 - 1 - y < joint):
                        m = 104 + ((x * 7 + y * 13 + seed) % 17) - 8
                        buf[i] = _clamp(m - 6)
                        buf[i + 1] = _clamp(m - 3)
                        buf[i + 2] = _clamp(m - 9)
                        continue
                    lx = (x - x0 - joint) / float(max(1, x1 - x0 - 2 * joint))
                    ly = (y - y0 - joint) / float(max(1, y1 - y0 - 2 * joint))
                    # ribbed profile + diagonal sheen + bevel edge darkening
                    wave = (1.0 - abs(((lx * 4.0) % 1.0) - 0.5) * 2.0)
                    sheen = max(0.0, 1.0 - abs(lx - 0.30 - ly * 0.45) * 3.2)
                    edge = min(1.0, min(lx, 1.0 - lx, ly, 1.0 - ly) * 7.0)
                    t = 0.30 + 0.42 * wave + 0.28 * sheen
                    t = 0.55 + (t - 0.55) * (0.45 + 0.55 * edge)
                    t += 0.10 * ((y * 3 + x + seed) % 7 - 3) / 3.0
                    if kind == 22 and abs(lx - ly) < 0.06:
                        t *= 0.45
                    col = (base[0] * (1.0 - t) + alt[0] * t,
                           base[1] * (1.0 - t) + alt[1] * t,
                           base[2] * (1.0 - t) + alt[2] * t)
                    if kind == 21:
                        grain = ((x * 5 + y * 11 + seed) % 9) - 4
                        col = (col[0] + grain, col[1] + grain // 2,
                               col[2] + grain // 3)
                    if rib and kind < 21:
                        d = int((wave - 0.5) * rib)
                        col = (col[0] + d, col[1] + d, col[2] + d)
                    buf[i] = _clamp(col[0])
                    buf[i + 1] = _clamp(col[1])
                    buf[i + 2] = _clamp(col[2])
    return COLOR_RGB, bytes(buf)


def glow_radial(w: int, h: int, seed: int, p: dict):
    flare = bool(p.get("flare", False))
    buf = bytearray(w * h * 4)
    cx = (w - 1) / 2.0
    cy = (h - 1) / 2.0
    for y in range(h):
        for x in range(w):
            dx = (x - cx) / (w / 2.0)
            dy = (y - cy) / (h / 2.0)
            d = (dx * dx + dy * dy) ** 0.5
            if d <= 1.0:
                a = int(255 * max(0.0, 1.0 - d) ** 1.7)
            else:
                a = 0
            if flare:
                ax = max(0.0, 1.0 - abs(dy) * 6.0) * max(0.0, 1.0 - abs(dx))
                ay = max(0.0, 1.0 - abs(dx) * 6.0) * max(0.0, 1.0 - abs(dy))
                a = max(a, int(255 * min(1.0, max(ax, ay)) *
                               (0.5 + 0.5 * max(0.0, 1.0 - d))))
            dth = tc.BAYER4[y & 3][x & 3]
            a = _clamp(a + (dth - 8) * 2)
            i = (y * w + x) * 4
            buf[i] = 255
            buf[i + 1] = 252
            buf[i + 2] = 244
            buf[i + 3] = a
    return COLOR_RGBA, bytes(buf)


GEN = {
    "concrete_wall": concrete_wall,
    "concrete_floor": concrete_floor,
    "concrete_block": concrete_block,
    "asphalt": asphalt,
    "gravel": gravel,
    "ground_dirt": ground_dirt,
    "grass_dry": grass_dry,
    "corrugated": corrugated,
    "container_side": container_side,
    "metal_plate": metal_plate,
    "metal_grate": metal_grate,
    "shutter": shutter,
    "brick_old": brick_old,
    "wood_old": wood_old,
    "fence_wood": fence_wood,
    "roof_bitumen": roof_bitumen,
    "roof_rust": roof_rust,
    "slate": slate,
    "peeled_paint": peeled_paint,
    "rust_streaks": rust_streaks,
    "rust": rust,
    "glass_broken": glass_broken,
    "hazard": hazard,
    "rail": rail,
    "detail_noise": detail_noise,
    "car_paint": car_paint,
    "glow_radial": glow_radial,
    "glass_blocks": glass_blocks,
    "puddle": BA.puddle,
    "crack_decal": BA.crack_decal,
    "weed_atlas": BA.weed_atlas,
    "soviet_signs_atlas": BA.soviet_signs_atlas,
    "sign_cex1_hero": BA.sign_cex1_hero,
    "posters_atlas": BA.posters_atlas,
}

_CC0 = "procedural"
_LIC = "CC0-1.0"


def _slot(tid, gen, w, h, seed, *, fmt="dxt1", tileable=True,
          has_alpha=False, atlas=None, params=None, notes=""):
    return {
        "id": tid, "file": tid + ".png", "generator": gen,
        "w": w, "h": h, "size": [w, h], "seed": seed,
        "tileable": bool(tileable), "format": fmt,
        "has_alpha": bool(has_alpha), "atlas": atlas,
        "source": _CC0, "license": _LIC,
        "params": params or {}, "notes": notes,
    }


def _atlas(cols, rows, cw, ch, cells):
    return {"cols": cols, "rows": rows, "cell_w": cw, "cell_h": ch,
            "order": "row-major, top-left origin", "cells": list(cells)}


SLOTS = [
    _slot("bv3_concrete_wall", "concrete_wall", 512, 512, 31001,
          notes="Grey concrete wall panels, rust streaks, efflorescence."),
    _slot("bv3_concrete_wall_b", "concrete_wall", 512, 512, 31011,
          params={"base": "#989894", "mid": "#7c7c78", "light": "#b0aea6"},
          notes="Lighter concrete variant for admin / boiler upper walls."),
    _slot("bv3_concrete_wall_c", "concrete_wall", 512, 512, 31021,
          params={"base": "#7c7c76", "mid": "#5f5f5b", "dark": "#4e4e4a",
                  "streak": 164},
          notes="Soot/dark concrete variant (boiler, chimney base)."),
    _slot("bv3_concrete_floor", "concrete_floor", 512, 512, 31031,
          notes="Concrete floor with joints, oil, dust."),
    _slot("bv3_concrete_floor_b", "concrete_floor", 512, 512, 31041,
          params={"base": "#6b6a64", "dark": "#51504b", "oil": "#262623"},
          notes="Darker oily floor variant."),
    _slot("bv3_concrete_block", "concrete_block", 256, 256, 31051,
          notes="CMU block wall / columns."),
    _slot("bv3_asphalt_cracked", "asphalt", 512, 512, 31061,
          params={"cracked": True, "patches": True, "wheel": True},
          notes="Broken asphalt with cracks, patches and worn tracks."),
    _slot("bv3_asphalt_old", "asphalt", 512, 512, 31071,
          params={"cracked": False, "patches": False, "wheel": True,
                  "ruts": True},
          notes="Old worn asphalt with ruts/wet spots."),
    _slot("bv3_asphalt_patch", "asphalt", 512, 512, 31081,
          params={"cracked": True, "patches": True, "base": "#484a4c"},
          notes="Patched asphalt variant."),
    _slot("bv3_gravel", "gravel", 256, 256, 31091,
          notes="Gravel / crushed stone."),
    _slot("bv3_dirt", "ground_dirt", 512, 512, 31101,
          notes="Packed dirt / yard ground."),
    _slot("bv3_dirt_dry", "ground_dirt", 256, 256, 31111,
          params={"dry_mode": True, "base": "#665845"},
          notes="Dry dirt / road shoulder."),
    _slot("bv3_dirt_wet", "ground_dirt", 256, 256, 31121,
          params={"wet_mode": True, "base": "#4c4136"},
          notes="Wet dirt / wheel ruts."),
    _slot("bv3_dirt_grass", "ground_dirt", 512, 512, 31131,
          params={"grass_amt": 96, "base": "#5e5442", "grass": "#6b6848"},
          notes="Dirt overgrown with dry grass (stationary grain, T-020)."),
    _slot("bv3_grass_dry", "grass_dry", 512, 512, 31141,
          params={"base": "#807850", "light": "#91875c",
                  "dusty": "#6e6b49", "soil_amt": 60},
          notes="Muted dry autumn grass (stationary grain, T-020)."),
    _slot("bv3_steppe", "grass_dry", 1024, 1024, 31151,
          params={"base": "#5c5640", "light": "#70694d",
                  "dusty": "#56513c", "soil_amt": 70, "soil": "#4b4435",
                  "patch_soil": "#443d2f", "patch_dry": "#7d7553",
                  "macro": 130, "gentle": True},
          notes="Muted dry-grass/olive-brown steppe with irregular dry/soil patches, 1024 px / 84 m tile (T-020 review)."),
    _slot("bv3_steppe_b", "grass_dry", 512, 512, 31161,
          params={"base": "#625c44", "light": "#766f51",
                  "dusty": "#5b5640", "soil_amt": 64,
                  "patch_soil": "#4a4234", "patch_dry": "#827a58",
                  "macro": 120, "gentle": True},
          notes="Muted steppe grass variant (T-020 review)."),
    _slot("bv3_corr_rust", "corrugated", 512, 512, 31171,
          params={"base": "#6a645c", "alt": "#524d47",
                  "paint": "#6f5a4c", "rust": 164},
          notes="Rusty corrugated roof/wall sheets."),
    _slot("bv3_corr_rust_b", "corrugated", 512, 512, 31181,
          params={"base": "#6e6a62", "alt": "#57534c", "paint": "#5f7a63",
                  "rust": 178},
          notes="Peeling green-painted corrugated sheets."),
    _slot("bv3_corr_teal_faded", "corrugated", 512, 512, 31191,
          params={"base": "#657b7c", "alt": "#56696a", "paint": "#657b7c",
                  "rust": 182},
          notes="Faded desaturated teal corrugated sheets (T-020 muted)."),
    _slot("bv3_corr_green_faded", "corrugated", 512, 512, 31201,
          params={"base": "#677a66", "alt": "#586957", "paint": "#677a66",
                  "rust": 178},
          notes="Faded green corrugated sheets."),
    _slot("bv3_container", "container_side", 512, 512, 31211,
          params={"base": "#5f7468", "alt": "#4c5e55"},
          notes="Neutral container side for muted tint families."),
    _slot("bv3_metal_plate", "metal_plate", 256, 256, 31221,
          notes="Riveted metal plate."),
    _slot("bv3_metal_grate", "metal_grate", 256, 256, 31231,
          notes="Steel grating walkway."),
    _slot("bv3_shutter", "shutter", 256, 256, 31241,
          notes="Roller shutter / gate slats."),
    _slot("bv3_brick_old", "brick_old", 512, 512, 31251,
          notes="Old red-brown brick."),
    _slot("bv3_brick_old_b", "brick_old", 512, 512, 31261,
          params={"brick_a": "#8a5a45", "brick_b": "#7f4c3a",
                  "soot_amt": 182},
          notes="Lighter brick variant (admin, boiler)."),
    _slot("bv3_brick_soot", "brick_old", 512, 512, 31271,
          params={"brick_a": "#6e4334", "brick_b": "#7a4a39",
                  "soot_amt": 140, "brick_b_b": None},
          notes="Sooted brick (chimney, ruins)."),
    _slot("bv3_wood_old", "wood_old", 256, 256, 31281,
          notes="Old boards / pallets."),
    _slot("bv3_fence_wood", "fence_wood", 1024, 512, 31291,
          params={"base": "#564d42", "grey": "#625b50",
                  "dark": "#37312a", "light": "#6c6356"},
          notes="Weathered dark grey-brown fence boards, longitudinal grain, 8 m x 6 m (T-020 review)."),
    _slot("bv3_fence_wood_b", "fence_wood", 1024, 512, 31301,
          params={"base": "#5b5246", "grey": "#675f53",
                  "dark": "#39332c", "light": "#71685b"},
          notes="Weathered dark grey-brown fence boards, variant B (T-020 review)."),
    _slot("bv3_roof_bitumen", "roof_bitumen", 256, 256, 31311,
          notes="Bitumen roll roof."),
    _slot("bv3_roof_rust", "roof_rust", 512, 512, 31321,
          notes="Rusty standing-seam roof iron."),
    _slot("bv3_slate", "slate", 512, 512, 31331,
          notes="Asbestos-cement slate roof."),
    _slot("bv3_peeled_paint_green", "peeled_paint", 256, 256, 31341,
          params={"paint": "#5f7a63", "paint_light": "#6a8270"},
          notes="Peeling Soviet green paint."),
    _slot("bv3_peeled_paint_blue", "peeled_paint", 256, 256, 31351,
          params={"paint": "#5b7d8c", "paint_light": "#6b8b98"},
          notes="Peeling Soviet blue paint."),
    _slot("bv3_peeled_paint_yellow", "peeled_paint", 256, 256, 31361,
          params={"paint": "#b9a45a", "paint_light": "#c8b46a"},
          notes="Peeling Soviet yellow paint."),
    _slot("bv3_rust_streaks", "rust_streaks", 256, 256, 31371,
          notes="Rust streaks on dark metal."),
    _slot("bv3_rust", "rust", 256, 256, 31381,
          notes="Mottled rust."),
    _slot("bv3_glass_broken", "glass_broken", 256, 256, 31391,
          tileable=False, notes="Dark broken window panes (2x2)."),
    _slot("bv3_hazard", "hazard", 256, 256, 31401,
          notes="Yellow/dark hazard stripes."),
    _slot("bv3_rail", "rail", 256, 256, 31411,
          notes="Top-down rail track with sleepers and ballast."),
    _slot("bv3_detail_noise", "detail_noise", 256, 256, 31421,
          fmt="r8", notes="Neutral detail noise (R8) for flat tints."),
    _slot("bv3_car_paint", "car_paint", 512, 512, 31425, fmt="dxt1",
          tileable=False,
          params={"src": "levels/bando_v3/src/cc0/g3d_rusty_car/"
                         "g3d_rusty_car__rusty-car-overgrown_body_pbr.png"},
          notes="Grab3D rusty-car baked colour atlas (CC0) for mat_car_paint."),
    _slot("bv3_glow_radial", "glow_radial", 128, 128, 31431,
          fmt="rgba8", tileable=False, has_alpha=True,
          notes="Radial halo card texture (tinted per material)."),
    _slot("bv3_glow_flare", "glow_radial", 128, 128, 31441,
          fmt="rgba8", tileable=False, has_alpha=True,
          params={"flare": True},
          notes="Star-flare halo variant."),
    _slot("bv3_puddle", "puddle", 512, 512, 31451,
          fmt="rgba8", tileable=False, has_alpha=True,
          atlas=_atlas(2, 2, 256, 256, [
              "0 organic puddle A (dither-feathered edge, sky sheen)",
              "1 organic puddle B (elongated lobe)",
              "2 organic puddle C (shallow branched puddle)",
              "3 organic puddle D (small oval-free sheet)"]),
          notes="2x2 soft-edge organic puddle atlas (T-020)."),
    _slot("bv3_crack_decal", "crack_decal", 512, 512, 31461,
          fmt="rgba8", tileable=False, has_alpha=True,
          atlas=_atlas(2, 2, 256, 256, [
              "0 branching crack A", "1 branching crack B",
              "2 branching crack C", "3 branching crack D"]),
          notes="2x2 branching asphalt crack atlas (T-020)."),
    _slot("bv3_weed_atlas", "weed_atlas", 512, 512, 31471,
          fmt="rgba8", tileable=False, has_alpha=True,
          atlas=_atlas(4, 4, 128, 128, [
              "row0: tall dry weeds A-D", "row1: bushes/twigs A-D",
              "row2: low grass tufts A-D", "row3: thistle/tumbleweed"]),
          notes="16 weed/bush/twig cards (alpha)."),
    _slot("bv3_soviet_signs_atlas", "soviet_signs_atlas", 1024, 1024, 31481,
          fmt="rgba8", tileable=False, has_alpha=True,
          params={"fonts": ["PT Sans Narrow Bold", "PT Mono"]},
          atlas=_atlas(4, 8, 256, 128, [
              "%02d %s" % (i, "/".join(c[0]))
              for i, c in enumerate(BA.SIGN_CELLS)]),
          notes="32 Russian sign plates (OFL PT Sans Narrow Bold / PT Mono; "
                "GOST 12.4.026 palette, red only as accent)."),
    _slot("bv3_sign_cex1_hero", "sign_cex1_hero", 1024, 256, 31501,
          fmt="rgba8", tileable=False, has_alpha=True,
          params={"fonts": ["Russo One"]},
          notes="Hero facade strip «ЦЕХ №1» (Russo One, enamel blue)."),
    _slot("bv3_posters_atlas", "posters_atlas", 512, 512, 31491,
          fmt="rgba8", tileable=False, has_alpha=True,
          params={"fonts": ["PT Sans Narrow Bold"]},
          atlas=_atlas(4, 4, 128, 128, [
              "%02d %s" % (i, "/".join(c[0]))
              for i, c in enumerate(BA.POSTER_CELLS)]),
          notes="16 paper notices / plaques (OFL PT Sans Narrow Bold)."),
    _slot("bv3_glass_blocks", "glass_blocks", 256, 256, 31601,
          notes="T-023 glass-block wall 8x8 blocks, green-grey ribbed glass, "
                "cement joints, a few bricked/dark replacements (2 m tile)."),
]


def build(out_dir: Path):
    out_dir = Path(out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    records = []
    for slot in SLOTS:
        tid = slot["id"]
        gen = GEN[slot["generator"]]
        ctype, data = gen(slot["w"], slot["h"], slot["seed"], slot["params"])
        if ctype == COLOR_RGB:
            png = tc.encode_png(slot["w"], slot["h"], 2, data)
            expect_ct = 2
        else:
            png = tc.encode_png(slot["w"], slot["h"], 6, data)
            expect_ct = 6
        if expect_ct != (6 if slot["has_alpha"] else 2):
            raise SystemExit("gen_bv3_textures: channel mismatch for " + tid)
        png_path = out_dir / slot["file"]
        png_path.write_bytes(png)
        rec = dict(slot)
        rec["png_bytes"] = len(png)
        rec["sha256"] = hashlib.sha256(png).hexdigest()
        records.append(rec)
        print("  %-28s %4dx%-4d %-5s %8d B" %
              (tid, slot["w"], slot["h"], slot["format"], len(png)))
    manifest = {
        "schema": "bv3_texture_manifest-1.0",
        "level": "bando_v3",
        "generated_by": "levels/bando_v3/src/textures/gen_bv3_textures.py",
        "atlas_module": "levels/bando_v3/src/textures/bv3_atlases.py",
        "license": "Generated texture pixels: CC0-1.0; generator code: MIT.",
        "mttex_asset_prefix": "levels/bando_v3",
        "tex_uri_prefix": "tex://levels/bando_v3",
        "build_command": "python levels/bando_v3/build_textures.py --asset-dir <asset-dir>",
        "palette": "docs/current_research/17_bando_v3_soviet/palette.md",
        "sign_palette": "docs/current_research/18_soviet_typography-nemotron-new-levels/palette.json",
        "sign_fonts_policy": "ADR-003-nemotron-new-levels: OFL-1.1 TTF are authoring-only (offline atlas rasterisation); not shipped in .mtlvl/runtime/CI deps",
        "fonts": BA.font_provenance(),
        "slot_count": len(records),
        "texture_count": len(records),
        "png_total_bytes": sum(r["png_bytes"] for r in records),
        "slots": records,
    }
    mpath = out_dir / "texture_manifest.json"
    mtmp = mpath.with_name(mpath.name + ".tmp")
    mtmp.write_text(json.dumps(manifest, indent=2, ensure_ascii=True) + "\n",
                    encoding="utf-8")
    mtmp.replace(mpath)
    return manifest


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(
        description="Generate all bando_v3 texture PNG sources + manifest.")
    ap.add_argument("--out-dir", default=str(HERE))
    args = ap.parse_args(argv)
    out_dir = Path(args.out_dir).resolve()
    manifest = build(out_dir)
    print("gen_bv3_textures: %d textures, %d bytes -> %s"
          % (manifest["texture_count"], manifest["png_total_bytes"], out_dir))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
