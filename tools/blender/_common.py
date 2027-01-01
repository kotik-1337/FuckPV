"""Deterministic helpers shared by headless Blender tools (T-002-nemotron-new-levels).

No scene-unit or platform-dependent behaviour: fixed axis permutation, fixed float
formatting, fixed PNG encoder (8-bit RGBA, filter 0, zlib level 9).
"""
from __future__ import annotations

import hashlib
import json
import re
import struct
import zlib
from pathlib import Path

# Blender (Z-up, -Y forward, 1 unit = 1 m) -> mtlvl (Y-up, -Z forward, 1 unit = 1 m).
# R_y(180 deg) @ R_x(-90 deg): (x, y, z) -> (-x, z, y); det = +1, so triangle
# winding and normal direction are preserved without any face flip.
AXIS_MATRIX = ((-1.0, 0.0, 0.0), (0.0, 0.0, 1.0), (0.0, 1.0, 0.0))
AXIS_RULE = (
    "(x, y, z)_blender -> (-x, z, y)_canonical; "
    "M = R_y(180) @ R_x(-90), det=+1, right-handed, winding preserved"
)
MAX_VERTS_PER_MESH = 60000
TRI_BUDGET = 150000
DC_BUDGET = 250
POT_RANGE = (64, 1024)
_ID_BAD = re.compile(r"[^a-z0-9_.-]+")


def to_canonical(point, scale: float = 1.0):
    """Convert a 3D Blender coordinate/vector to canonical mtlvl meters."""
    return (
        -float(point[0]) * scale,
        float(point[2]) * scale,
        float(point[1]) * scale,
    )


def to_canonical_dir(vector):
    """Rotation-only part of to_canonical (normals are not scaled)."""
    v = (-float(vector[0]), float(vector[2]), float(vector[1]))
    length = (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) ** 0.5
    if length < 1e-12 or not (length == length):
        return (0.0, 1.0, 0.0)
    return (v[0] / length, v[1] / length, v[2] / length)


def f6(value: float) -> str:
    """Stable 6-decimal text representation; never emits -0.000000."""
    v = round(float(value), 6)
    if v == 0.0:
        v = 0.0
    return f"{v:.6f}"


def num(value: float) -> float:
    """Stable JSON number (6 decimals, no negative zero)."""
    v = round(float(value), 6)
    return 0.0 if v == 0.0 else v


def slug(text: str, default: str = "asset", max_len: int = 64) -> str:
    """Convert arbitrary name to an ASCII lowercase level-schema-compatible id."""
    s = _ID_BAD.sub("_", str(text).strip().lower()).strip("._-")
    if not s:
        s = default
    return s[:max_len].rstrip("._-") or default


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with Path(path).open("rb") as fh:
        for block in iter(lambda: fh.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def is_png(data: bytes) -> bool:
    return data.startswith(b"\x89PNG\r\n\x1a\n")


def png_rgba(width: int, height: int, rgba: bytes) -> bytes:
    """Encode top-down RGBA8 bytes as a minimal deterministic PNG."""
    if width <= 0 or height <= 0:
        raise ValueError("PNG dimensions must be positive")
    if len(rgba) != width * height * 4:
        raise ValueError("RGBA buffer size mismatch")
    stride = width * 4
    raw = bytearray()
    for y in range(height):
        raw.append(0)  # filter type 0 (None)
        raw.extend(rgba[y * stride : (y + 1) * stride])

    def chunk(tag: bytes, payload: bytes) -> bytes:
        return (
            struct.pack(">I", len(payload))
            + tag
            + payload
            + struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF)
        )

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
        + chunk(b"IEND", b"")
    )


def aabb(points):
    """Return (min, max, center, half_extents) rounded to 6 decimals."""
    if not points:
        return None
    lo = [min(p[i] for p in points) for i in range(3)]
    hi = [max(p[i] for p in points) for i in range(3)]
    center = [(lo[i] + hi[i]) * 0.5 for i in range(3)]
    half = [(hi[i] - lo[i]) * 0.5 for i in range(3)]
    return (
        [num(v) for v in lo],
        [num(v) for v in hi],
        [num(v) for v in center],
        [num(v) for v in half],
    )


def write_json(path: Path, obj: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        json.dumps(obj, indent=2, sort_keys=True, ensure_ascii=False) + "\n",
        encoding="utf-8",
        newline="\n",
    )


def write_text(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8", newline="\n")
