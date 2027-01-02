#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""asset_import.py - offline external asset import for FuckPV (T-001).

Two deterministic, stdlib-only ``mtool`` subcommands:

* ``import-mesh`` - a focused Wavefront OBJ subset (``v``/``vt``/``vn``/``f``
  with positive and negative indices, ``g``/``o``/``usemtl``/``mtllib``,
  fan triangulation of polygons) is split into one or more existing
  ``.mtmesh`` v1 assets.  Parts are keyed by the ``(group, material)`` pair;
  oversized parts are chunked by whole triangles (<= 60000 vertices per
  file).  Serialisation always goes through :func:`mtgen.meshlib.write_mtmesh`
  (the canonical writer) and every produced file is round-trip validated with
  :func:`mtlvl_build._parse_mtmesh`.
* ``pack-texture`` - a self-contained PNG decoder (non-interlaced 8-bit
  colour types 0/2/3/4/6, scanline filters 0-4) is resized to a power-of-two
  size in ``64..1024`` with a deterministic separable area/box filter, then
  encoded through :func:`mtgen.texcore.encode_mttex` and validated with
  :func:`mtlvl_build._parse_mttex`.

The on-disk formats and ``include/mt_api`` are frozen; this module only emits
the existing v1 containers.  No third-party packages are used.

Exit codes (asset-import contract):
    0  ok
    1  usage / argument validation
    2  malformed or unsupported input data (OBJ/PNG content)
    3  file / IO error (missing input, output exists, write failure)
    4  internal / unexpected error
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import re
import struct
import sys
import zlib
from pathlib import Path

# Allow ``python tools/asset_import.py ...`` direct execution: the tools
# directory is the import root for ``mtlvl_build`` / ``mtgen`` / ...
_TOOLS_DIR = Path(__file__).resolve().parent
if str(_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(_TOOLS_DIR))

from mtgen.meshlib import MeshBuilder, write_mtmesh, vcross, vnorm, vsub  # noqa: E402
from mtgen.texcore import (  # noqa: E402
    FORMAT_IDS,
    FORMAT_NAMES,
    TexImage,
    encode_mttex,
)

IMPORTER_VERSION = "1.0.0"

# .mtmesh v1 hard limits (mirror tools/mtlvl_build.py::_parse_mtmesh).
MESH_MAX_VERTS = 60000
# Every imported triangle gets three fresh (non-deduplicated) face-corner
# vertices, so 20000 triangles == 60000 vertices exactly.
TRIS_PER_CHUNK = MESH_MAX_VERTS // 3

# .mttex v1 allowed POT dimensions.
POT_SIZES = (64, 128, 256, 512, 1024)

# Canonical project frame: Y-up, -Z forward, metres, right-handed.
# Blender source frame (as fixed by the task/ADR): Z-up, -Y forward.
# The orientation-preserving (det = +1) basis conversion is a 180 degree
# rotation about the (0,1,1) axis:
#
#     [x_c]   [-1  0  0] [x_b]
#     [y_c] = [ 0  0  1] [y_b]      x_c = -x_b
#     [z_c]   [ 0  1  0] [z_b]      y_c =  z_b
#                                    z_c =  y_b
#
# The naive (x, z, y) swap is a reflection (det -1) and would reverse face
# winding; the -X sign keeps the transform a proper rotation.
BLENDER_AXIS_MATRIX = ((-1.0, 0.0, 0.0),
                       (0.0, 0.0, 1.0),
                       (0.0, 1.0, 0.0))

_REF_RE = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9_./-]{0,127}$")
_TEX_REF_RE = re.compile(
    r"^tex://[A-Za-z0-9_][A-Za-z0-9_./-]{0,127}\.mttex$")
_NAME_RE = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9_./-]*$")


class AssetImportError(Exception):
    """Expected importer failure with a stable mtool-style error tag/code."""

    def __init__(self, code: int, tag: str, message: str):
        super().__init__(message)
        self.code = int(code)
        self.tag = tag
        self.message = message


def _fail(code: int, tag: str, message: str):
    raise AssetImportError(code, tag, message)


def _mtool_version() -> str:
    try:  # pragma: no cover - trivial best-effort metadata
        import mtool  # type: ignore

        return str(getattr(mtool, "TOOL_VERSION", "unknown"))
    except Exception:  # noqa: BLE001
        return "unknown"


# --------------------------------------------------------------------------- #
# Shared helpers
# --------------------------------------------------------------------------- #

def _read_bytes(path: Path) -> bytes:
    try:
        return path.read_bytes()
    except OSError as exc:
        _fail(3, "MT-E-IO-NOTFOUND", f"cannot read '{path}': {exc}")


def _atomic_write(path: Path, data: bytes, force: bool) -> None:
    if path.exists() and not force:
        _fail(3, "MT-E-IO-EXISTS", f"{path} exists (use --force)")
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        tmp = path.with_name(path.name + ".tmp")
        tmp.write_bytes(data)
        os.replace(tmp, path)
    except OSError as exc:
        _fail(3, "MT-E-IO-WRITE", f"cannot write '{path}': {exc}")


def _check_targets(targets, force: bool) -> None:
    """Pre-flight: no duplicate resolved targets; existing files need force."""
    seen = set()
    for t in targets:
        key = str(t.resolve())
        if key in seen:
            _fail(1, "MT-E-ARG", f"multiple outputs map to the same path: {t}")
        seen.add(key)
        if t.exists() and not force:
            _fail(3, "MT-E-IO-EXISTS", f"{t} exists (use --force)")


def _round6(values):
    return [round(float(v), 6) for v in values]


