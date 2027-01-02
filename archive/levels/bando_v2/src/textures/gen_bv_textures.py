#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""gen_bv_textures.py - deterministic texture source generator for bando_v2 (T-005c).

Generates every committed PNG source for the 24 design-doc slots
(``docs/current_research/16_levels_stage5-nemotron-new-levels/bando_v2_design.md``
section 7, T01..T24) plus the required anti-tiling tone/seed variants.

The generator is stdlib-only apart from the project's own deterministic
``tools/mtgen/texcore.py`` (noise, 5x7 font, PNG writer).  No network, no PIL,
no clock/random/os entropy: every pixel is a pure function of the fixed seed,
so two runs produce byte-identical PNGs and ``texture_manifest.json``.

Outputs (next to this file by default):

* ``bv_*.png``            - 24 primary slots + variants (see ``SLOTS``)
* ``texture_manifest.json``

The PNGs are the neutral import sources.  ``../../build_textures.py`` packs
them into ``.mttex`` v1 assets (correct tileable/atlas/alpha flags).

Licensing: the *generator code* is MIT (SPDX header, consistent with tools/).
The generated *texture pixels* are original procedural works dedicated to
CC0-1.0, matching ``meta.license`` of the bando_v2 level.  No third-party
pixels are embedded; see ``ATTRIBUTION.md`` for the CC0 candidates that were
reviewed and the drop-in replacement procedure.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path

# --------------------------------------------------------------------------- path bootstrap
HERE = Path(__file__).resolve().parent


def _find_repo_root(start: Path) -> Path:
    p = start
    for _ in range(8):
        if (p / "tools" / "mtool.py").is_file():
            return p
        p = p.parent
    raise SystemExit("gen_bv_textures: cannot locate repo root (tools/mtool.py)")


REPO_ROOT = _find_repo_root(HERE)
_TOOLS = REPO_ROOT / "tools"
if str(_TOOLS) not in sys.path:
    sys.path.insert(0, str(_TOOLS))

from mtgen import texcore as tc  # noqa: E402

# Re-exported constants for callers/QA scripts.
COLOR_RGB = tc.COLOR_RGB
COLOR_RGBA = tc.COLOR_RGBA
COLOR_GRAY = tc.COLOR_GRAY

# Master seed base; every item carries its own explicit seed as well.
MASTER_SEED = 0x425632

# --------------------------------------------------------------------------- palette
# Muted sunset-industrial retro palette (design section 8): rust orange,
# faded teal, ochre, graphite, bordeaux; neon reserved for emissive signs.
C = {
    "wall_base": "#8b8d87", "wall_mid": "#767973", "wall_dark": "#62655f",
    "wall_light": "#a9a99f", "wall_rust": "#93502c", "wall_stain": "#7c5a3c",
    "floor_base": "#7f7d74", "floor_dark": "#67655d", "floor_oil": "#46443d",
    "floor_dust": "#96907f", "floor_joint": "#54524b",
    "block_base": "#83857e", "block_dark": "#6c6e68", "block_mortar": "#565852",
    "asph_base": "#3d3f41", "asph_alt": "#4e5153", "asph_oil": "#2a2c2e",
    "asph_crack": "#232527", "mark_yellow": "#b08a34", "mark_white": "#b9b6aa",
    "grav_a": "#76736b", "grav_b": "#5d5b54", "grav_hi": "#9b978b",
    "grav_lo": "#474640",
    "dirt_base": "#6e583f", "dirt_alt": "#7f6a4d", "dirt_dry": "#8d7757",
    "dirt_dark": "#4d3d2b", "dirt_pebble": "#94826a",
    "corr_base": "#6f7e81", "corr_alt": "#59696d", "corr_rust_a": "#9c5228",
    "corr_rust_b": "#7c3524",
    "teal_base": "#407e87", "teal_alt": "#33666e",
    "green_base": "#5d7450", "green_alt": "#495d40",
    "cont_base": "#9b968c", "cont_alt": "#847f75", "cont_rust": "#9a4f28",
    "plate_base": "#5e676c", "plate_alt": "#464e53", "plate_hi": "#8b9499",
    "grate_bar": "#4c5458", "grate_hi": "#7c858a", "grate_hole": "#17191b",
    "shutter_base": "#7e8486", "shutter_alt": "#666c6f", "shutter_hi": "#9aa1a3",
    "brick_a": "#7e4234", "brick_b": "#6b352a", "brick_mortar": "#8d887a",
    "brick_soot": "#38312c", "brick_hi": "#9c5a44",
    "wood_light": "#8a7658", "wood_mid": "#6b5a45", "wood_dark": "#4f4335",
    "wood_grey": "#7d7464",
    "bit_a": "#46474d", "bit_b": "#37383e", "bit_grav": "#85867f",
    "bit_patch": "#5a5b62",
    "haz_yellow": "#d0a02e", "haz_dark": "#23231f",
    "neon_magenta": "#ff2d95", "neon_cyan": "#37e6ff", "neon_cold": "#8fdcff",
    "neon_amber": "#ffb04a", "neon_warm": "#ffd9a0", "neon_hot": "#f4fbff",
    "sign_plate": "#222a30", "sign_plate2": "#2c363d", "sign_border": "#d0a02e",
    "sign_text": "#e9e3d2", "sign_red": "#d2453a",
    "prop_bg": "#3b4043", "prop_panel": "#454b4e",
}


def rgb(key: str):
    return tc.hexrgb(C[key])


# --------------------------------------------------------------------------- small helpers
def _clamp(v: int) -> int:
    return 0 if v < 0 else (255 if v > 255 else v)


def _crack_mask(w: int, h: int, seed: int, alias: int, count: int,
                length: int, r: "tc.Rand") -> bytearray:
    """Toroidal random-walk crack mask (wraps at all four edges)."""
    mask = bytearray(w * h)
    dxs = (1, 1, 0, -1, -1, -1, 0, 1)
    dys = (0, 1, 1, 1, 0, -1, -1, -1)
    for _ in range(count):
        x = r.rng(w)
        y = r.rng(h)
        ang = r.rng(8)
        for _step in range(length):
            mask[(y % h) * w + (x % w)] = 1
            d = r.rng(10)
            if d < 3:
                ang = (ang + 1) & 7
            elif d < 6:
                ang = (ang + 7) & 7
            x += dxs[ang]
            y += dys[ang]
    return mask


