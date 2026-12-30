# SPDX-License-Identifier: MIT
"""Deterministic ETC1 block encoder/decoder (stdlib only).

Canon: Khronos Data Format Specification 1.3 §21 "ETC1 Compressed Texture
Image Formats" (OES_compressed_ETC1_RGB8_texture).  No math/random/time/os
imports; all arithmetic is integer and deterministic.

Block layout (64-bit big-endian word from bytes q0..q7):
  bits 63..40  base colors / deltas
  bits 39..37  table codeword 1, bits 36..34 table codeword 2
  bit  33      diff bit (0 individual, 1 differential)
  bit  32      flip bit (0 -> two 2x4 subblocks side by side, 1 -> two 4x2)
  bits 31..16  MSB pixel-index bits (letter k = x*4 + y, bit 16 + k)
  bits 15..0   LSB pixel-index bits (bit k)
Pixel letter order is column-major: a=(0,0), b=(0,1), c=(0,2), d=(0,3),
e=(1,0), ... p=(3,3), so k = x*4 + y.  Pixel index value (MSB<<1|LSB):
00 -> +a (small positive), 01 -> +b (large positive), 10 -> -a (small
negative), 11 -> -b (large negative).
"""
from __future__ import annotations

# Intensity modifier tables (index 0..7): (-b, -a, +a, +b).
MODIFIER_TABLES = (
    (-8, -2, 2, 8),
    (-17, -5, 5, 17),
    (-29, -9, 9, 29),
    (-42, -13, 13, 42),
    (-60, -18, 18, 60),
    (-80, -24, 24, 80),
    (-106, -33, 33, 106),
    (-183, -47, 47, 183),
)

# Pixel index value -> modifier table position (see module docstring).
_IDX_TO_MOD = (2, 3, 1, 0)
# Modifier table position -> pixel index value.
_MOD_TO_IDX = (3, 2, 0, 1)

_EXT4 = tuple((v << 4) | v for v in range(16))
_EXT5 = tuple((v << 3) | (v >> 2) for v in range(32))