def _validate_name(name: str) -> str:
    if not isinstance(name, str) or not name:
        _fail(1, "MT-E-ARG", "--name is required (asset-relative id without extension)")
    if "\\" in name or "\x00" in name or ":" in name:
        _fail(1, "MT-E-ARG",
              f"--name '{name}' must be a POSIX relative id (no '\\\\', ':' or NUL)")
    if name.startswith("/"):
        _fail(1, "MT-E-ARG", f"--name '{name}' must be relative, not absolute")
    if not _NAME_RE.match(name):
        _fail(1, "MT-E-ARG",
              f"--name '{name}' may only contain [A-Za-z0-9_./-] and start "
              "with [A-Za-z0-9_]")
    segments = name.split("/")
    if any(seg in ("", ".", "..") for seg in segments):
        _fail(1, "MT-E-ARG",
              f"--name '{name}' has an empty, '.' or '..' path segment")
    if name.lower().endswith(".mtmesh"):
        _fail(1, "MT-E-ARG",
              "--name must not include the .mtmesh extension "
              "(outputs are <name>__<part>.mtmesh)")
    return name


def _slugify(raw) -> str:
    """Map an OBJ group/material name to a safe, non-empty path token."""
    s = str(raw).strip()
    out = []
    for ch in s:
        if ch.isascii() and (ch.isalnum() or ch in "_-"):
            out.append(ch)
        else:
            out.append("_")
    token = "".join(out)
    return token if token else "part"


def _frag_id(prefix: str, name: str, token: str, chunk: int,
             chunk_count: int) -> str:
    raw = f"{prefix}_{name}_{token}"
    if chunk_count > 1:
        raw += f"_c{chunk}"
    out = []
    for ch in raw.lower():
        if ch.isascii() and (ch.isalnum() or ch == "_"):
            out.append(ch)
        else:
            out.append("_")
    fid = "".join(out)
    while "__" in fid:
        fid = fid.replace("__", "_")
    return fid.strip("_") or (prefix + "asset")


# --------------------------------------------------------------------------- #
# Wavefront OBJ subset parser
# --------------------------------------------------------------------------- #

class ObjFace:
    __slots__ = ("group", "material", "corners", "lineno")

    def __init__(self, group, material, corners, lineno):
        self.group = group          # str or None (default group)
        self.material = material    # str or None (default material)
        # corners: list of (position_idx, uv_idx(-1), normal_idx(-1))
        self.corners = corners
        self.lineno = lineno


class ObjData:
    def __init__(self):
        self.positions = []
        self.uvs = []
        self.normals = []
        self.faces = []
        self.material_libraries = []
        # Optional per-vertex luminance from the 6-component OBJ colour
        # extension ``v x y z r g b`` (None when the vertex has no colour).
        self.colors = []


def _obj_index(token: str, count: int, lineno: int, kind: str) -> int:
    try:
        n = int(token)
    except (TypeError, ValueError) as exc:
        _fail(2, "MT-E-FORMAT",
              f"OBJ line {lineno}: invalid {kind} index '{token}'")
        raise  # pragma: no cover - _fail always raises
    if n == 0:
        _fail(2, "MT-E-FORMAT",
              f"OBJ line {lineno}: {kind} indices are 1-based (0 is invalid)")
    idx = n - 1 if n > 0 else count + n
    if idx < 0 or idx >= count:
        _fail(2, "MT-E-FORMAT",
              f"OBJ line {lineno}: {kind} index {n} out of range "
              f"(have {count})")
    return idx


def parse_obj(text: str) -> ObjData:
    """Parse the supported OBJ subset into an :class:`ObjData`."""
    data = ObjData()
    cur_group = None
    cur_material = None

    # Backslash-newline continuation (OBJ allows wrapping long lines).
    logical_lines = []
    continuation = ""
    for raw_line in text.splitlines():
        if raw_line.endswith("\\"):
            continuation += raw_line[:-1]
            continue
        continuation += raw_line
        logical_lines.append(continuation)
        continuation = ""
    if continuation:
        logical_lines.append(continuation)

    for lineno, raw in enumerate(logical_lines, 1):
        line = raw.strip()
        if not line:
            continue
        hash_pos = line.find("#")
        if hash_pos >= 0:
            line = line[:hash_pos].strip()
        if not line:
            continue
        parts = line.split()
        keyword = parts[0]
        try:
            if keyword == "v":
                if len(parts) < 4:
                    _fail(2, "MT-E-FORMAT",
                          f"OBJ line {lineno}: 'v' needs 3 coordinates")
                data.positions.append(
                    (float(parts[1]), float(parts[2]), float(parts[3])))
                # T-016: optional 6-component vertex colour extension
                # (``v x y z r g b``, 0..1) — reduced to luminance and stored
                # as the world-format ``ca`` byte by import-mesh.
                if len(parts) >= 7:
                    r = float(parts[4])
                    g = float(parts[5])
                    b = float(parts[6])
                    for c in (r, g, b):
                        if not math.isfinite(c):
                            _fail(2, "MT-E-FORMAT",
                                  f"OBJ line {lineno}: non-finite vertex colour")
                    luma = 0.2126 * r + 0.7152 * g + 0.0722 * b
                    data.colors.append(max(0.0, min(1.0, luma)))
                else:
                    data.colors.append(None)
            elif keyword == "vt":
                if len(parts) < 2:
                    _fail(2, "MT-E-FORMAT",
                          f"OBJ line {lineno}: 'vt' needs at least u")
                u = float(parts[1])
                v = float(parts[2]) if len(parts) >= 3 else 0.0
                data.uvs.append((u, v))
            elif keyword == "vn":
                if len(parts) < 4:
                    _fail(2, "MT-E-FORMAT",
                          f"OBJ line {lineno}: 'vn' needs 3 components")
                data.normals.append(
                    (float(parts[1]), float(parts[2]), float(parts[3])))
            elif keyword == "f":
                if len(parts) < 4:
                    _fail(2, "MT-E-FORMAT",
                          f"OBJ line {lineno}: face needs at least 3 vertices")
                corners = []
                for corner_token in parts[1:]:
                    bits = corner_token.split("/")
                    vi = _obj_index(bits[0], len(data.positions), lineno, "v")
                    ti = -1
                    ni = -1
                    if len(bits) >= 2 and bits[1] != "":
                        ti = _obj_index(bits[1], len(data.uvs), lineno, "vt")
                    if len(bits) >= 3 and bits[2] != "":
                        ni = _obj_index(bits[2], len(data.normals),
                                        lineno, "vn")
                    corners.append((vi, ti, ni))
                data.faces.append(
                    ObjFace(cur_group, cur_material, corners, lineno))
            elif keyword == "g":
                # OBJ allows several names; the first is the part label.
                cur_group = parts[1] if len(parts) >= 2 else None
            elif keyword == "o":
                # Object name is treated as a group label when no g is used.
                if len(parts) >= 2:
                    cur_group = parts[1]
            elif keyword == "usemtl":
                cur_material = parts[1] if len(parts) >= 2 else None
            elif keyword == "mtllib":
                data.material_libraries.extend(parts[1:])
            # All other keywords (s, usemap, ...) are intentionally ignored.
        except AssetImportError:
            raise
        except (ValueError, IndexError) as exc:
            _fail(2, "MT-E-FORMAT",
                  f"OBJ line {lineno}: malformed {keyword!r} record: {exc}")

    if not data.positions:
        _fail(2, "MT-E-FORMAT", "OBJ contains no vertex positions ('v')")
    if not data.faces:
        _fail(2, "MT-E-FORMAT", "OBJ contains no faces ('f')")
    return data


