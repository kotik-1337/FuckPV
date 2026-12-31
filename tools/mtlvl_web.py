#!/usr/bin/env python3
"""mtlvl_web.py — T-230: deterministic web-compatible .mtlvl variant converter.

Converts a canonical .mtlvl v1 into a WebGL1-friendly level without touching
geometry, materials, probes or headers semantics:

  * compressed desktop textures (DXT1/DXT5) are converted to web formats
    (RGBA8 / RGB565 / ETC1); RGBA8, RGB565, R8 and ETC1 sources are handled
    per profile (see WEB_FORMATS below);
  * lightmaps can be kept or converted to RGB565 / RGBA4444 (WebGL1 core);
  * TEXI/TEXD and LMPI/LMPD are rebuilt with 16-byte aligned blocks and all
    header/body hashes (content_hash, header_hash, file_hash) are recomputed;
    source_hash, uuid, bounds, level_id and every other section are preserved.

Profiles (fallback chain, see docs/handoff/web_textures_levels.md):
  safe    (default) — RGBA8 textures + RGB565 lightmaps: no GL extensions,
                      works on every WebGL1 context (Chrome/Edge, any GPU);
  compact           — RGB565 textures + RGBA4444 lightmaps: no extensions,
                      ~2x smaller than safe;
  etc1              — ETC1 textures + RGBA4444 lightmaps: smallest, requires
                      WEBGL_compressed_texture_etc1 (alpha textures stay RGBA8).

Python stdlib only; deterministic (two runs on the same input give identical
bytes).  Loader/validator contract: research/05_graphics_levels/
binary_format_mtlvl.md (v1, LE); TEXI formats 0..7, LMPI formats 0..2.
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import mtlvl_hash  # noqa: E402
from mtgen.etc1 import encode_etc1, decode_etc1, etc1_block_bytes  # noqa: E402

xxh64 = mtlvl_hash.xxh64

MAGIC = b"MTLVL\x00\x00\x00"
HEADER_SIZE = 128
SECTION_ENTRY_SIZE = 32
BUILD_TOOL_VERSION = 0  # preserved from input header

TEX_FORMAT_NAMES = {
    0: "rgba8",
    1: "rgb565",
    2: "dxt1",
    3: "dxt5",
    4: "etc1",
    5: "etc1_alpha",
    6: "astc4x4",
    7: "r8",
}
LM_FORMAT_NAMES = {0: "rgb565", 1: "dxt1", 2: "rgba4444"}

# WebGL1 compatibility classification (no S3TC assumption):
#   core      — guaranteed in core WebGL1 (texImage2D);
#   extension — available only with a WebGL extension;
#   desktop   — S3TC/ASTC/unsupported in WebGL1.
TEX_WEB_CLASS = {
    0: ("core", None),
    1: ("core", None),
    2: ("desktop", "WEBGL_compressed_texture_s3tc"),
    3: ("desktop", "WEBGL_compressed_texture_s3tc"),
    4: ("extension", "WEBGL_compressed_texture_etc1"),
    5: ("desktop", None),
    6: ("desktop", "WEBGL_compressed_texture_astc"),
    7: ("core", None),
}
LM_WEB_CLASS = {
    0: ("core", None),
    1: ("desktop", "WEBGL_compressed_texture_s3tc"),
    2: ("core", None),
}

PROFILES = {
    "safe": ("rgba8", "keep"),
    "compact": ("rgb565", "rgba4444"),
    "etc1": ("etc1", "rgba4444"),
}


class ConvertError(ValueError):
    """Format/conversion error (exit code 1)."""


def align16(x: int) -> int:
    return (x + 15) & ~15


# ------------------------------------------------------------ pixel formats


def _clamp8(v: int) -> int:
    return 0 if v < 0 else (255 if v > 255 else v)


def pack_rgb565(r: int, g: int, b: int) -> int:
    r5 = (r * 31 + 127) // 255
    g6 = (g * 63 + 127) // 255
    b5 = (b * 31 + 127) // 255
    return (r5 << 11) | (g6 << 5) | b5


def unpack_rgb565(v: int):
    r5 = (v >> 11) & 0x1F
    g6 = (v >> 5) & 0x3F
    b5 = v & 0x1F
    return ((r5 << 3) | (r5 >> 2), (g6 << 2) | (g6 >> 4), (b5 << 3) | (b5 >> 2))


def pack_rgba4444(r: int, g: int, b: int, a: int = 255) -> int:
    r4 = r >> 4
    g4 = g >> 4
    b4 = b >> 4
    a4 = a >> 4
    return (r4 << 12) | (g4 << 8) | (b4 << 4) | a4


def unpack_rgba4444(v: int):
    r4 = (v >> 12) & 0xF
    g4 = (v >> 8) & 0xF
    b4 = (v >> 4) & 0xF
    a4 = v & 0xF
    return (r4 * 17, g4 * 17, b4 * 17, a4 * 17)


def decode_rgb565(data: bytes, w: int, h: int) -> bytearray:
    out = bytearray(w * h * 3)
    n = w * h
    if len(data) < n * 2:
        raise ConvertError("truncated RGB565 data")
    o = 0
    for i in range(n):
        v = data[2 * i] | (data[2 * i + 1] << 8)
        r, g, b = unpack_rgb565(v)
        out[o] = r
        out[o + 1] = g
        out[o + 2] = b
        o += 3
    return out


def encode_rgb565(rgb: bytearray, w: int, h: int) -> bytes:
    n = w * h
    out = bytearray(n * 2)
    for i in range(n):
        j = i * 3
        v = pack_rgb565(rgb[j], rgb[j + 1], rgb[j + 2])
        out[2 * i] = v & 0xFF
        out[2 * i + 1] = v >> 8
    return bytes(out)


def decode_rgba4444(data: bytes, w: int, h: int) -> bytearray:
    out = bytearray(w * h * 4)
    n = w * h
    if len(data) < n * 2:
        raise ConvertError("truncated RGBA4444 data")
    for i in range(n):
        v = data[2 * i] | (data[2 * i + 1] << 8)
        r, g, b, a = unpack_rgba4444(v)
        j = i * 4
        out[j] = r
        out[j + 1] = g
        out[j + 2] = b
        out[j + 3] = a
    return out


def encode_rgba4444(rgb_or_rgba: bytearray, w: int, h: int, channels: int) -> bytes:
    n = w * h
    out = bytearray(n * 2)
    for i in range(n):
        if channels == 4:
            j = i * 4
            r, g, b, a = rgb_or_rgba[j], rgb_or_rgba[j + 1], rgb_or_rgba[j + 2], rgb_or_rgba[j + 3]
        else:
            j = i * 3
            r, g, b = rgb_or_rgba[j], rgb_or_rgba[j + 1], rgb_or_rgba[j + 2]
            a = 255
        v = pack_rgba4444(r, g, b, a)
        out[2 * i] = v & 0xFF
        out[2 * i + 1] = v >> 8
    return bytes(out)


def decode_r8(data: bytes, w: int, h: int):
    """Return RGB bytes replicated from R8 (LUMINANCE semantics)."""
    out = bytearray(w * h * 3)
    for i in range(w * h):
        v = data[i]
        j = i * 3
        out[j] = v
        out[j + 1] = v
        out[j + 2] = v
    return out


# ------------------------------------------------------------- DXT decoders


def decode_dxt1(data: bytes, w: int, h: int) -> bytearray:
    """Decode BC1/DXT1 (4-colour opaque) to RGB8.

    Uses the same block/palette math as tools/mtgen/texcore.decode_dxt1, but
    inlined for web-level conversion speed.  Edge blocks clamp to valid pixels.
    """
    bw = max(1, w // 4) if w >= 4 else 1
    bh = max(1, h // 4) if h >= 4 else 1
    out = bytearray(w * h * 3)
    off = 0
    for by in range(bh):
        for bx in range(bw):
            if off + 8 > len(data):
                raise ConvertError("truncated DXT1 block data")
            c0 = data[off] | (data[off + 1] << 8)
            c1 = data[off + 2] | (data[off + 3] << 8)
            idx = data[off + 4] | (data[off + 5] << 8) | (data[off + 6] << 16) | (data[off + 7] << 24)
            off += 8
            r0, g0, b0 = unpack_rgb565(c0)
            r1, g1, b1 = unpack_rgb565(c1)
            if c0 > c1:
                r2 = (2 * r0 + r1 + 1) // 3
                g2 = (2 * g0 + g1 + 1) // 3
                b2 = (2 * b0 + b1 + 1) // 3
                r3 = (r0 + 2 * r1 + 1) // 3
                g3 = (g0 + 2 * g1 + 1) // 3
                b3 = (b0 + 2 * b1 + 1) // 3
                pal = ((r0, g0, b0), (r1, g1, b1), (r2, g2, b2), (r3, g3, b3))
            else:
                r2 = (r0 + r1) // 2
                g2 = (g0 + g1) // 2
                b2 = (b0 + b1) // 2
                pal = ((r0, g0, b0), (r1, g1, b1), (r2, g2, b2), (0, 0, 0))
            for ly in range(4):
                sy = by * 4 + ly
                if sy >= h:
                    continue
                row = sy * w
                for lx in range(4):
                    sx = bx * 4 + lx
                    if sx >= w:
                        continue
                    k = (idx >> (2 * (4 * ly + lx))) & 3
                    cr, cg, cb = pal[k]
                    o = (row + sx) * 3
                    out[o] = cr
                    out[o + 1] = cg
                    out[o + 2] = cb
    return out


def decode_dxt5(data: bytes, w: int, h: int) -> bytearray:
    """Decode BC3/DXT5 (alpha block + 4-colour BC1 colour block) to RGBA8."""
    bw = max(1, w // 4) if w >= 4 else 1
    bh = max(1, h // 4) if h >= 4 else 1
    out = bytearray(w * h * 4)
    off = 0
    for by in range(bh):
        for bx in range(bw):
            if off + 16 > len(data):
                raise ConvertError("truncated DXT5 block data")
            a0 = data[off]
            a1 = data[off + 1]
            bits = int.from_bytes(data[off + 2:off + 8], "little")
            off += 8
            if a0 > a1:
                alpha = [a0, a1]
                for i in range(2, 8):
                    alpha.append(((8 - i) * a0 + (i - 1) * a1) // 7)
            else:
                alpha = [a0, a1]
                for i in range(2, 6):
                    alpha.append(((6 - i) * a0 + (i - 1) * a1) // 5)
                alpha.append(0)
                alpha.append(255)
            c0 = data[off] | (data[off + 1] << 8)
            c1 = data[off + 2] | (data[off + 3] << 8)
            idx = data[off + 4] | (data[off + 5] << 8) | (data[off + 6] << 16) | (data[off + 7] << 24)
            off += 8
            r0, g0, b0 = unpack_rgb565(c0)
            r1, g1, b1 = unpack_rgb565(c1)
            if c0 > c1:
                r2 = (2 * r0 + r1 + 1) // 3
                g2 = (2 * g0 + g1 + 1) // 3
                b2 = (2 * b0 + b1 + 1) // 3
                r3 = (r0 + 2 * r1 + 1) // 3
                g3 = (g0 + 2 * g1 + 1) // 3
                b3 = (b0 + 2 * b1 + 1) // 3
                pal = ((r0, g0, b0), (r1, g1, b1), (r2, g2, b2), (r3, g3, b3))
            else:
                r2 = (r0 + r1) // 2
                g2 = (g0 + g1) // 2
                b2 = (b0 + b1) // 2
                pal = ((r0, g0, b0), (r1, g1, b1), (r2, g2, b2), (0, 0, 0))
            for ly in range(4):
                sy = by * 4 + ly
                if sy >= h:
                    continue
                for lx in range(4):
                    sx = bx * 4 + lx
                    if sx >= w:
                        continue
                    bi = 4 * ly + lx
                    ai = (bits >> (3 * bi)) & 7
                    k = (idx >> (2 * bi)) & 3
                    cr, cg, cb = pal[k]
                    o = (sy * w + sx) * 4
                    out[o] = cr
                    out[o + 1] = cg
                    out[o + 2] = cb
                    out[o + 3] = alpha[ai]
    return out


# ------------------------------------------------------------ size helpers


def tex_mip_bytes(w: int, h: int, mips: int, fmt: int) -> int:
    total = 0
    for m in range(mips):
        ww = max(1, w >> m) if m < 31 else 1
        hh = max(1, h >> m) if m < 31 else 1
        if fmt == 2 or fmt == 4:  # DXT1 / ETC1
            total += max(1, ww // 4) * max(1, hh // 4) * 8
        elif fmt == 3 or fmt == 5 or fmt == 6:  # DXT5 / ETC1+alpha / ASTC4x4
            total += max(1, ww // 4) * max(1, hh // 4) * 16
        elif fmt == 0:
            total += ww * hh * 4
        elif fmt == 1:
            total += ww * hh * 2
        elif fmt == 7:
            total += ww * hh
        else:
            raise ConvertError(f"unsupported texture format {fmt}")
    return total


def _decode_mip(data: bytes, w: int, h: int, fmt: int):
    """Decode one mip level to (pixels, channels). channels 3=RGB, 4=RGBA."""
    if fmt == 0:
        return bytearray(data[:w * h * 4]), 4
    if fmt == 1:
        return decode_rgb565(data, w, h), 3
    if fmt == 2:
        return decode_dxt1(data, w, h), 3
    if fmt == 3:
        return decode_dxt5(data, w, h), 4
    if fmt == 4:
        return decode_etc1(data, w, h), 3
    if fmt == 7:
        return decode_r8(data, w, h), 3
    raise ConvertError(f"unsupported source texture format {fmt}")


def _encode_mip(rgb_or_rgba: bytearray, channels: int, w: int, h: int, fmt: int) -> bytes:
    if fmt == 0:
        if channels == 4:
            return bytes(rgb_or_rgba[:w * h * 4])
        out = bytearray(w * h * 4)
        for i in range(w * h):
            j3 = i * 3
            j4 = i * 4
            out[j4] = rgb_or_rgba[j3]
            out[j4 + 1] = rgb_or_rgba[j3 + 1]
            out[j4 + 2] = rgb_or_rgba[j3 + 2]
            out[j4 + 3] = 255
        return bytes(out)
    if fmt == 1:
        return encode_rgb565(rgb_or_rgba, w, h)
    if fmt == 4:
        if channels == 4:
            # ETC1 has no alpha: drop alpha only when every texel is opaque
            # (callers keep RGBA8 for alpha-bearing DXT5 sources).
            for i in range(w * h):
                if rgb_or_rgba[i * 4 + 3] != 255:
                    raise ConvertError("ETC1 cannot encode alpha content")
        return encode_etc1(w, h, rgb_or_rgba, channels)
    if fmt == 7:
        out = bytearray(w * h)
        for i in range(w * h):
            if channels == 4:
                j = i * 4
                r, g, b = rgb_or_rgba[j], rgb_or_rgba[j + 1], rgb_or_rgba[j + 2]
            else:
                j = i * 3
                r, g, b = rgb_or_rgba[j], rgb_or_rgba[j + 1], rgb_or_rgba[j + 2]
            out[i] = (r * 77 + g * 150 + b * 29 + 128) >> 8
        return bytes(out)
    raise ConvertError(f"unsupported target texture format {fmt}")


def _texture_target_format(src_fmt: int, texture_mode: str) -> int:
    if src_fmt in (5, 6):
        raise ConvertError(
            f"texture format {TEX_FORMAT_NAMES.get(src_fmt, src_fmt)} is not "
            "supported for web conversion")
    if src_fmt in (0, 7):
        return src_fmt
    if texture_mode == "rgba8":
        if src_fmt in (2, 4):
            return 0
        if src_fmt == 3:
            return 0
        return src_fmt  # RGB565 stays RGB565 (WebGL1 core)
    if texture_mode == "rgb565":
        if src_fmt in (2, 4):
            return 1
        if src_fmt == 3:
            return 0  # alpha texture stays RGBA8
        return src_fmt
    if texture_mode == "etc1":
        if src_fmt in (2, 4, 1):
            return 4
        if src_fmt == 3:
            return 0  # alpha texture stays RGBA8
        return src_fmt
    raise ConvertError(f"unknown texture mode {texture_mode!r}")


def _convert_textures(texi: bytes, texd: bytes, texture_mode: str, report: dict):
    count = len(texi) // 40
    if len(texi) % 40 != 0:
        raise ConvertError("TEXI size is not a multiple of 40")
    out_texi = bytearray(texi)
    out_texd = bytearray()
    fmt_counts_in = {}
    fmt_counts_out = {}
    for i in range(count):
        base = i * 40
        tex_id, fmt, w, h, mips, flags = struct.unpack_from("<IIIIII", texi, base)
        doff, dsz, reserved = struct.unpack_from("<QII", texi, base + 24)
        if fmt not in TEX_FORMAT_NAMES:
            raise ConvertError(f"texture {i}: unknown format {fmt}")
        if doff + dsz > len(texd):
            raise ConvertError(f"texture {i}: data outside TEXD")
        if w == 0 or h == 0 or mips < 1 or mips > 32:
            raise ConvertError(f"texture {i}: invalid dimensions/mips")
        expect = tex_mip_bytes(w, h, mips, fmt)
        if expect != dsz:
            raise ConvertError(f"texture {i}: data_size {dsz} != mip sum {expect}")
        src = texd[doff:doff + dsz]
        target = _texture_target_format(fmt, texture_mode)
        fmt_counts_in[fmt] = fmt_counts_in.get(fmt, 0) + 1
        fmt_counts_out[target] = fmt_counts_out.get(target, 0) + 1
        if target == fmt:
            payload = bytes(src)
        else:
            payload_buf = bytearray()
            src_off = 0
            for m in range(mips):
                ww = max(1, w >> m) if m < 31 else 1
                hh = max(1, h >> m) if m < 31 else 1
                msz = _single_mip_bytes(ww, hh, fmt)
                mdata = src[src_off:src_off + msz]
                if len(mdata) != msz:
                    raise ConvertError(f"texture {i}: mip {m} truncated")
                src_off += msz
                pixels, channels = _decode_mip(mdata, ww, hh, fmt)
                payload_buf += _encode_mip(pixels, channels, ww, hh, target)
            payload = bytes(payload_buf)
            if len(payload) != tex_mip_bytes(w, h, mips, target):
                raise ConvertError(f"texture {i}: converted size mismatch")
        if len(out_texd) % 16:
            out_texd += b"\x00" * (align16(len(out_texd)) - len(out_texd))
        new_off = len(out_texd)
        out_texd += payload
        struct.pack_into("<I", out_texi, base + 4, target)
        struct.pack_into("<Q", out_texi, base + 24, new_off)
        struct.pack_into("<I", out_texi, base + 32, len(payload))
        struct.pack_into("<I", out_texi, base + 36, reserved)
    report["textures_in"] = {TEX_FORMAT_NAMES[k]: v for k, v in sorted(fmt_counts_in.items())}
    report["textures_out"] = {TEX_FORMAT_NAMES[k]: v for k, v in sorted(fmt_counts_out.items())}
    return bytes(out_texi), bytes(out_texd)


def _single_mip_bytes(w: int, h: int, fmt: int) -> int:
    return tex_mip_bytes(w, h, 1, fmt)


def _convert_lightmaps(lmpi: bytes, lmpd: bytes, lightmap_mode: str, report: dict):
    count = len(lmpi) // 32
    if len(lmpi) % 32 != 0:
        raise ConvertError("LMPI size is not a multiple of 32")
    out_lmpi = bytearray(lmpi)
    out_lmpd = bytearray()
    fmt_in = {}
    fmt_out = {}
    for i in range(count):
        base = i * 32
        page_id, w, h, fmt = struct.unpack_from("<IIII", lmpi, base)
        doff, dsz, overbright = struct.unpack_from("<QII", lmpi, base + 16)
        if fmt not in LM_FORMAT_NAMES:
            raise ConvertError(f"lightmap {i}: unknown format {fmt}")
        if doff + dsz > len(lmpd):
            raise ConvertError(f"lightmap {i}: data outside LMPD")
        src = lmpd[doff:doff + dsz]
        if fmt == 1:
            expect = max(1, w // 4) * max(1, h // 4) * 8
        else:
            expect = w * h * 2
        if expect != dsz:
            raise ConvertError(f"lightmap {i}: data_size {dsz} != expected {expect}")
        if lightmap_mode == "keep":
            target = fmt
        elif lightmap_mode == "rgb565":
            target = 0
        elif lightmap_mode == "rgba4444":
            target = 2
        else:
            raise ConvertError(f"unknown lightmap mode {lightmap_mode!r}")
        fmt_in[fmt] = fmt_in.get(fmt, 0) + 1
        fmt_out[target] = fmt_out.get(target, 0) + 1
        if target == fmt:
            payload = bytes(src)
        else:
            if fmt == 0:
                rgb = decode_rgb565(src, w, h)
                channels = 3
            elif fmt == 1:
                rgb = decode_dxt1(src, w, h)
                channels = 3
            else:
                rgba = decode_rgba4444(src, w, h)
                channels = 4
                rgb = rgba
            if target == 0:
                payload = encode_rgb565(rgb, w, h)
            else:
                payload = encode_rgba4444(rgb, w, h, channels)
        if len(out_lmpd) % 16:
            out_lmpd += b"\x00" * (align16(len(out_lmpd)) - len(out_lmpd))
        new_off = len(out_lmpd)
        out_lmpd += payload
        struct.pack_into("<I", out_lmpi, base + 12, target)
        struct.pack_into("<Q", out_lmpi, base + 16, new_off)
        struct.pack_into("<I", out_lmpi, base + 24, len(payload))
    report["lightmaps_in"] = {LM_FORMAT_NAMES[k]: v for k, v in sorted(fmt_in.items())}
    report["lightmaps_out"] = {LM_FORMAT_NAMES[k]: v for k, v in sorted(fmt_out.items())}
    return bytes(out_lmpi), bytes(out_lmpd)


# ------------------------------------------------------------- container IO


def parse_sections(data: bytes):
    if len(data) < HEADER_SIZE + 8:
        raise ConvertError("file too small")
    if data[0:8] != MAGIC:
        raise ConvertError("bad magic")
    version, header_size, flags, section_count, file_size = struct.unpack_from("<IIIII", data, 8)
    content_hash, source_hash = struct.unpack_from("<QQ", data, 32)
    build_tool_version, build_flags = struct.unpack_from("<II", data, 48)
    if version != 1 or header_size != HEADER_SIZE:
        raise ConvertError(f"unsupported version/header_size ({version}/{header_size})")
    if file_size != len(data):
        raise ConvertError(f"file_size {file_size} != actual {len(data)}")
    if not (1 <= section_count <= 32):
        raise ConvertError(f"section_count {section_count} out of range")
    table_off = struct.unpack_from("<I", data, 100)[0]
    if table_off != HEADER_SIZE:
        raise ConvertError("section_table_offset != 128")
    header_hash = struct.unpack_from("<Q", data, 120)[0]
    trailer = struct.unpack_from("<Q", data, len(data) - 8)[0]
    if header_hash != xxh64(data[:120], 0):
        raise ConvertError("header_hash mismatch")
    if trailer != xxh64(data[:len(data) - 8], 0):
        raise ConvertError("file_hash mismatch")
    data_start = align16(HEADER_SIZE + SECTION_ENTRY_SIZE * section_count)
    if content_hash != xxh64(data[data_start:len(data) - 8], 0):
        raise ConvertError("content_hash mismatch")
    sections = []
    for i in range(section_count):
        e = HEADER_SIZE + SECTION_ENTRY_SIZE * i
        tag = data[e:e + 4].decode("ascii", errors="replace")
        index = struct.unpack_from("<I", data, e + 4)[0]
        off, size = struct.unpack_from("<QQ", data, e + 8)
        cnt, esz = struct.unpack_from("<II", data, e + 24)
        if off > len(data) or size > len(data) - off:
            raise ConvertError(f"section {tag} out of bounds")
        sections.append({
            "tag": tag,
            "index": index,
            "offset": off,
            "size": size,
            "count": cnt,
            "elem_size": esz,
            "payload": data[off:off + size],
        })
    header = {
        "version": version,
        "header_size": header_size,
        "flags": flags,
        "section_count": section_count,
        "content_hash": content_hash,
        "source_hash": source_hash,
        "build_tool_version": build_tool_version,
        "build_flags": build_flags,
        "hdr_rest": data[56:120],
        "uuid": data[104:120],
    }
    return header, sections


def assemble_mtlvl(header: dict, sections: list) -> bytes:
    ordered = sections
    nsec = len(ordered)
    if nsec > 32:
        raise ConvertError("section_count > 32")
    data_start = align16(HEADER_SIZE + SECTION_ENTRY_SIZE * nsec)
    offsets = []
    body = bytearray()
    cursor = data_start
    for i, sec in enumerate(ordered):
        offsets.append(cursor)
        body += sec["payload"]
        cursor += len(sec["payload"])
        if i != nsec - 1:
            pad = align16(cursor) - cursor
            body += b"\x00" * pad
            cursor += pad
    file_size = data_start + len(body) + 8
    content_hash = xxh64(bytes(body), 0)
    table = bytearray(SECTION_ENTRY_SIZE * nsec)
    for i, sec in enumerate(ordered):
        off = SECTION_ENTRY_SIZE * i
        table[off:off + 4] = sec["tag"].encode("ascii")
        struct.pack_into("<I", table, off + 4, sec.get("index", 0))
        struct.pack_into("<Q", table, off + 8, offsets[i])
        struct.pack_into("<Q", table, off + 16, len(sec["payload"]))
        struct.pack_into("<I", table, off + 24, sec["count"])
        struct.pack_into("<I", table, off + 28, sec["elem_size"])
    hdr = bytearray(HEADER_SIZE)
    hdr[0:8] = MAGIC
    struct.pack_into("<I", hdr, 8, header["version"])
    struct.pack_into("<I", hdr, 12, header["header_size"])
    struct.pack_into("<I", hdr, 16, header["flags"])
    struct.pack_into("<I", hdr, 20, nsec)
    struct.pack_into("<Q", hdr, 24, file_size)
    struct.pack_into("<Q", hdr, 32, content_hash)
    struct.pack_into("<Q", hdr, 40, header["source_hash"])
    struct.pack_into("<I", hdr, 48, header["build_tool_version"])
    struct.pack_into("<I", hdr, 52, header["build_flags"])
    hdr[56:120] = header["hdr_rest"]
    struct.pack_into("<Q", hdr, 120, xxh64(bytes(hdr[:120]), 0))
    full = bytearray()
    full += hdr
    full += table
    full += b"\x00" * (data_start - len(full))
    full += body
    full += struct.pack("<Q", xxh64(bytes(full), 0))
    if len(full) != file_size:
        raise ConvertError("internal: assembled size mismatch")
    return bytes(full)


def inspect_level(data: bytes) -> dict:
    """Parse header + TEXI/LMPI formats and web-compatibility classification."""
    header, sections = parse_sections(data)
    sec = {s["tag"]: s for s in sections}
    tex_formats = {}
    lm_formats = {}
    if "TEXI" in sec:
        p = sec["TEXI"]["payload"]
        if len(p) % 40 != 0:
            raise ConvertError("TEXI size is not a multiple of 40")
        for i in range(len(p) // 40):
            fmt = struct.unpack_from("<I", p, i * 40 + 4)[0]
            name = TEX_FORMAT_NAMES.get(fmt, f"unknown_{fmt}")
            tex_formats[name] = tex_formats.get(name, 0) + 1
    if "LMPI" in sec:
        p = sec["LMPI"]["payload"]
        if len(p) % 32 != 0:
            raise ConvertError("LMPI size is not a multiple of 32")
        for i in range(len(p) // 32):
            fmt = struct.unpack_from("<I", p, i * 32 + 12)[0]
            name = LM_FORMAT_NAMES.get(fmt, f"unknown_{fmt}")
            lm_formats[name] = lm_formats.get(name, 0) + 1
    requires = set()
    desktop_only = []
    for name, count in tex_formats.items():
        fmt_id = _tex_id_by_name(name)
        cls, ext = TEX_WEB_CLASS.get(fmt_id, ("desktop", None))
        if cls == "desktop":
            desktop_only.append(f"texture:{name}")
        elif ext:
            requires.add(ext)
    for name, count in lm_formats.items():
        fmt_id = _lm_id_by_name(name)
        cls, ext = LM_WEB_CLASS.get(fmt_id, ("desktop", None))
        if cls == "desktop":
            desktop_only.append(f"lightmap:{name}")
        elif ext:
            requires.add(ext)
    return {
        "format_version": header["version"],
        "source_hash": f"0x{header['source_hash']:016x}",
        "content_hash": f"0x{struct.unpack_from('<Q', data, 32)[0]:016x}",
        "file_size": len(data),
        "texture_count": sum(tex_formats.values()),
        "texture_formats": dict(sorted(tex_formats.items())),
        "lightmap_count": sum(lm_formats.values()),
        "lightmap_formats": dict(sorted(lm_formats.items())),
        "desktop_only_formats": sorted(set(desktop_only)),
        "requires_extensions": sorted(requires),
        "web_ok": len(desktop_only) == 0,
        "core_webgl1": len(desktop_only) == 0 and len(requires) == 0,
    }


def _tex_id_by_name(name: str):
    for k, v in TEX_FORMAT_NAMES.items():
        if v == name:
            return k
    return -1


def _lm_id_by_name(name: str):
    for k, v in LM_FORMAT_NAMES.items():
        if v == name:
            return k
    return -1


# ------------------------------------------------------------ public API


def convert_bytes(data: bytes, profile: str = "safe",
                  textures: str | None = None, lightmaps: str | None = None) -> tuple[bytes, dict]:
    if profile not in PROFILES:
        raise ConvertError(f"unknown profile {profile!r} (expected safe|compact|etc1)")
    default_tex, default_lm = PROFILES[profile]
    tex_mode = textures or default_tex
    lm_mode = lightmaps or default_lm
    if tex_mode not in ("rgba8", "rgb565", "etc1", "keep"):
        raise ConvertError(f"unknown texture mode {tex_mode!r}")
    if lm_mode not in ("keep", "rgb565", "rgba4444"):
        raise ConvertError(f"unknown lightmap mode {lm_mode!r}")

    header, sections = parse_sections(data)
    report: dict = {
        "tool": "mtlvl_web",
        "format_version": 1,
        "profile": profile,
        "textures_mode": tex_mode,
        "lightmaps_mode": lm_mode,
        "input_bytes": len(data),
    }
    out_sections = []
    for sec in sections:
        tag = sec["tag"]
        if tag == "TEXI" and tex_mode != "keep":
            # TEXD is converted together with TEXI (handled below).
            continue
        if tag == "TEXD" and tex_mode != "keep":
            continue
        if tag == "LMPI" and lm_mode != "keep":
            continue
        if tag == "LMPD" and lm_mode != "keep":
            continue
        out_sections.append(sec)
    if tex_mode != "keep":
        texi = next((s for s in sections if s["tag"] == "TEXI"), None)
        texd = next((s for s in sections if s["tag"] == "TEXD"), None)
        if texi is not None:
            if texd is None:
                raise ConvertError("TEXI present without TEXD")
            new_texi, new_texd = _convert_textures(
                texi["payload"], texd["payload"], tex_mode, report)
            out_sections.append({
                "tag": "TEXI", "index": texi["index"], "count": texi["count"],
                "elem_size": texi["elem_size"], "offset": 0, "size": len(new_texi),
                "payload": new_texi,
            })
            out_sections.append({
                "tag": "TEXD", "index": texd["index"], "count": texd["count"],
                "elem_size": texd["elem_size"], "offset": 0, "size": len(new_texd),
                "payload": new_texd,
            })
    if lm_mode != "keep":
        lmpi = next((s for s in sections if s["tag"] == "LMPI"), None)
        lmpd = next((s for s in sections if s["tag"] == "LMPD"), None)
        if lmpi is not None:
            if lmpd is None:
                raise ConvertError("LMPI present without LMPD")
            new_lmpi, new_lmpd = _convert_lightmaps(
                lmpi["payload"], lmpd["payload"], lm_mode, report)
            out_sections.append({
                "tag": "LMPI", "index": lmpi["index"], "count": lmpi["count"],
                "elem_size": lmpi["elem_size"], "offset": 0, "size": len(new_lmpi),
                "payload": new_lmpi,
            })
            out_sections.append({
                "tag": "LMPD", "index": lmpd["index"], "count": lmpd["count"],
                "elem_size": lmpd["elem_size"], "offset": 0, "size": len(new_lmpd),
                "payload": new_lmpd,
            })
    out = assemble_mtlvl(header, out_sections)
    info = inspect_level(out)
    report["output_bytes"] = len(out)
    report["source_hash"] = info["source_hash"]
    report["content_hash"] = info["content_hash"]
    report["output"] = {
        "texture_formats": info["texture_formats"],
        "lightmap_formats": info["lightmap_formats"],
        "web_ok": info["web_ok"],
        "core_webgl1": info["core_webgl1"],
        "requires_extensions": info["requires_extensions"],
    }
    return out, report


def check_bytes(data: bytes, core_only: bool = False) -> dict:
    info = inspect_level(data)
    info["ok"] = info["core_webgl1"] if core_only else info["web_ok"]
    if core_only and info["web_ok"] and not info["core_webgl1"]:
        info["reason"] = "level requires WebGL extensions: " + ", ".join(
            info["requires_extensions"])
    elif not info["web_ok"]:
        info["reason"] = "desktop-only formats: " + ", ".join(info["desktop_only_formats"])
    else:
        info["reason"] = ""
    return info


def _read_file(path: Path) -> bytes:
    try:
        return path.read_bytes()
    except OSError as exc:
        raise ConvertError(f"cannot read {path}: {exc}") from exc


def _write_file(path: Path, data: bytes, force: bool) -> None:
    if path.exists() and not force:
        raise ConvertError(f"output exists (use --force): {path}")
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".tmp")
    tmp.write_bytes(data)
    tmp.replace(path)


def main(argv=None) -> int:
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            pass
    ap = argparse.ArgumentParser(description="Convert .mtlvl to a WebGL1-friendly variant (T-230)")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_conv = sub.add_parser("convert", help="convert a .mtlvl to a web variant")
    p_conv.add_argument("input", type=Path)
    p_conv.add_argument("-o", "--output", type=Path, required=True)
    p_conv.add_argument("--profile", default="safe", choices=sorted(PROFILES))
    p_conv.add_argument("--textures", default=None, choices=["rgba8", "rgb565", "etc1", "keep"])
    p_conv.add_argument("--lightmaps", default=None, choices=["keep", "rgb565", "rgba4444"])
    p_conv.add_argument("--force", action="store_true")
    p_conv.add_argument("--json", action="store_true")

    p_check = sub.add_parser("check", help="check WebGL1 format compatibility")
    p_check.add_argument("input", type=Path)
    p_check.add_argument("--core-only", action="store_true",
                         help="reject levels that need any WebGL extension (including ETC1)")
    p_check.add_argument("--json", action="store_true")

    p_info = sub.add_parser("info", help="print level texture/lightmap formats")
    p_info.add_argument("input", type=Path)
    p_info.add_argument("--json", action="store_true")

    args = ap.parse_args(argv)
    try:
        data = _read_file(args.input)
        if args.cmd == "convert":
            out, report = convert_bytes(data, args.profile, args.textures, args.lightmaps)
            if not report["output"]["web_ok"]:
                raise ConvertError("converted level still contains desktop-only formats")
            _write_file(args.output, out, args.force)
            if args.json:
                print(json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True))
            else:
                print(f"mtlvl_web: OK {args.input.name} -> {args.output.name} "
                      f"profile={report['profile']} {report['input_bytes']} -> "
                      f"{report['output_bytes']} bytes source_hash={report['source_hash']} "
                      f"formats={report['output']['texture_formats']}/"
                      f"{report['output']['lightmap_formats']}")
            return 0
        if args.cmd == "check":
            info = check_bytes(data, args.core_only)
            if args.json:
                print(json.dumps(info, ensure_ascii=False, indent=2, sort_keys=True))
            else:
                print(f"mtlvl_web check: {'OK' if info['ok'] else 'FAILED'} "
                      f"textures={info['texture_formats']} lightmaps={info['lightmap_formats']} "
                      f"requires={info['requires_extensions']} {info['reason']}".rstrip())
            return 0 if info["ok"] else 1
        if args.cmd == "info":
            info = inspect_level(data)
            if args.json:
                print(json.dumps(info, ensure_ascii=False, indent=2, sort_keys=True))
            else:
                print(f"mtlvl_web info: size={info['file_size']} "
                      f"textures={info['texture_formats']} lightmaps={info['lightmap_formats']} "
                      f"web_ok={info['web_ok']} core_webgl1={info['core_webgl1']}")
            return 0
    except ConvertError as exc:
        print(f"ERROR: mtlvl_web: {exc}", file=sys.stderr)
        return 1
    except (OSError, ValueError, struct.error) as exc:
        print(f"ERROR: mtlvl_web: {exc}", file=sys.stderr)
        return 1
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