def etc1_block_bytes(w: int, h: int) -> int:
    """Compressed byte size of one ETC1 mip level."""
    bw = max(1, w // 4) if w >= 4 else 1
    bh = max(1, h // 4) if h >= 4 else 1
    return bw * bh * 8


def etc1_mip_bytes(w: int, h: int, mips: int) -> int:
    """Byte size of an ETC1 mip chain (matches .mtlvl canonical sizing)."""
    total = 0
    for m in range(mips):
        ww = max(1, w >> m) if m < 31 else 1
        hh = max(1, h >> m) if m < 31 else 1
        bw = max(1, ww // 4) if ww >= 4 else 1
        bh = max(1, hh // 4) if hh >= 4 else 1
        total += bw * bh * 8
    return total


def _clamp8(v: int) -> int:
    if v < 0:
        return 0
    if v > 255:
        return 255
    return v


def _encode_candidate(pixels, flip: int, diff: int):
    """Encode one 4x4 block candidate; returns (sse, word).

    pixels: list of 16 (r,g,b) in row-major order (index y*4+x).
    """
    # Split into the two 4x2 / 2x4 subblocks.
    sub = ([], [])
    for y in range(4):
        for x in range(4):
            s = (0 if x < 2 else 1) if flip == 0 else (0 if y < 2 else 1)
            sub[s].append(pixels[y * 4 + x])

    if diff:
        q1 = []
        q2 = []
        for ch in range(3):
            s1 = 0
            s2 = 0
            for p in sub[0]:
                s1 += p[ch]
            for p in sub[1]:
                s2 += p[ch]
            m1 = (s1 + 4) // 8
            m2 = (s2 + 4) // 8
            q1c = (m1 * 31 + 127) // 255
            q2c = (m2 * 31 + 127) // 255
            if q1c > 31:
                q1c = 31
            if q2c > 31:
                q2c = 31
            d = q2c - q1c
            if d > 3:
                d = 3
            elif d < -4:
                d = -4
            q2c = q1c + d
            if q2c < 0:
                q2c = 0
            elif q2c > 31:
                q2c = 31
            q1.append(q1c)
            q2.append(q2c)
        bases = [
            (_EXT5[q1[0]], _EXT5[q1[1]], _EXT5[q1[2]]),
            (_EXT5[q2[0]], _EXT5[q2[1]], _EXT5[q2[2]]),
        ]
    else:
        q1 = []
        q2 = []
        for ch in range(3):
            s1 = 0
            s2 = 0
            for p in sub[0]:
                s1 += p[ch]
            for p in sub[1]:
                s2 += p[ch]
            m1 = (s1 + 4) // 8
            m2 = (s2 + 4) // 8
            q1c = (m1 * 15 + 127) // 255
            q2c = (m2 * 15 + 127) // 255
            if q1c > 15:
                q1c = 15
            if q2c > 15:
                q2c = 15
            q1.append(q1c)
            q2.append(q2c)
        bases = [
            (_EXT4[q1[0]], _EXT4[q1[1]], _EXT4[q1[2]]),
            (_EXT4[q2[0]], _EXT4[q2[1]], _EXT4[q2[2]]),
        ]

    total_err = 0
    tables = [0, 0]
    idx_bits = [0, 0]  # packed pixel index value per pixel (row-major)
    for si in (0, 1):
        base_r, base_g, base_b = bases[si]
        spix = sub[si]
        best_err = None
        best_t = 0
        best_vals = None
        for t in range(8):
            tab = MODIFIER_TABLES[t]
            # (modifier, pixel index value)
            opts = ((tab[2], 0), (tab[3], 1), (tab[1], 2), (tab[0], 3))
            err = 0
            vals = []
            for (r, g, b) in spix:
                best_oe = None
                best_ov = 0
                for (mod, val) in opts:
                    cr = base_r + mod
                    cg = base_g + mod
                    cb = base_b + mod
                    cr = 0 if cr < 0 else (255 if cr > 255 else cr)
                    cg = 0 if cg < 0 else (255 if cg > 255 else cg)
                    cb = 0 if cb < 0 else (255 if cb > 255 else cb)
                    dr = r - cr
                    dg = g - cg
                    db = b - cb
                    e = dr * dr + dg * dg + db * db
                    if best_oe is None or e < best_oe:
                        best_oe = e
                        best_ov = val
                err += best_oe
                vals.append(best_ov)
            if best_err is None or err < best_err:
                best_err = err
                best_t = t
                best_vals = vals
        total_err += best_err
        tables[si] = best_t
        idx_bits[si] = best_vals

    # Map subblock pixel index values back to block pixel order.
    vals = [0] * 16
    i0 = 0
    i1 = 0
    for y in range(4):
        for x in range(4):
            s = (0 if x < 2 else 1) if flip == 0 else (0 if y < 2 else 1)
            if s == 0:
                vals[y * 4 + x] = idx_bits[0][i0]
                i0 += 1
            else:
                vals[y * 4 + x] = idx_bits[1][i1]
                i1 += 1

    word = 0
    if diff:
        word |= 1 << 33
        word |= (q1[0] & 0x1F) << 59
        word |= ((q2[0] - q1[0]) & 7) << 56
        word |= (q1[1] & 0x1F) << 51
        word |= ((q2[1] - q1[1]) & 7) << 48
        word |= (q1[2] & 0x1F) << 43
        word |= ((q2[2] - q1[2]) & 7) << 40
    else:
        word |= (q1[0] & 0xF) << 60
        word |= (q2[0] & 0xF) << 56
        word |= (q1[1] & 0xF) << 52
        word |= (q2[1] & 0xF) << 48
        word |= (q1[2] & 0xF) << 44
        word |= (q2[2] & 0xF) << 40
    word |= (tables[0] & 7) << 37
    word |= (tables[1] & 7) << 34
    word |= (flip & 1) << 32
    for y in range(4):
        for x in range(4):
            k = x * 4 + y
            v = vals[y * 4 + x]
            if v & 2:
                word |= 1 << (16 + k)
            if v & 1:
                word |= 1 << k
    return total_err, word


def encode_etc1_block(pixels) -> bytes:
    """Encode 16 RGB tuples (row-major) to one 8-byte ETC1 block."""
    best = None
    for flip in (0, 1):
        for diff in (0, 1):
            err, word = _encode_candidate(pixels, flip, diff)
            if best is None or err < best[0]:
                best = (err, word)
    return best[1].to_bytes(8, "big")


def encode_etc1(w: int, h: int, pixels, channels: int = 3) -> bytes:
    """Encode pixels (bytes: RGB/RGBA/gray) to ETC1 blocks.

    Block order is row-major over 4x4 blocks; blocks at the right/bottom edge
    replicate the last valid pixel (padding texels are ignored by decoders).
    """
    bw = max(1, w // 4) if w >= 4 else 1
    bh = max(1, h // 4) if h >= 4 else 1
    out = bytearray()
    for by in range(bh):
        for bx in range(bw):
            pix = []
            for ly in range(4):
                sy = by * 4 + ly
                if sy >= h:
                    sy = h - 1
                for lx in range(4):
                    sx = bx * 4 + lx
                    if sx >= w:
                        sx = w - 1
                    if channels == 1:
                        i = sy * w + sx
                        v = pixels[i]
                        pix.append((v, v, v))
                    elif channels == 3:
                        i = (sy * w + sx) * 3
                        pix.append((pixels[i], pixels[i + 1], pixels[i + 2]))
                    else:
                        i = (sy * w + sx) * 4
                        pix.append((pixels[i], pixels[i + 1], pixels[i + 2]))
            out += encode_etc1_block(pix)
    return bytes(out)


def decode_etc1(data: bytes, w: int, h: int) -> bytearray:
    """Decode ETC1 blocks to RGB8 (w*h*3 bytes, row-major)."""
    bw = max(1, w // 4) if w >= 4 else 1
    bh = max(1, h // 4) if h >= 4 else 1
    out = bytearray(w * h * 3)
    off = 0
    for by in range(bh):
        for bx in range(bw):
            if off + 8 > len(data):
                raise ValueError("truncated ETC1 block data")
            word = int.from_bytes(data[off:off + 8], "big")
            off += 8
            diff = (word >> 33) & 1
            flip = (word >> 32) & 1
            t1 = (word >> 37) & 7
            t2 = (word >> 34) & 7
            if diff:
                r = (word >> 59) & 0x1F
                rd = (word >> 56) & 7
                if rd >= 4:
                    rd -= 8
                g = (word >> 51) & 0x1F
                gd = (word >> 48) & 7
                if gd >= 4:
                    gd -= 8
                b = (word >> 43) & 0x1F
                bd = (word >> 40) & 7
                if bd >= 4:
                    bd -= 8
                c1 = (_EXT5[r], _EXT5[g], _EXT5[b])
                r2 = r + rd
                g2 = g + gd
                b2 = b + bd
                r2 = 0 if r2 < 0 else (31 if r2 > 31 else r2)
                g2 = 0 if g2 < 0 else (31 if g2 > 31 else g2)
                b2 = 0 if b2 < 0 else (31 if b2 > 31 else b2)
                c2 = (_EXT5[r2], _EXT5[g2], _EXT5[b2])
            else:
                r1 = (word >> 60) & 0xF
                r2 = (word >> 56) & 0xF
                g1 = (word >> 52) & 0xF
                g2 = (word >> 48) & 0xF
                b1 = (word >> 44) & 0xF
                b2 = (word >> 40) & 0xF
                c1 = (_EXT4[r1], _EXT4[g1], _EXT4[b1])
                c2 = (_EXT4[r2], _EXT4[g2], _EXT4[b2])
            tab1 = MODIFIER_TABLES[t1]
            tab2 = MODIFIER_TABLES[t2]
            for y in range(4):
                sy = by * 4 + y
                if sy >= h:
                    continue
                for x in range(4):
                    sx = bx * 4 + x
                    if sx >= w:
                        continue
                    k = x * 4 + y
                    val = (((word >> (16 + k)) & 1) << 1) | ((word >> k) & 1)
                    s = 0 if ((x < 2) if flip == 0 else (y < 2)) else 1
                    if s == 0:
                        mod = tab1[_IDX_TO_MOD[val]]
                        base = c1
                    else:
                        mod = tab2[_IDX_TO_MOD[val]]
                        base = c2
                    di = (sy * w + sx) * 3
                    out[di] = _clamp8(base[0] + mod)
                    out[di + 1] = _clamp8(base[1] + mod)
                    out[di + 2] = _clamp8(base[2] + mod)
    return out