# --------------------------------------------------------------------------- #
# Axis / scale conversion and part token assignment
# --------------------------------------------------------------------------- #

def _apply_matrix(m, v):
    return (
        m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2],
        m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
        m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2],
    )


def _xform_position(p, scale: float, axes: str):
    v = (p[0] * scale, p[1] * scale, p[2] * scale)
    if axes == "blender":
        return _apply_matrix(BLENDER_AXIS_MATRIX, v)
    return v


def _xform_normal(n, axes: str):
    v = (float(n[0]), float(n[1]), float(n[2]))
    if axes == "blender":
        return _apply_matrix(BLENDER_AXIS_MATRIX, v)
    return v


def assign_part_tokens(keys):
    """Stable, filesystem-safe unique token per sorted ``(group, material)``.

    The common case (one material per group) yields the clean group token
    (e.g. ``body`` -> ``crate__body.mtmesh``); material suffixes and numeric
    fallbacks only disambiguate collisions, including case-only collisions
    on case-insensitive filesystems.
    """
    primaries = []
    for group, material in keys:
        if group:
            base = _slugify(group)
        elif material:
            base = _slugify(material)
        else:
            base = "part"
        primaries.append(base)

    primary_count = {}
    for base in primaries:
        key = base.lower()
        primary_count[key] = primary_count.get(key, 0) + 1

    tokens = []
    used = set()
    for (group, material), base in zip(keys, primaries):
        candidate = base
        if primary_count.get(base.lower(), 0) > 1 and material:
            material_slug = _slugify(material)
            if material_slug.lower() != base.lower():
                candidate = f"{base}-{material_slug}"
        low = candidate.lower()
        if low in used:
            suffix = 2
            while f"{candidate}-{suffix}".lower() in used:
                suffix += 1
            candidate = f"{candidate}-{suffix}"
            low = candidate.lower()
        used.add(low)
        tokens.append(candidate)
    return tokens


# --------------------------------------------------------------------------- #
# OBJ -> .mtmesh
# --------------------------------------------------------------------------- #

def _face_corner_data(face: ObjFace, obj: ObjData, scale: float, axes: str,
                      flip_winding: bool = False):
    corners = []
    for vi, ti, ni in (face.corners[::-1] if flip_winding else face.corners):
        pos = _xform_position(obj.positions[vi], scale, axes)
        uv = obj.uvs[ti] if 0 <= ti < len(obj.uvs) else (0.0, 0.0)
        if 0 <= ni < len(obj.normals):
            nrm = vnorm(_xform_normal(obj.normals[ni], axes))
        else:
            nrm = None
        luma = obj.colors[vi] if 0 <= vi < len(obj.colors) else None
        corners.append((pos, (float(uv[0]), float(uv[1])), nrm, luma))
    if any(c[2] is None for c in corners):
        p0, p1, p2 = corners[0][0], corners[1][0], corners[2][0]
        flat = vnorm(vcross(vsub(p1, p0), vsub(p2, p0)))
        corners = [(p, uv, n if n is not None else flat, luma)
                   for (p, uv, n, luma) in corners]
    return corners


def _build_chunk_mesh(triangles, vertex_format: int):
    builder = MeshBuilder(vertex_format=vertex_format)
    for tri in triangles:
        indices = []
        for pos, uv, nrm, luma in tri:
            if vertex_format == 0:
                ca = None if luma is None else int(round(luma * 255.0))
                idx = builder.add_vertex(pos, nrm, uv, (0.0, 0.0), ca=ca)
            else:
                idx = builder.add_vertex(
                    pos, nrm, uv, rgba=(255, 255, 255, 255))
            indices.append(idx)
        builder.add_tri_idx(indices[0], indices[1], indices[2])
    blob, info = write_mtmesh(builder, lod_count=1)
    return blob, info