def _grain(buf: bytearray, w: int, h: int, seed: int, alias: int,
           amount: int = 13) -> None:
    """Per-pixel hash grain, +/- amount percent-ish (in place)."""
    for y in range(h):
        base = y * w
        for x in range(w):
            s = tc.speckle(seed, alias, x, y)
            d = (s - 128) * amount // 2560
            i = (base + x) * 3
            r = buf[i]
            buf[i] = _clamp(r + (r * d) // 100)
            g = buf[i + 1]
            buf[i + 1] = _clamp(g + (g * d) // 100)
            b = buf[i + 2]
            buf[i + 2] = _clamp(b + (b * d) // 100)


# ============================================================ T01 concrete wall
def concrete_wall(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", C["wall_base"]))
    mid = tc.hexrgb(p.get("mid", C["wall_mid"]))
    dark = tc.hexrgb(p.get("dark", C["wall_dark"]))
    light = tc.hexrgb(p.get("light", C["wall_light"]))
    rust = tc.hexrgb(p.get("rust", C["wall_rust"]))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 4, 4, seed, 2201)
            col = tc.mix(dark, base, _clamp((n - 90) * 2))
            # large formwork panels: horizontal seams every 128 (offset 64),
            # vertical seams every 256 (offset 128) - never on the tile edge.
            ry = y % 128
            rx = x % 256
            if ry in (64, 65) or rx in (128, 129):
                col = tc.scale(col, 188)
            elif ry == 63 or rx == 127:
                col = tc.scale(col, 226)
            # vertical rust / dirt streaks
            st = tc.fbm_aniso(x, y, w, h, 56, 2, 3, seed, 2202)
            if st > 168:
                col = tc.mix(col, rust, _clamp((st - 168) * 4))
            # efflorescence
            ef = tc.fbm(x, y, w, h, 3, 3, seed, 2203)
            if ef > 178:
                col = tc.mix(col, light, _clamp((ef - 178) * 3))
            # broad warm/cool mottle
            mo = tc.fbm(x, y, w, h, 2, 2, seed, 2205)
            col = tc.mix(col, mid, _clamp((mo - 110) // 3))
            s = tc.speckle(seed, 2204, x, y)
            if s > 241:
                col = tc.scale(col, 202)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T02 concrete floor
def concrete_floor(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", C["floor_base"]))
    dark = tc.hexrgb(p.get("dark", C["floor_dark"]))
    oil = tc.hexrgb(p.get("oil", C["floor_oil"]))
    dust = tc.hexrgb(p.get("dust", C["floor_dust"]))
    joint = tc.hexrgb(p.get("joint", C["floor_joint"]))
    mark = tc.hexrgb(p.get("mark", C["mark_yellow"]))
    r = tc.Rand(seed ^ 0xF10A)
    cracks = _crack_mask(w, h, seed, 0, 8, 220, r)
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 4, 4, seed, 2301)
            col = tc.mix(dark, base, _clamp((n - 90) * 2))
            o = tc.fbm(x, y, w, h, 5, 3, seed, 2302)
            if o > 172:
                col = tc.mix(col, oil, _clamp((o - 172) * 4))
            # expansion joints on a 256 grid, centred (never on tile edge)
            jx = x % 256
            jy = y % 256
            if jx in (127, 128) or jy in (127, 128):
                col = tc.mix(col, joint, 200)
            # tyre / tow tracks: two soft, noise-broken bands per 128 px
            tx = x % 128
            dtr = min(abs(tx - 57), abs(tx - 93))
            if dtr < 12:
                band = 12 - dtr
                tm = tc.fbm(x, y, w, h, 6, 3, seed, 2306)
                strength = band * (0.30 + 0.70 * tm / 255)
                col = tc.scale(col, 255 - int(strength * 3.0))
            # dusty patches
            du = tc.fbm(x, y, w, h, 3, 3, seed, 2305)
            if du > 182:
                col = tc.mix(col, dust, _clamp((du - 182) * 3))
            # faded marking fragments
            mk = tc.fbm_aniso(x, y, w, h, 8, 4, 3, seed, 2303)
            if mk > 210:
                col = tc.mix(col, mark, _clamp((mk - 210) * 8))
            if cracks[y * w + x]:
                col = tc.scale(col, 178)
            s = tc.speckle(seed, 2304, x, y)
            if s > 244:
                col = tc.scale(col, 214)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T03 concrete block
def concrete_block(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", C["block_base"]))
    dark = tc.hexrgb(p.get("dark", C["block_dark"]))
    mortar = tc.hexrgb(p.get("mortar", C["block_mortar"]))
    rows = 8
    per_row = 4
    bh = h // rows          # 32
    bw = w // per_row       # 64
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
                col = tc.scale(mortar, 214 + (tc.speckle(seed, 2401, x, y) & 31))
            else:
                tone = tc.cell_hash(seed, 2402, col_i, row) & 0xFF
                col = tc.mix(dark, base, tone)
                n = tc.fbm(x, y, w, h, 6, 3, seed, 2403)
                col = tc.scale(col, 198 + n * 57 // 255)
                if d < 2:
                    col = tc.scale(col, 186)
                # aggregate pores
                pc = tc.speckle(seed, 2404, x // 2, y // 2)
                if pc > 236:
                    col = tc.scale(col, 170)
                elif pc < 20:
                    col = tc.scale(col, 215)
                st = tc.fbm_aniso(x, y, w, h, 40, 2, 2, seed, 2405)
                if st > 200:
                    col = tc.mix(col, dark, (st - 200) * 4)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T04 asphalt
def asphalt(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", C["asph_base"]))
    alt = tc.hexrgb(p.get("alt", C["asph_alt"]))
    oil = tc.hexrgb(p.get("oil", C["asph_oil"]))
    crackc = tc.hexrgb(p.get("crack", C["asph_crack"]))
    mark = tc.hexrgb(p.get("mark", C["mark_white"]))
    crack_count = int(p.get("cracks", 7))
    r = tc.Rand(seed ^ 0xA531)
    cracks = _crack_mask(w, h, seed, 0, crack_count, 280, r)
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 4, 4, seed, 2501)
            col = tc.mix(base, alt, _clamp((n - 100) * 2))
            o = tc.fbm(x, y, w, h, 3, 3, seed, 2502)
            if o > 172:
                col = tc.mix(col, oil, (o - 172) * 4)
            # fine aggregate
            ag = tc.speckle(seed, 2503, x, y)
            if ag > 224:
                col = tc.scale(col, 150 + (ag & 31))
            elif ag < 26:
                col = tc.scale(col, 118)
            # faded lane-marking fragments: elongated streaks, eroded by speckle
            mk = tc.fbm_aniso(x, y, w, h, 16, 2, 3, seed, 2504)
            if mk > 214 and tc.speckle(seed, 2506, x // 2, y // 2) < 236:
                col = tc.mix(col, mark, _clamp((mk - 214) * 4))
            if cracks[y * w + x]:
                col = crackc
            s = tc.speckle(seed, 2505, x, y)
            d = (s - 128) * 11 // 2560
            col = (_clamp(col[0] + col[0] * d // 100),
                   _clamp(col[1] + col[1] * d // 100),
                   _clamp(col[2] + col[2] * d // 100))
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T05 gravel
def gravel(w: int, h: int, seed: int, p: dict):
    a = tc.hexrgb(p.get("a", C["grav_a"]))
    b = tc.hexrgb(p.get("b", C["grav_b"]))
    hi = tc.hexrgb(p.get("hi", C["grav_hi"]))
    lo = tc.hexrgb(p.get("lo", C["grav_lo"]))
    cell = 4
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 6, 3, seed, 2601)
            col = tc.mix(b, a, _clamp((n - 96) * 2))
            ci, cj = x // cell, y // cell
            hh = tc.cell_hash(seed, 2602, ci, cj) & 0xFF
            if hh > 200:
                col = tc.mix(col, hi, 150)
            elif hh < 48:
                col = tc.mix(col, lo, 150)
            # pebble shading within the 4px cell
            lx, ly = x % cell, y % cell
            if lx == 0 or ly == 0:
                col = tc.scale(col, 178)
            elif lx == 1 and ly == 1:
                col = tc.scale(col, 214)
            # occasional larger stone
            big = tc.cell_hash(seed, 2603, x // 16, y // 16) & 0xFF
            if big > 236:
                col = tc.mix(col, hi, 90)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T06 ground dirt
def ground_dirt(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", C["dirt_base"]))
    alt = tc.hexrgb(p.get("alt", C["dirt_alt"]))
    dry = tc.hexrgb(p.get("dry", C["dirt_dry"]))
    dark = tc.hexrgb(p.get("dark", C["dirt_dark"]))
    peb = tc.hexrgb(p.get("pebble", C["dirt_pebble"]))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 5, 4, seed, 2701)
            col = tc.mix(dark, base, _clamp((n - 80) * 2))
            pa = tc.fbm(x, y, w, h, 3, 3, seed, 2702)
            if pa > 168:
                col = tc.mix(col, alt, (pa - 168) * 3)
            if pa > 205:
                col = tc.mix(col, dry, (pa - 205) * 4)
            # faint compacted rut bands
            rut = tc.fbm_aniso(x, y, w, h, 6, 40, 2, seed, 2703)
            if rut > 196:
                col = tc.scale(col, 205)
            # small stones
            st = tc.speckle(seed, 2704, x // 3, y // 3)
            if st > 214:
                col = tc.mix(col, peb, 170)
            elif st < 30:
                col = tc.scale(col, 150)
            s = tc.speckle(seed, 2705, x, y)
            if s > 246:
                col = tc.scale(col, 210)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T07-T10 corrugated / container
WAVE16 = (64, 120, 176, 220, 248, 255, 240, 205,
          150, 95, 45, 10, 0, 10, 30, 45)


def _wave(x: int, period: int) -> int:
    return WAVE16[((x & (period - 1)) * 16) // period]


def corrugated(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", C["corr_base"]))
    alt = tc.hexrgb(p.get("alt", C["corr_alt"]))
    rust_a = tc.hexrgb(p.get("rust_a", C["corr_rust_a"]))
    rust_b = tc.hexrgb(p.get("rust_b", C["corr_rust_b"]))
    period = int(p.get("period", 16))
    wave_amt = int(p.get("wave", 100))
    rust_amt = int(p.get("rust", 168))
    painted = bool(p.get("painted", False))
    primer = tc.hexrgb(p.get("primer", "#6d5a4f"))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 4, 3, seed, 2801)
            col = tc.mix(alt, base, _clamp((n - 90) * 2))
            wave = _wave(x, period)
            m = 150 + (wave * wave_amt) // 255
            col = tc.scale(col, m)
            if painted:
                chip = tc.fbm(x, y, w, h, 8, 3, seed, 2806)
                # paint fails first on exposed rib crests, plus scattered chips
                if wave > 168 and chip > 158:
                    col = tc.mix(col, primer, _clamp((chip - 158) * 5))
                elif chip > 212:
                    col = tc.mix(col, primer, _clamp((chip - 212) * 8))
            # rust streaks from sheet overlaps / edges
            st = tc.fbm_aniso(x, y, w, h, 48, 2, 3, seed, 2802)
            if st > rust_amt:
                rc = rust_a if st > rust_amt + 28 else rust_b
                col = tc.mix(col, rc, _clamp((st - rust_amt) * 4))
            # horizontal sheet overlap seams every 128 (offset 64)
            ry = y % 128
            if ry in (63, 64):
                col = tc.scale(col, 168)
            elif ry == 66:
                col = tc.scale(col, 220)
            # scratches
            if (y & 31) == 12 and (tc.cell_hash(seed, 2803, x >> 2, y) & 31) == 0:
                col = tc.scale(col, 226)
            s = tc.speckle(seed, 2804, x, y)
            if s > 244:
                col = tc.scale(col, 205)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


def container_side(w: int, h: int, seed: int, p: dict):
    # Neutral faded paint so vertex/material tint can drive the 5 colour
    # families (rust orange / teal / ochre / graphite / bordeaux).
    base = tc.hexrgb(p.get("base", C["cont_base"]))
    alt = tc.hexrgb(p.get("alt", C["cont_alt"]))
    rust = tc.hexrgb(p.get("rust", C["cont_rust"]))
    period = 32
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 4, 3, seed, 2901)
            col = tc.mix(alt, base, _clamp((n - 92) * 2))
            wave = _wave(x, period)
            col = tc.scale(col, 158 + wave * 92 // 255)
            # horizontal rail seams (period 128, offset 0 is avoided: use 64)
            ry = y % 128
            if ry in (62, 63, 64):
                col = tc.scale(col, 150)
            elif ry == 66:
                col = tc.scale(col, 214)
            # rust runs concentrated near seams
            st = tc.fbm_aniso(x, y, w, h, 40, 2, 3, seed, 2902)
            if st > 176:
                col = tc.mix(col, rust, _clamp((st - 176) * 5))
            # faint old-paint patches (still neutral)
            pp = tc.fbm(x, y, w, h, 3, 2, seed, 2903)
            if pp > 190:
                col = tc.scale(col, 222)
            # periodic rivets along the rail lines
            if (y % 128) in (58, 70) and (x % 64) in (30, 31, 32, 33):
                col = tc.scale(col, 150)
            s = tc.speckle(seed, 2904, x, y)
            if s > 245:
                col = tc.scale(col, 210)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T11 metal plate
def metal_plate(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", C["plate_base"]))
    alt = tc.hexrgb(p.get("alt", C["plate_alt"]))
    hi = tc.hexrgb(p.get("hi", C["plate_hi"]))
    rust = tc.hexrgb(p.get("rust", C["corr_rust_a"]))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm_aniso(x, y, w, h, 2, 48, 3, seed, 3001)
            col = tc.mix(alt, base, _clamp((n - 90) * 2))
            # recessed frame inset 12px (tiles as separate plates)
            if 10 <= x <= w - 11 and 10 <= y <= h - 11:
                pass
            else:
                col = tc.scale(col, 168)
            if x in (12, 13) or y in (12, 13):
                col = tc.scale(col, 214)
            # brushed scratches
            sc = tc.fbm_aniso(x, y, w, h, 2, 64, 2, seed, 3002)
            if sc > 205 and (y & 1):
                col = tc.mix(col, hi, 90)
            # rivets on a 64 grid offset 32
            rx = (x - 32) % 64
            ry = (y - 32) % 64
            if rx <= 3 and ry <= 3:
                d2 = (rx - 1) ** 2 + (ry - 1) ** 2
                if d2 <= 4:
                    col = tc.scale(col, 235 if d2 <= 1 else 175)
            # rust bleed around rivets / frame
            rb = tc.fbm_aniso(x, y, w, h, 24, 2, 2, seed, 3003)
            if rb > 200 and (x < 26 or x > w - 27 or y < 26 or y > h - 27):
                col = tc.mix(col, rust, (rb - 200) * 4)
            s = tc.speckle(seed, 3004, x, y)
            if s > 246:
                col = tc.scale(col, 200)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T12 metal grate
def metal_grate(w: int, h: int, seed: int, p: dict):
    bar = tc.hexrgb(p.get("bar", C["grate_bar"]))
    hi = tc.hexrgb(p.get("hi", C["grate_hi"]))
    hole = tc.hexrgb(p.get("hole", C["grate_hole"]))
    rust = tc.hexrgb(p.get("rust", C["corr_rust_a"]))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            # bearing bars vertical every 16 (4px wide), cross bars every 32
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
                # rust mottling on the metal
                n = tc.fbm(x, y, w, h, 6, 3, seed, 3101)
                if n > 182:
                    col = tc.mix(col, rust, _clamp((n - 182) * 5))
                s = tc.speckle(seed, 3102, x, y)
                if s > 240:
                    col = tc.scale(col, 210)
            else:
                col = hole
                # depth gradient inside holes
                col = tc.scale(col, 120 + (bx * 6) + (by * 3))
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T13 shutter
def shutter(w: int, h: int, seed: int, p: dict):
    base = tc.hexrgb(p.get("base", C["shutter_base"]))
    alt = tc.hexrgb(p.get("alt", C["shutter_alt"]))
    hi = tc.hexrgb(p.get("hi", C["shutter_hi"]))
    rust = tc.hexrgb(p.get("rust", C["corr_rust_a"]))
    slat = 16
    buf = bytearray(w * h * 3)
    for y in range(h):
        sy = y % slat
        for x in range(w):
            n = tc.fbm(x, y, w, h, 4, 3, seed, 3201)
            col = tc.mix(alt, base, _clamp((n - 92) * 2))
            # slat curvature: bright top lip, dark bottom seam
            if sy == 0:
                col = tc.mix(col, hi, 150)
            elif sy in (1, 2):
                col = tc.scale(col, 112)
            elif sy == slat - 1:
                col = tc.scale(col, 150)
            else:
                shade = 200 + sy * 3
                col = tc.scale(col, min(255, shade))
            # vertical grime / rust streaks
            st = tc.fbm_aniso(x, y, w, h, 40, 2, 3, seed, 3202)
            if st > 176:
                col = tc.mix(col, rust, _clamp((st - 176) * 4))
            s = tc.speckle(seed, 3203, x, y)
            if s > 245:
                col = tc.scale(col, 205)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T14 old brick
def brick_old(w: int, h: int, seed: int, p: dict):
    brick_a = tc.hexrgb(p.get("brick_a", C["brick_a"]))
    brick_b = tc.hexrgb(p.get("brick_b", C["brick_b"]))
    mortar = tc.hexrgb(p.get("mortar", C["brick_mortar"]))
    soot = tc.hexrgb(p.get("soot", C["brick_soot"]))
    hi = tc.hexrgb(p.get("hi", C["brick_hi"]))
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
                col = tc.scale(mortar, 216 + (tc.speckle(seed, 3301, x, y) & 31))
            else:
                tone = tc.cell_hash(seed, 3302, col_i, row) & 0xFF
                col = tc.mix(brick_b, brick_a, tone)
                n = tc.fbm(x, y, w, h, 6, 3, seed, 3303)
                col = tc.scale(col, 198 + n * 57 // 255)
                if d < 2:
                    col = tc.scale(col, 184)
                so = tc.fbm(x, y, w, h, 3, 3, seed, 3304)
                if so > 168:
                    col = tc.mix(col, soot, (so - 168) * 3)
                if tc.speckle(seed, 3305, x, y) > 243:
                    col = tc.mix(col, hi, 120)
                # chipped faces
                if tc.speckle(seed, 3306, x, y) > 249:
                    col = tc.scale(col, 175)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T15 old wood planks
def wood_old(w: int, h: int, seed: int, p: dict):
    light = tc.hexrgb(p.get("light", C["wood_light"]))
    mid = tc.hexrgb(p.get("mid", C["wood_mid"]))
    dark = tc.hexrgb(p.get("dark", C["wood_dark"]))
    grey = tc.hexrgb(p.get("grey", C["wood_grey"]))
    planks = 8
    pw = w // planks
    r = tc.Rand(seed ^ 0x77A5)
    knots = [(r.rng(w), r.rng(h), 6 + r.rng(4)) for _ in range(4)]
    nails = [(r.rng(w), r.rng(h)) for _ in range(14)]
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            plank = x // pw
            lx = x % pw
            tone = tc.clamp8(tc.cell_hash(seed, 3401, plank, 0) & 0xFF)
            g = tc.fbm_aniso(x, y, w, h, 32, 2, 3, seed, 3402)
            tt = tc.clamp8((g + tone) // 2)
            col = tc.mix(dark, light, tt)
            if tt > 150:
                col = tc.mix(col, mid, 90)
            # weathered grey wash
            gw = tc.fbm_aniso(x, y, w, h, 16, 2, 2, seed, 3405)
            if gw > 180:
                col = tc.mix(col, grey, (gw - 180) * 3)
            if lx < 2:
                col = tc.scale(col, 138)
            cr = tc.fbm_aniso(x, y, w, h, 64, 3, 2, seed, 3403)
            if cr > 200 and (x & 3) == 0:
                col = tc.scale(col, 172)
            for kx, ky, kr in knots:
                dx = x - kx
                if dx > w // 2:
                    dx -= w
                elif dx < -w // 2:
                    dx += w
                dy = y - ky
                if dy > h // 2:
                    dy -= h
                elif dy < -h // 2:
                    dy += h
                if dx * dx + dy * dy < kr * kr:
                    col = tc.scale(col, 158)
            for nx, ny in nails:
                if abs(x - nx) <= 1 and abs(y - ny) <= 1:
                    col = tc.scale(col, 148)
            s = tc.speckle(seed, 3404, x, y)
            if s > 246:
                col = tc.mix(col, tc.hexrgb("#a09478"), 130)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T16 roof bitumen
def roof_bitumen(w: int, h: int, seed: int, p: dict):
    a = tc.hexrgb(p.get("a", C["bit_a"]))
    b = tc.hexrgb(p.get("b", C["bit_b"]))
    grav = tc.hexrgb(p.get("grav", C["bit_grav"]))
    patch = tc.hexrgb(p.get("patch", C["bit_patch"]))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, 4, 4, seed, 3501)
            col = tc.mix(b, a, _clamp((n - 100) * 2))
            s = tc.speckle(seed, 3502, x, y)
            if s > 205:
                col = tc.mix(col, grav, _clamp((s - 205) * 3))
            elif s < 45:
                col = tc.mix(col, tc.scale(grav, 150), _clamp((45 - s) * 3))
            # roll seams horizontal every 64 offset 32
            if (y % 64) in (31, 32):
                col = tc.scale(col, 150)
            # repair patches
            pp = tc.fbm(x, y, w, h, 3, 2, seed, 3503)
            if pp > 174:
                col = tc.mix(col, patch, (pp - 174) * 3)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T17 hazard stripes
def hazard(w: int, h: int, seed: int, p: dict):
    yellow = tc.hexrgb(p.get("yellow", C["haz_yellow"]))
    dark = tc.hexrgb(p.get("dark", C["haz_dark"]))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            band = ((x + y) // 32) & 1
            col = yellow if band else dark
            n = tc.fbm(x, y, w, h, 4, 3, seed, 3601)
            if n > 166:
                col = tc.scale(col, 206)
            s = tc.speckle(seed, 3602, x, y)
            if s > 236:
                col = tc.scale(col, 176)
            i = (y * w + x) * 3
            buf[i], buf[i + 1], buf[i + 2] = col
    return COLOR_RGB, bytes(buf)


# ============================================================ T18 detail noise
def detail_noise(w: int, h: int, seed: int, p: dict):
    freq = int(p.get("freq", 28))
    buf = bytearray(w * h * 3)
    for y in range(h):
        for x in range(w):
            n = tc.fbm(x, y, w, h, freq, 3, seed, 3701)
            s = tc.speckle(seed, 3702, x, y)
            v = 128 + (n - 128) * 52 // 100 + (s - 128) * 18 // 100
            v = _clamp(v)
            i = (y * w + x) * 3
            buf[i] = buf[i + 1] = buf[i + 2] = v
    return COLOR_RGB, bytes(buf)


# ============================================================ T19 glow radial (+flare)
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
            # soft core -> transparent edge, gamma-ish falloff
            if d <= 1.0:
                a = int(255 * max(0.0, 1.0 - d) ** 1.7)
            else:
                a = 0
            if flare:
                # horizontal / vertical star cross (thick, full length)
                ax = max(0.0, 1.0 - abs(dy) * 6.0) * max(0.0, 1.0 - abs(dx) * 1.0)
                ay = max(0.0, 1.0 - abs(dx) * 6.0) * max(0.0, 1.0 - abs(dy) * 1.0)
                # faint diagonal streaks
                d1 = abs(dx - dy) / 1.414
                d2 = abs(dx + dy) / 1.414
                dg = (max(0.0, 1.0 - d1 * 16.0) + max(0.0, 1.0 - d2 * 16.0)) * 0.22
                star = max(ax, ay) + dg
                a = max(a, int(255 * min(1.0, star) * (0.5 + 0.5 * max(0.0, 1.0 - d))))
            # ordered-ish dither / grain on alpha to kill banding
            dth = tc.BAYER4[y & 3][x & 3]
            a = _clamp(a + (dth - 8) * 2)
            gr = tc.speckle(seed, 3801, x, y)
            if gr > 250 and a > 30:
                a = _clamp(a + 22)
            i = (y * w + x) * 4
            # warm white core, neutral toward edge
            buf[i] = 255
            buf[i + 1] = 252
            buf[i + 2] = 244
            buf[i + 3] = a
    return COLOR_RGBA, bytes(buf)


# ============================================================ atlas generators
sys.path.insert(0, str(HERE))
import bv_atlases as BA  # noqa: E402

GEN = {
    "concrete_wall": concrete_wall,
    "concrete_floor": concrete_floor,
    "concrete_block": concrete_block,
    "asphalt": asphalt,
    "gravel": gravel,
    "ground_dirt": ground_dirt,
    "corrugated": corrugated,
    "container_side": container_side,
    "metal_plate": metal_plate,
    "metal_grate": metal_grate,
    "shutter": shutter,
    "brick_old": brick_old,
    "wood_old": wood_old,
    "roof_bitumen": roof_bitumen,
    "hazard": hazard,
    "detail_noise": detail_noise,
    "glow_radial": glow_radial,
    "neon_sign_atlas": BA.neon_sign_atlas,
    "graffiti_atlas": BA.graffiti_atlas,
    "zone_sign_atlas": BA.zone_sign_atlas,
    "arrow_decal": BA.arrow_decal,
    "prop_atlas": BA.prop_atlas,
}

# Inherited by variant records unless overridden.
_INHERIT = ("generator", "w", "h", "tileable", "format", "has_alpha",
            "atlas", "source", "license")

_CC0 = "procedural"
_LIC = "CC0-1.0"


def _atlas(cols, rows, cw, ch, cells):
    return {"cols": cols, "rows": rows, "cell_w": cw, "cell_h": ch,
            "order": "row-major, top-left origin", "cells": list(cells)}


# --------------------------------------------------------------- slot registry
# Order is the design-doc T01..T24 order.  Each slot is also the primary item;
# entries in "variants" are complete extra textures (anti-tiling / colours).
SLOTS = [
    {
        "slot": "T01", "id": "bv_concrete_wall", "file": "bv_concrete_wall.png",
        "generator": "concrete_wall", "w": 512, "h": 512, "size": [512, 512],
        "seed": 18101, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC,
        "params": {},
        "notes": "Hangar/ruin concrete wall; form panels, rust streaks, efflorescence.",
        "variants": [
            {"id": "bv_concrete_wall_b", "file": "bv_concrete_wall_b.png",
             "seed": 18111, "role": "tone-warm",
             "tone": "warm sunset-stained",
             "params": {"base": "#94877a", "mid": "#7d7166", "dark": "#655a50",
                        "light": "#b3a78f"}},
            {"id": "bv_concrete_wall_c", "file": "bv_concrete_wall_c.png",
             "seed": 18121, "role": "tone-cool",
             "tone": "cool shaded blue-grey",
             "params": {"base": "#828a8e", "mid": "#6d757a", "dark": "#585f64",
                        "light": "#a7b1b6", "rust": "#7c4a30"}},
        ],
    },
    {
        "slot": "T02", "id": "bv_concrete_floor", "file": "bv_concrete_floor.png",
        "generator": "concrete_floor", "w": 512, "h": 512, "size": [512, 512],
        "seed": 18201, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC,
        "params": {},
        "notes": "Hangar/yard floor; expansion joints, oil, tyre tracks, cracks.",
        "variants": [
            {"id": "bv_concrete_floor_b", "file": "bv_concrete_floor_b.png",
             "seed": 18211, "role": "tone-oily", "tone": "dark oil-worn",
             "params": {"base": "#6f6d64", "dark": "#56544c",
                        "oil": "#38362e", "dust": "#837d6c"}},
            {"id": "bv_concrete_floor_c", "file": "bv_concrete_floor_c.png",
             "seed": 18221, "role": "tone-dusty", "tone": "light dusty",
             "params": {"base": "#8b877a", "dark": "#716d62",
                        "dust": "#a8a18c"}},
        ],
    },
    {
        "slot": "T03", "id": "bv_concrete_block", "file": "bv_concrete_block.png",
        "generator": "concrete_block", "w": 256, "h": 256, "size": [256, 256],
        "seed": 18301, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC, "params": {},
        "notes": "CMU block wall / columns / barriers, running bond.",
        "variants": [],
    },
    {
        "slot": "T04", "id": "bv_asphalt", "file": "bv_asphalt.png",
        "generator": "asphalt", "w": 512, "h": 512, "size": [512, 512],
        "seed": 18401, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC,
        "params": {},
        "notes": "Road / runway / parking; cracked aggregate, oil, faded markings.",
        "variants": [
            {"id": "bv_asphalt_b", "file": "bv_asphalt_b.png",
             "seed": 18411, "role": "tone-faded", "tone": "faded repaired",
             "params": {"base": "#4a4c4e", "alt": "#5d5f61", "cracks": 9}},
            {"id": "bv_asphalt_c", "file": "bv_asphalt_c.png",
             "seed": 18421, "role": "tone-fresh", "tone": "darker fine aggregate",
             "params": {"base": "#333537", "alt": "#424547", "cracks": 5}},
        ],
    },
    {
        "slot": "T05", "id": "bv_gravel", "file": "bv_gravel.png",
        "generator": "gravel", "w": 256, "h": 256, "size": [256, 256],
        "seed": 18501, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC, "params": {},
        "notes": "Shoulders / Z13 yard; small pebbles.",
        "variants": [],
    },
    {
        "slot": "T06", "id": "bv_ground_dirt", "file": "bv_ground_dirt.png",
        "generator": "ground_dirt", "w": 512, "h": 512, "size": [512, 512],
        "seed": 18601, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC, "params": {},
        "notes": "Vacant ground / dry soil with ruts and stones.",
        "variants": [],
    },
    {
        "slot": "T07", "id": "bv_corr_rust", "file": "bv_corr_rust.png",
        "generator": "corrugated", "w": 512, "h": 512, "size": [512, 512],
        "seed": 18701, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC,
        "params": {"period": 16, "rust": 168},
        "notes": "Dark bare corrugated steel with rust; roofs / fences / sheds.",
        "variants": [
            {"id": "bv_corr_rust_b", "file": "bv_corr_rust_b.png",
             "seed": 18711, "role": "rust-heavy", "tone": "heavy orange rust",
             "params": {"rust": 148, "rust_a": "#b05a26",
                        "rust_b": "#8a2f1e"}},
            {"id": "bv_corr_rust_c", "file": "bv_corr_rust_c.png",
             "seed": 18721, "role": "tone-graphite", "tone": "dark graphite",
             "params": {"base": "#566064", "alt": "#454e52", "wave": 80,
                        "rust": 178}},
        ],
    },
    {
        "slot": "T08", "id": "bv_corr_teal", "file": "bv_corr_teal.png",
        "generator": "corrugated", "w": 512, "h": 512, "size": [512, 512],
        "seed": 18801, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC,
        "params": {"base": "#407e87", "alt": "#33666e", "primer": "#6d5a4f",
                   "painted": True, "rust": 172},
        "notes": "Faded teal painted corrugated steel, chipped to rust.",
        "variants": [
            {"id": "bv_corr_teal_b", "file": "bv_corr_teal_b.png",
             "seed": 18811, "role": "rust-heavy", "tone": "more rust chips",
             "params": {"rust": 150}},
        ],
    },
    {
        "slot": "T09", "id": "bv_corr_green", "file": "bv_corr_green.png",
        "generator": "corrugated", "w": 512, "h": 512, "size": [512, 512],
        "seed": 18901, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC,
        "params": {"base": "#5d7450", "alt": "#495d40", "primer": "#6b5a48",
                   "painted": True, "rust": 172},
        "notes": "Faded industrial green corrugated steel with rust.",
        "variants": [
            {"id": "bv_corr_green_b", "file": "bv_corr_green_b.png",
             "seed": 18911, "role": "rust-heavy", "tone": "more rust chips",
             "params": {"rust": 150}},
        ],
    },
    {
        "slot": "T10", "id": "bv_container", "file": "bv_container.png",
        "generator": "container_side", "w": 512, "h": 512, "size": [512, 512],
        "seed": 19001, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC, "params": {},
        "notes": "Neutral faded container corrugation; vertex/material tint "
                 "drives the five container colour families.",
        "variants": [],
    },
    {
        "slot": "T11", "id": "bv_metal_plate", "file": "bv_metal_plate.png",
        "generator": "metal_plate", "w": 256, "h": 256, "size": [256, 256],
        "seed": 19101, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC, "params": {},
        "notes": "Riveted steel plate for gates / beams / shields.",
        "variants": [],
    },
    {
        "slot": "T12", "id": "bv_metal_grate", "file": "bv_metal_grate.png",
        "generator": "metal_grate", "w": 256, "h": 256, "size": [256, 256],
        "seed": 19201, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC, "params": {},
        "notes": "Walkway grating (opaque painted holes); bridge decks.",
        "variants": [],
    },
    {
        "slot": "T13", "id": "bv_shutter", "file": "bv_shutter.png",
        "generator": "shutter", "w": 256, "h": 256, "size": [256, 256],
        "seed": 19301, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC, "params": {},
        "notes": "Roller-shutter horizontal slats for hangar / bunker doors.",
        "variants": [],
    },
    {
        "slot": "T14", "id": "bv_brick_old", "file": "bv_brick_old.png",
        "generator": "brick_old", "w": 512, "h": 512, "size": [512, 512],
        "seed": 19401, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC,
        "params": {},
        "notes": "Old soot-stained brick for chimney Z14 and ruins.",
        "variants": [
            {"id": "bv_brick_old_b", "file": "bv_brick_old_b.png",
             "seed": 19411, "role": "tone-bordeaux", "tone": "dark bordeaux",
             "params": {"brick_a": "#6e3340", "brick_b": "#57282f",
                        "mortar": "#7d786c", "soot": "#2e2226"}},
            {"id": "bv_brick_old_c", "file": "bv_brick_old_c.png",
             "seed": 19421, "role": "tone-weathered", "tone": "pale weathered",
             "params": {"brick_a": "#8f5a44", "brick_b": "#74463a",
                        "mortar": "#9a9587", "hi": "#b07a5e"}},
        ],
    },
    {
        "slot": "T15", "id": "bv_wood_old", "file": "bv_wood_old.png",
        "generator": "wood_old", "w": 256, "h": 256, "size": [256, 256],
        "seed": 19501, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC, "params": {},
        "notes": "Weathered vertical planks for decks / crates / furniture.",
        "variants": [],
    },
    {
        "slot": "T16", "id": "bv_roof_bitumen", "file": "bv_roof_bitumen.png",
        "generator": "roof_bitumen", "w": 256, "h": 256, "size": [256, 256],
        "seed": 19601, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC, "params": {},
        "notes": "Dark bitumen roll roofing with fine gravel and seams.",
        "variants": [],
    },
    {
        "slot": "T17", "id": "bv_hazard", "file": "bv_hazard.png",
        "generator": "hazard", "w": 256, "h": 256, "size": [256, 256],
        "seed": 19701, "tileable": True, "format": "dxt1", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC, "params": {},
        "notes": "Yellow/black 45-degree hazard stripes, worn.",
        "variants": [],
    },
    {
        "slot": "T18", "id": "bv_detail_noise", "file": "bv_detail_noise.png",
        "generator": "detail_noise", "w": 256, "h": 256, "size": [256, 256],
        "seed": 19801, "tileable": True, "format": "r8", "has_alpha": False,
        "atlas": None, "source": _CC0, "license": _LIC, "params": {},
        "notes": "Fine neutral detail noise; packed as R8 (shader reads .rgb "
                 "which the GL backend replicates from luminance).",
        "variants": [],
    },
    {
        "slot": "T19", "id": "bv_glow_radial", "file": "bv_glow_radial.png",
        "generator": "glow_radial", "w": 128, "h": 128, "size": [128, 128],
        "seed": 19901, "tileable": False, "format": "rgba8", "has_alpha": True,
        "atlas": None, "source": _CC0, "license": _LIC, "params": {},
        "notes": "Soft radial halo, white core to transparent, dithered alpha.",
        "variants": [
            {"id": "bv_glow_flare", "file": "bv_glow_flare.png",
             "seed": 19911, "role": "flare",
             "tone": "radial plus 4-point star streak",
             "params": {"flare": True}},
        ],
    },
    {
        "slot": "T20", "id": "bv_neon_sign_atlas",
        "file": "bv_neon_sign_atlas.png",
        "generator": "neon_sign_atlas", "w": 512, "h": 256,
        "size": [512, 256], "seed": 20001, "tileable": False,
        "format": "rgba8", "has_alpha": True,
        "atlas": _atlas(2, 2, 256, 128, [
            "NODE-9 magenta/cyan + NORTH NODE",
            "SHOP-03 cold + EAST HALL",
            "OPEN warm amber + 24 H",
            "cyan neon arrow + magenta accent"]),
        "source": _CC0, "license": _LIC, "params": {},
        "notes": "Emissive neon sign atlas with blurred glow + hot core.",
        "variants": [],
    },
    {
        "slot": "T21", "id": "bv_graffiti_atlas",
        "file": "bv_graffiti_atlas.png",
        "generator": "graffiti_atlas", "w": 512, "h": 512, "size": [512, 512],
        "seed": 20101, "tileable": False, "format": "rgba8", "has_alpha": True,
        "atlas": _atlas(2, 4, 256, 128, [
            "big 9 + cyan/magenta swoosh", "NO NODE tag + underline",
            "geometric skull", "gear/cog with 9", "RUST drip tag",
            "abstract chevrons + stars", "X marker + ring",
            "crown + 9 tag"]),
        "source": _CC0, "license": _LIC, "params": {},
        "notes": "Transparent graffiti tags / decals for walls and containers.",
        "variants": [],
    },
    {
        "slot": "T22", "id": "bv_zone_sign_atlas",
        "file": "bv_zone_sign_atlas.png",
        "generator": "zone_sign_atlas", "w": 512, "h": 512,
        "size": [512, 512], "seed": 20201, "tileable": False,
        "format": "rgba8", "has_alpha": True,
        "atlas": _atlas(4, 4, 128, 128,
                        [f"{c} {l}" for c, l, _ in BA.ZONE_LABELS]
                        + ["HAZARD !", "EXIT arrow"]),
        "source": _CC0, "license": _LIC, "params": {},
        "notes": "Zone number plates Z01..Z14 plus hazard and exit cells.",
        "variants": [],
    },
    {
        "slot": "T23", "id": "bv_arrow_decal", "file": "bv_arrow_decal.png",
        "generator": "arrow_decal", "w": 128, "h": 128, "size": [128, 128],
        "seed": 20301, "tileable": False, "format": "rgba8", "has_alpha": True,
        "atlas": None, "source": _CC0, "license": _LIC,
        "params": {"color": "cyan"},
        "notes": "Route arrow decal pointing up (+V), outlined and worn.",
        "variants": [
            {"id": "bv_arrow_decal_magenta",
             "file": "bv_arrow_decal_magenta.png", "seed": 20311,
             "role": "color-magenta", "tone": "magenta route arrow",
             "params": {"color": "magenta"}},
        ],
    },
    {
        "slot": "T24", "id": "bv_prop_atlas", "file": "bv_prop_atlas.png",
        "generator": "prop_atlas", "w": 512, "h": 512, "size": [512, 512],
        "seed": 20401, "tileable": False, "format": "dxt1", "has_alpha": False,
        "atlas": _atlas(4, 4, 128, 128, list(BA.PROP_KINDS)),
        "source": _CC0, "license": _LIC, "params": {},
        "notes": "16 retro prop icons on opaque dark cells for cards/boxes.",
        "variants": [],
    },
]


# --------------------------------------------------------------- generation
def _emit(item: dict, out_dir: Path) -> dict:
    gen = GEN[item["generator"]]
    w, h = int(item["w"]), int(item["h"])
    ctype, pixels = gen(w, h, int(item["seed"]), item.get("params") or {})
    png = tc.encode_png(w, h, ctype, pixels)
    target = out_dir / item["file"]
    tmp = target.with_name(target.name + ".tmp")
    tmp.write_bytes(png)
    tmp.replace(target)
    item["png_bytes"] = len(png)
    item["sha256"] = hashlib.sha256(png).hexdigest()
    return item


def build(out_dir: Path) -> dict:
    out_dir.mkdir(parents=True, exist_ok=True)
    total_png = 0
    total_bytes = 0
    for slot in SLOTS:
        _emit(slot, out_dir)
        total_png += 1
        total_bytes += slot["png_bytes"]
        parent_params = dict(slot.get("params") or {})
        inherited = {k: slot[k] for k in _INHERIT if k in slot}
        resolved_variants = []
        for v in slot.get("variants", []):
            vparams = dict(v.pop("params", None) or {})
            merged = dict(inherited)
            merged.update(v)
            merged_params = dict(parent_params)
            merged_params.update(vparams)
            merged["params"] = merged_params
            merged["size"] = [int(merged["w"]), int(merged["h"])]
            _emit(merged, out_dir)
            total_png += 1
            total_bytes += merged["png_bytes"]
            resolved_variants.append(merged)
        slot["variants"] = resolved_variants

    manifest = {
        "schema": "bv_texture_manifest-1.0",
        "level": "bando_v2",
        "generated_by": "levels/bando_v2/src/textures/gen_bv_textures.py",
        "atlas_module": "levels/bando_v2/src/textures/bv_atlases.py",
        "license": "Generated texture pixels: CC0-1.0; generator code: MIT.",
        "mttex_asset_prefix": "levels/bando_v2",
        "tex_uri_prefix": "tex://levels/bando_v2",
        "build_command": "python levels/bando_v2/build_textures.py "
                         "--asset-dir <asset-dir>",
        "slot_count": len(SLOTS),
        "texture_count": total_png,
        "png_total_bytes": total_bytes,
        "slots": SLOTS,
    }
    mpath = out_dir / "texture_manifest.json"
    mtmp = mpath.with_name(mpath.name + ".tmp")
    mtmp.write_text(json.dumps(manifest, indent=2, ensure_ascii=True) + "\n",
                    encoding="utf-8")
    mtmp.replace(mpath)
    return manifest


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(
        description="Generate all bando_v2 texture PNG sources + manifest.")
    ap.add_argument("--out-dir", default=str(HERE),
                    help="output directory (default: this texture folder)")
    args = ap.parse_args(argv)
    out_dir = Path(args.out_dir).resolve()
    manifest = build(out_dir)
    print("gen_bv_textures: %d slots, %d PNGs, %d bytes -> %s"
          % (manifest["slot_count"], manifest["texture_count"],
             manifest["png_total_bytes"], out_dir))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