def _validate_mtmesh(blob: bytes, ref: str):
    import mtlvl_build  # local import: keeps --help light and avoids cycles

    return mtlvl_build._parse_mtmesh(blob, ref)


def _validate_mttex(blob: bytes, ref: str):
    import mtlvl_build

    return mtlvl_build._parse_mttex(blob, ref)


def import_obj_to_assets(obj_path: Path, name: str, root: Path, *,
                         vertex_format: str, scale: float, axes: str,
                         flip_winding: bool, bind_texture: dict,
                         fragment_kind: str = "props"):
    """Parse + split + serialise. Returns (targets, manifest, fragment)."""
    raw = _read_bytes(obj_path)
    source_sha = hashlib.sha256(raw).hexdigest()
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError:
        text = raw.decode("utf-8", errors="replace")
    obj = parse_obj(text)

    vfmt = 1 if vertex_format == "prop" else 0
    if not (math.isfinite(scale) and scale > 0.0):
        _fail(1, "MT-E-ARG", f"--scale must be a finite positive number (got {scale})")

    # Preserve OBJ face order inside every part; sort the part keys so the
    # file/manifest ordering never depends on dict iteration.
    faces_by_key = {}
    for face in obj.faces:
        key = (face.group or "", face.material or "")
        faces_by_key.setdefault(key, []).append(face)
    keys = sorted(faces_by_key.keys())
    tokens = assign_part_tokens(keys)

    records = []
    targets = []
    for key, token in zip(keys, tokens):
        group, material = key
        triangles = []
        for face in faces_by_key[key]:
            # Reversing corners before flat-normal derivation keeps geometric
            # (no-vn) normals consistent with the flipped face winding;
            # author-supplied vn are normalised and preserved as-is.
            corners = _face_corner_data(face, obj, scale, axes, flip_winding)
            k = len(corners)
            # Fan triangulation: (0, i, i+1), i = 1..k-2.
            for i in range(1, k - 1):
                triangles.append((corners[0], corners[i], corners[i + 1]))

        if not triangles:  # defensive: parser already rejects <3 corners
            _fail(2, "MT-E-FORMAT",
                  f"part '{token}' (group={group!r}, material={material!r}) "
                  "produced no triangles")

        chunks = [triangles[i:i + TRIS_PER_CHUNK]
                  for i in range(0, len(triangles), TRIS_PER_CHUNK)]
        chunk_count = len(chunks)
        for ci, chunk_tris in enumerate(chunks):
            blob, info = _build_chunk_mesh(chunk_tris, vfmt)
            if chunk_count == 1:
                rel = f"{name}__{token}.mtmesh"
            else:
                rel = f"{name}__{token}__c{ci}.mtmesh"
            ref = "mesh://" + rel
            _validate_mtmesh(blob, ref)
            target = root / Path(*rel.split("/"))
            targets.append((target, blob))
            records.append({
                "part": token,
                "chunk": ci,
                "chunk_count": chunk_count,
                "group": group if group else None,
                "material": material if material else None,
                "ref": ref,
                "file": rel,
                "vertex_count": int(info["vertex_count"]),
                "triangles": int(info["triangles_lod0"]),
                "aabb_min": _round6(info["aabb_min"]),
                "aabb_max": _round6(info["aabb_max"]),
                "sha256": hashlib.sha256(blob).hexdigest(),
                "file_hash": info["file_hash"],
            })

    records.sort(key=lambda r: (r["file"]))

    manifest = {
        "schema": "mt_asset_import-1.0",
        "format_version": "1.0",
        "tool": {
            "name": "mtool",
            "version": _mtool_version(),
            "generator": "tools/asset_import.py",
            "importer_version": IMPORTER_VERSION,
        },
        "source": str(obj_path),
        "source_sha256": source_sha,
        "parameters": {
            "name": name,
            "vertex_format": vertex_format,
            "vertex_format_id": vfmt,
            "scale": scale,
            "axes": axes,
            "flip_winding": bool(flip_winding),
            "chunk_vertex_limit": MESH_MAX_VERTS,
            "triangles_per_chunk": TRIS_PER_CHUNK,
        },
        "material_libraries": sorted(set(obj.material_libraries)),
        "part_count": len({r["part"] for r in records}),
        "file_count": len(records),
        "total_vertices": sum(r["vertex_count"] for r in records),
        "total_triangles": sum(r["triangles"] for r in records),
        "parts": records,
    }

    fragment = _build_fragment(name, records, bind_texture, fragment_kind)
    return targets, manifest, fragment


def _build_fragment(name: str, records, bind_texture: dict,
                    kind: str = "props"):
    """Build the optional level.json hint fragment (never edits level.json)."""
    is_static = kind == "static_geometry"
    variant = "lightmap" if is_static else "prop"
    materials = {}
    entries = []
    for rec in records:
        token = rec["part"]
        mat_ref = f"mat://{name}__{token}"
        material_name = rec.get("material")
        diffuse = None
        if material_name and material_name in bind_texture:
            diffuse = bind_texture[material_name]

        mat_hint = {"id": mat_ref, "variant": variant}
        if diffuse is not None:
            mat_hint["diffuse"] = diffuse
        materials[mat_ref] = mat_hint

        mat_inline = {"id": mat_ref, "variant": variant}
        if diffuse is not None:
            mat_inline["diffuse"] = diffuse

        transform = {
            "position": [0.0, 0.0, 0.0],
            "rotation": [0.0, 0.0, 0.0, 1.0],
        }
        if is_static:
            entry = {
                "id": _frag_id("sg", name, token, rec["chunk"],
                               rec["chunk_count"]),
                "mesh": rec["ref"],
                "material": mat_inline,
                "transform": transform,
                "lightmap": {"mode": "flat"},
                "collision": "none",
            }
        else:
            entry = {
                "id": _frag_id("pr", name, token, rec["chunk"],
                               rec["chunk_count"]),
                "mesh": rec["ref"],
                "material": mat_inline,
                "transform": transform,
                "static": True,
                "shadow": "blob",
            }
        entries.append(entry)

    material_list = [materials[ref] for ref in sorted(materials)]
    if is_static:
        return {"static_geometry": entries, "materials": material_list}
    return {"props": entries, "materials": material_list}


# --------------------------------------------------------------------------- #
# PNG decoder (non-interlaced, 8-bit; colour types 0/2/3/4/6)
# --------------------------------------------------------------------------- #

PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"


def _paeth(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def _unfilter_row(row: bytearray, prev: bytes, bpp: int, ftype: int) -> None:
    stride = len(row)
    if ftype == 0:
        return
    if ftype == 1:  # Sub
        for i in range(stride):
            a = row[i - bpp] if i >= bpp else 0
            row[i] = (row[i] + a) & 0xFF
    elif ftype == 2:  # Up
        for i in range(stride):
            row[i] = (row[i] + prev[i]) & 0xFF
    elif ftype == 3:  # Average
        for i in range(stride):
            a = row[i - bpp] if i >= bpp else 0
            row[i] = (row[i] + ((a + prev[i]) >> 1)) & 0xFF
    elif ftype == 4:  # Paeth
        for i in range(stride):
            a = row[i - bpp] if i >= bpp else 0
            c = prev[i - bpp] if i >= bpp else 0
            row[i] = (row[i] + _paeth(a, prev[i], c)) & 0xFF
    else:
        _fail(2, "MT-E-FORMAT", f"unsupported PNG scanline filter {ftype}")


def _packed_sample(row: bytes, x: int, depth: int) -> int:
    bit_index = x * depth
    byte_index = bit_index >> 3
    shift = 8 - depth - (bit_index & 7)
    return (row[byte_index] >> shift) & ((1 << depth) - 1)


def decode_png_rgba(data: bytes):
    """Decode a supported PNG to tightly packed RGBA8.

    Returns ``(width, height, bytearray(rgba), alpha_used)``.
    """
    if len(data) < 8 or data[:8] != PNG_SIGNATURE:
        _fail(2, "MT-E-FORMAT", "bad PNG signature (not a PNG file)")

    pos = 8
    total = len(data)
    ihdr = None
    palette = b""
    trns = b""
    idat = bytearray()
    saw_iend = False

    while pos + 8 <= total:
        length = struct.unpack_from(">I", data, pos)[0]
        chunk_start = pos + 8
        chunk_end = chunk_start + length
        if chunk_end + 4 > total:
            _fail(2, "MT-E-FORMAT", "truncated PNG chunk")
        tag = data[pos + 4:pos + 8]
        chunk = data[chunk_start:chunk_end]
        crc_stored = struct.unpack_from(">I", data, chunk_end)[0]
        if crc_stored != (zlib.crc32(tag + chunk) & 0xFFFFFFFF):
            _fail(2, "MT-E-FORMAT", f"PNG chunk {tag!r} CRC mismatch")
        if tag == b"IHDR":
            if ihdr is not None or length != 13:
                _fail(2, "MT-E-FORMAT", "invalid/duplicate PNG IHDR")
            ihdr = struct.unpack(">IIBBBBB", chunk)
        elif tag == b"PLTE":
            palette = chunk
        elif tag == b"tRNS":
            trns = chunk
        elif tag == b"IDAT":
            idat += chunk
        elif tag == b"IEND":
            saw_iend = True
            break
        pos = chunk_end + 4

    if ihdr is None:
        _fail(2, "MT-E-FORMAT", "PNG missing IHDR")
    if not saw_iend:
        _fail(2, "MT-E-FORMAT", "PNG missing IEND")
    if not idat:
        _fail(2, "MT-E-FORMAT", "PNG missing IDAT image data")

    width, height, depth, color_type, compression, filter_method, interlace = ihdr
    if compression != 0 or filter_method != 0:
        _fail(2, "MT-E-FORMAT",
              f"unsupported PNG compression/filter method "
              f"({compression}/{filter_method})")
    if interlace != 0:
        _fail(2, "MT-E-FORMAT",
              "interlaced (Adam7) PNG is not supported by pack-texture")
    if width <= 0 or height <= 0:
        _fail(2, "MT-E-FORMAT", f"invalid PNG dimensions {width}x{height}")
    if depth == 16:
        _fail(2, "MT-E-FORMAT",
              "16-bit-per-channel PNG is not supported; convert to 8-bit")

    if color_type == 0:      # grayscale
        channels = 1
    elif color_type == 2:    # RGB
        channels = 3
    elif color_type == 3:    # indexed
        channels = 1
        if depth not in (1, 2, 4, 8):
            _fail(2, "MT-E-FORMAT", f"unsupported palette PNG depth {depth}")
        if not palette or len(palette) % 3 != 0:
            _fail(2, "MT-E-FORMAT", "palette PNG missing/invalid PLTE chunk")
    elif color_type == 4:    # gray + alpha
        channels = 2
    elif color_type == 6:    # RGBA
        channels = 4
    else:
        _fail(2, "MT-E-FORMAT", f"unsupported PNG color type {color_type}")

    if color_type != 3 and depth not in (1, 2, 4, 8):
        _fail(2, "MT-E-FORMAT",
              f"unsupported PNG bit depth {depth} for color type {color_type}")
    if color_type in (2, 4, 6) and depth != 8:
        _fail(2, "MT-E-FORMAT",
              f"color type {color_type} requires 8-bit samples (got {depth})")

    bits_per_pixel = channels * depth
    row_bytes = (width * bits_per_pixel + 7) // 8
    filter_bpp = max(1, (bits_per_pixel + 7) // 8)

    try:
        raw = zlib.decompress(bytes(idat))
    except zlib.error as exc:
        _fail(2, "MT-E-FORMAT", f"PNG IDAT zlib error: {exc}")
    expected_raw = height * (row_bytes + 1)
    if len(raw) != expected_raw:
        _fail(2, "MT-E-FORMAT",
              f"PNG decompressed data size {len(raw)} != expected "
              f"{expected_raw}")

    rows = []
    prev = bytes(row_bytes)
    off = 0
    for y in range(height):
        ftype = raw[off]
        off += 1
        row = bytearray(raw[off:off + row_bytes])
        off += row_bytes
        if len(row) != row_bytes:
            _fail(2, "MT-E-FORMAT", "truncated PNG scanline")
        _unfilter_row(row, prev, filter_bpp, ftype)
        rows.append(bytes(row))
        prev = row

    palette_entries = len(palette) // 3 if palette else 0
    rgba = bytearray(width * height * 4)
    alpha_used = False
    max_sample = (1 << depth) - 1

    for y in range(height):
        row = rows[y]
        dst_base = y * width * 4
        for x in range(width):
            di = dst_base + x * 4
            if color_type == 0:
                if depth == 8:
                    g = row[x]
                else:
                    s = _packed_sample(row, x, depth)
                    g = (s * 255) // max_sample
                rgba[di:di + 4] = bytes((g, g, g, 255))
            elif color_type == 2:
                si = x * 3
                rgba[di:di + 4] = bytes((row[si], row[si + 1], row[si + 2], 255))
            elif color_type == 4:
                si = x * 2
                g = row[si]
                a = row[si + 1]
                rgba[di:di + 4] = bytes((g, g, g, a))
                if a < 255:
                    alpha_used = True
            elif color_type == 6:
                si = x * 4
                a = row[si + 3]
                rgba[di:di + 4] = bytes((row[si], row[si + 1], row[si + 2], a))
                if a < 255:
                    alpha_used = True
            else:  # palette
                idx = (_packed_sample(row, x, depth) if depth < 8
                       else row[x])
                if idx >= palette_entries:
                    _fail(2, "MT-E-FORMAT",
                          f"palette index {idx} out of range "
                          f"({palette_entries} entries)")
                pi = idx * 3
                a = trns[idx] if idx < len(trns) else 255
                rgba[di:di + 4] = bytes((palette[pi], palette[pi + 1],
                                        palette[pi + 2], a))
                if a < 255:
                    alpha_used = True

    return width, height, rgba, alpha_used


# --------------------------------------------------------------------------- #
# Deterministic POT fit + area/box resize
# --------------------------------------------------------------------------- #

def nearest_pot(value: int) -> int:
    return min(POT_SIZES, key=lambda p: (abs(p - value), -p))


def fit_dimensions(src_w: int, src_h: int, size):
    if size is not None:
        if not isinstance(size, int) or isinstance(size, bool) \
                or size not in POT_SIZES:
            _fail(1, "MT-E-ARG",
                  f"--size must be one of {POT_SIZES} (got {size!r})")
        return size, size
    return nearest_pot(src_w), nearest_pot(src_h)


def _clamp8(v: float) -> int:
    i = int(v + 0.5)
    if i < 0:
        return 0
    if i > 255:
        return 255
    return i


def _box_resize_horizontal(src: bytearray, sw: int, sh: int, dw: int):
    tmp = bytearray(dw * sh * 4)
    for y in range(sh):
        srow = y * sw * 4
        trow = y * dw * 4
        for dx in range(dw):
            a = dx * sw / dw
            b = (dx + 1) * sw / dw
            x0 = math.floor(a)
            x1 = math.ceil(b)
            sums = [0.0, 0.0, 0.0, 0.0]
            weight_total = 0.0
            for ix in range(x0, x1):
                w = min(b, ix + 1.0) - max(a, float(ix))
                if w <= 0.0:
                    continue
                base = srow + ix * 4
                for c in range(4):
                    sums[c] += src[base + c] * w
                weight_total += w
            ob = trow + dx * 4
            if weight_total <= 0.0:  # pragma: no cover - interval always >0
                sb = srow + min(sw - 1, max(0, int(a))) * 4
                tmp[ob:ob + 4] = src[sb:sb + 4]
                continue
            for c in range(4):
                tmp[ob + c] = _clamp8(sums[c] / weight_total)
    return tmp


def _box_resize_vertical(src: bytearray, sw: int, sh: int, dh: int):
    dst = bytearray(sw * dh * 4)
    for dy in range(dh):
        a = dy * sh / dh
        b = (dy + 1) * sh / dh
        y0 = math.floor(a)
        y1 = math.ceil(b)
        drow = dy * sw * 4
        for dx in range(sw):
            sums = [0.0, 0.0, 0.0, 0.0]
            weight_total = 0.0
            for iy in range(y0, y1):
                w = min(b, iy + 1.0) - max(a, float(iy))
                if w <= 0.0:
                    continue
                base = (iy * sw + dx) * 4
                for c in range(4):
                    sums[c] += src[base + c] * w
                weight_total += w
            ob = drow + dx * 4
            if weight_total <= 0.0:  # pragma: no cover
                sb = (min(sh - 1, max(0, int(a))) * sw + dx) * 4
                dst[ob:ob + 4] = src[sb:sb + 4]
                continue
            for c in range(4):
                dst[ob + c] = _clamp8(sums[c] / weight_total)
    return dst


def box_resize_rgba(src: bytearray, sw: int, sh: int, dw: int, dh: int):
    """Separable area/box resize of tightly packed RGBA bytes."""
    if (sw, sh) == (dw, dh):
        return bytearray(src)
    horizontal = _box_resize_horizontal(src, sw, sh, dw)
    return _box_resize_vertical(horizontal, dw, sh, dh)


# --------------------------------------------------------------------------- #
# pack-texture command
# --------------------------------------------------------------------------- #

def cmd_pack_texture(args) -> int:
    image_path = Path(args.image)
    raw = _read_bytes(image_path)
    source_sha = hashlib.sha256(raw).hexdigest()
    src_w, src_h, rgba, alpha_used = decode_png_rgba(raw)

    out_w, out_h = fit_dimensions(src_w, src_h, args.size)
    if (out_w, out_h) != (src_w, src_h):
        rgba = box_resize_rgba(rgba, src_w, src_h, out_w, out_h)

    fmt_name = args.format
    fmt = FORMAT_IDS[fmt_name]
    warnings = []
    store_alpha = alpha_used and fmt == 0  # only RGBA8 stores alpha
    if alpha_used and fmt != 0:
        warnings.append(
            f"source uses alpha but {fmt_name} has no alpha channel in this "
            "pipeline; RGB is encoded and alpha is discarded (use rgba8)")

    img = TexImage(out_w, out_h, 4, rgba,
                   tileable=False,
                   has_alpha=store_alpha,
                   default_format=fmt)
    max_mips = None if getattr(args, "mips", True) else 1
    try:
        blob, info = encode_mttex(img, fmt, max_mips=max_mips)
    except ValueError as exc:
        _fail(2, "MT-E-FORMAT", str(exc))
    ref = "tex://" + Path(args.out).name
    _validate_mttex(blob, ref)

    target = Path(args.out)
    report_path = Path(args.report) if args.report else None
    targets = [target]
    if report_path is not None:
        targets.append(report_path)
    _check_targets(targets, args.force)

    _atomic_write(target, blob, args.force)

    report = {
        "schema": "mt_asset_texture_import-1.0",
        "format_version": "1.0",
        "tool": {
            "name": "mtool",
            "version": _mtool_version(),
            "generator": "tools/asset_import.py",
            "importer_version": IMPORTER_VERSION,
        },
        "source": str(image_path),
        "source_sha256": source_sha,
        "source_size": [src_w, src_h],
        "output_size": [out_w, out_h],
        "parameters": {
            "format": fmt_name,
            "format_id": fmt,
            "mips": "full" if getattr(args, "mips", True) else 1,
            "resize": "box-area",
            "color_management": "none (raw bytes)",
        },
        "output": str(args.out),
        "format": FORMAT_NAMES[info["format"]],
        "mip_count": info["mip_count"],
        "flags": info["flags"],
        "data_size": info["data_size"],
        "size_bytes": len(blob),
        "sha256": hashlib.sha256(blob).hexdigest(),
        "file_hash": info["file_hash"],
        "warnings": warnings,
    }
    if report_path is not None:
        _atomic_write(report_path,
                      (json.dumps(report, ensure_ascii=False, indent=2,
                                  sort_keys=True) + "\n").encode("utf-8"),
                      args.force)

    print(f"pack-texture: OK {target} {out_w}x{out_h} format={fmt_name} "
          f"mips={info['mip_count']} bytes={len(blob)} "
          f"sha256={report['sha256'][:16]}")
    for w in warnings:
        print(f"pack-texture: warning: {w}", file=sys.stderr)
    if report_path is not None:
        print(f"pack-texture: report -> {report_path}")
    return 0


# --------------------------------------------------------------------------- #
# import-mesh command
# --------------------------------------------------------------------------- #

def _parse_bind_textures(items):
    mapping = {}
    for item in items or []:
        if "=" not in item:
            _fail(1, "MT-E-ARG",
                  f"--bind-texture expects MATERIAL=tex://... (got '{item}')")
        material, tex_ref = item.split("=", 1)
        material = material.strip()
        tex_ref = tex_ref.strip()
        if not material or not _TEX_REF_RE.match(tex_ref):
            _fail(1, "MT-E-ARG",
                  f"--bind-texture invalid mapping '{item}' "
                  "(material name and tex://...mttex required)")
        mapping[material] = tex_ref
    return mapping


def cmd_import_mesh(args) -> int:
    name = _validate_name(args.name)
    if not args.asset_dir and not args.out:
        _fail(1, "MT-E-ARG",
              "--asset-dir DIR or --out DIR is required for import-mesh")
    root = Path(args.out) if args.out else Path(args.asset_dir)
    if root.exists() and not root.is_dir():
        _fail(3, "MT-E-IO-WRITE", f"output directory is a file: {root}")

    obj_path = Path(args.model)
    bind_texture = _parse_bind_textures(args.bind_texture)

    fragment_kind = args.fragment_kind
    targets, manifest, fragment = import_obj_to_assets(
        obj_path, name, root,
        vertex_format=args.vertex_format,
        scale=args.scale,
        axes=args.axes,
        flip_winding=args.flip_winding,
        bind_texture=bind_texture,
        fragment_kind=fragment_kind)

    manifest_rel = name + ".import.json"
    manifest_target = root / Path(*manifest_rel.split("/"))
    manifest_bytes = (json.dumps(manifest, ensure_ascii=False, indent=2,
                                 sort_keys=True) + "\n").encode("utf-8")

    fragment_target = Path(args.emit_fragment) if args.emit_fragment else None
    fragment_bytes = None
    if fragment_target is not None:
        fragment_bytes = (json.dumps(fragment, ensure_ascii=False, indent=2,
                                     sort_keys=True) + "\n").encode("utf-8")

    report_target = Path(args.report) if args.report else None
    report_bytes = manifest_bytes  # report is the same deterministic manifest

    all_targets = [t for t, _ in targets] + [manifest_target]
    if fragment_target is not None:
        all_targets.append(fragment_target)
    if report_target is not None:
        all_targets.append(report_target)
    _check_targets(all_targets, args.force)

    for target, blob in targets:
        _atomic_write(target, blob, args.force)
    _atomic_write(manifest_target, manifest_bytes, args.force)
    if fragment_target is not None:
        _atomic_write(fragment_target, fragment_bytes, args.force)
    if report_target is not None:
        _atomic_write(report_target, report_bytes, args.force)

    for rec in manifest["parts"]:
        print(f"import-mesh: OK {rec['file']} part={rec['part']} "
              f"chunk={rec['chunk'] + 1}/{rec['chunk_count']} "
              f"verts={rec['vertex_count']} tris={rec['triangles']} "
              f"sha256={rec['sha256'][:16]}")
    print(f"import-mesh: manifest -> {manifest_target} "
          f"files={manifest['file_count']} "
          f"verts={manifest['total_vertices']} "
          f"tris={manifest['total_triangles']}")
    if fragment_target is not None:
        print(f"import-mesh: fragment -> {fragment_target} ({fragment_kind})")
    if report_target is not None:
        print(f"import-mesh: report -> {report_target}")
    return 0


# --------------------------------------------------------------------------- #
# CLI
# --------------------------------------------------------------------------- #

class _ArgParser(argparse.ArgumentParser):
    def error(self, message):
        self.print_usage(sys.stderr)
        print(f"error: MT-E-ARG: {message}", file=sys.stderr)
        raise SystemExit(1)


def build_parser() -> argparse.ArgumentParser:
    parser = _ArgParser(
        prog="mtool asset_import",
        description="Offline OBJ/PNG -> .mtmesh/.mttex v1 importer (T-001).")
    sub = parser.add_subparsers(dest="command", required=True)

    m = sub.add_parser(
        "import-mesh",
        help="import a Wavefront OBJ into per-part .mtmesh v1 files")
    m.add_argument("model", metavar="MODEL.obj", help="input Wavefront OBJ")
    m.add_argument("--asset-dir", default=None, metavar="DIR",
                   help="asset root; <name>__<part>.mtmesh are written under it")
    m.add_argument("--out", default=None, metavar="DIR",
                   help="output directory (alternative to --asset-dir)")
    m.add_argument("--name", required=True, metavar="ID",
                   help="asset-relative base id without extension, e.g. "
                        "levels/bando_v2/props/crate")
    m.add_argument("--vertex-format", choices=("prop", "world"),
                   default="prop",
                   help="prop=32B prop vertex (default), world=32B with uv1")
    m.add_argument("--scale", type=float, default=1.0, metavar="S",
                   help="uniform scale applied to positions (default 1.0)")
    m.add_argument("--axes", choices=("canonical", "blender"),
                   default="canonical",
                   help="canonical=identity (Y-up/-Z); blender=fixed "
                        "Z-up/-Y -> Y-up/-Z rotation")
    m.add_argument("--flip-winding", action="store_true",
                   help="reverse every face's corner order before fan triangulation")
    m.add_argument("--bind-texture", action="append", default=[],
                   metavar="MATERIAL=tex://...mttex",
                   help="bind an OBJ material to a diffuse tex:// ref in the "
                        "emitted fragment (repeatable)")
    m.add_argument("--emit-fragment", default=None, metavar="PATH",
                   help="write a level.json hint fragment (props or static)")
    m.add_argument("--fragment-kind",
                   choices=("props", "static_geometry"), default="props",
                   help="fragment collection to emit (default props)")
    m.add_argument("--report", default=None, metavar="PATH",
                   help="additional JSON manifest/report path")
    m.add_argument("--force", action="store_true",
                   help="overwrite existing outputs")

    t = sub.add_parser(
        "pack-texture",
        help="convert a PNG into a POT .mttex v1 texture")
    t.add_argument("image", metavar="IMAGE.png", help="input PNG (8-bit)")
    t.add_argument("--out", required=True, metavar="X.mttex",
                   help="output .mttex path")
    t.add_argument("--size", type=int, default=None, metavar="N",
                   help="force square NxN POT size in 64..1024 "
                        "(default: nearest POT per axis)")
    t.add_argument("--format", choices=("rgba8", "rgb565", "dxt1"),
                   default="rgba8",
                   help="output .mttex format (default rgba8)")
    t.add_argument("--mips", dest="mips", action="store_true", default=True,
                   help="generate the full deterministic mip chain (default)")
    t.add_argument("--no-mips", dest="mips", action="store_false",
                   help="emit only mip level 0")
    t.add_argument("--report", default=None, metavar="PATH",
                   help="write JSON report to PATH")
    t.add_argument("--force", action="store_true",
                   help="overwrite existing output")
    return parser


def main(argv=None) -> int:
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            pass
    if argv is None:
        argv = sys.argv[1:]
    argv = list(argv)
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        if args.command == "import-mesh":
            return cmd_import_mesh(args)
        if args.command == "pack-texture":
            return cmd_pack_texture(args)
        parser.error(f"unknown command {args.command!r}")  # -> SystemExit(1)
        return 1  # pragma: no cover
    except AssetImportError as exc:
        print(f"error: {exc.tag}: {exc.message}", file=sys.stderr)
        return exc.code
    except SystemExit:
        raise
    except Exception as exc:  # noqa: BLE001 - contract exit code 4
        print(f"error: MT-E-INTERNAL: {type(exc).__name__}: {exc}",
              file=sys.stderr)
        return 4


if __name__ == "__main__":
    raise SystemExit(main())
