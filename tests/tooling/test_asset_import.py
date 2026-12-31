#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""test_asset_import.py - ctest driver for `mtool import-mesh` / `pack-texture`
(T-001-nemotron-new-levels, ADR-001).

Self-contained stdlib runner (same style as test_gen_mesh.py / test_gen_texture.py):

* OBJ: triangle+quad, multiple groups/usemtl -> multiple .mtmesh, negative
  indices, polygon fan (>3 corners), OBJ without vn/vt, axis/scale/winding
  transformation, deterministic chunking of a ~120k-vertex synthetic OBJ,
  byte-for-byte determinism x2, manifest + hint fragment, bad-input codes;
* PNG: stdlib decoder checked against texcore.encode_png for RGB/RGBA, all
  five scanline filters (0..4), grayscale / gray+alpha / palette, explicit
  16-bit & interlace errors, pack-texture -> _parse_mttex, POT fit + area
  resize, mip chain / --no-mips, rgb565 / dxt1, determinism x2, corrupt PNG;
* end-to-end: imported crate + neon sign + ground + packed PNGs -> minimal
  format 1.1 level.json -> mtool validate (0 errors) -> mtool compile ->
  mtool info --json (counts/hashes), optional C loader check.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

checks = 0
fails = 0


def check(cond, msg):
    global checks, fails
    checks += 1
    if not cond:
        fails += 1
        print(f"FAIL: {msg}")


def run_tool(tool: Path, args, cwd=None):
    env = dict(os.environ)
    env["PYTHONUTF8"] = "1"
    return subprocess.run([sys.executable, str(tool)] + [str(a) for a in args],
                          cwd=cwd, env=env, capture_output=True, text=True,
                          encoding="utf-8", errors="replace")


def write_text(path: Path, text: str):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8", newline="\n")
    return path


def write_json(path: Path, obj):
    return write_text(path, json.dumps(obj, ensure_ascii=False, indent=2) + "\n")


# --------------------------------------------------------------------- PNG ---

def _paeth(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def png_chunk(tag: bytes, payload: bytes) -> bytes:
    return (struct.pack(">I", len(payload)) + tag + payload
            + struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF))


def make_filtered_scanlines(pixels: bytes, w: int, h: int, bpp: int,
                            filter_fn) -> bytes:
    """Encode raw pixel rows with PNG scanline filters 0..4."""
    stride = w * bpp
    out = bytearray()
    prev = bytes(stride)
    for y in range(h):
        ftype = filter_fn(y) if callable(filter_fn) else int(filter_fn)
        check(0 <= ftype <= 4, f"test filter builder ftype {ftype} valid")
        scan = pixels[y * stride:(y + 1) * stride]
        enc = bytearray([ftype])
        for i, b in enumerate(scan):
            a = scan[i - bpp] if i >= bpp else 0
            up = prev[i]
            ul = prev[i - bpp] if i >= bpp else 0
            if ftype == 0:
                v = b
            elif ftype == 1:
                v = (b - a) & 0xFF
            elif ftype == 2:
                v = (b - up) & 0xFF
            elif ftype == 3:
                v = (b - ((a + up) >> 1)) & 0xFF
            else:
                v = (b - _paeth(a, up, ul)) & 0xFF
            enc.append(v)
        out += enc
        prev = scan
    return bytes(out)


def assemble_png(w: int, h: int, depth: int, color_type: int,
                 raw_scanlines: bytes, extra_chunks=(), *, interlace: int = 0,
                 corrupt_crc: bool = False) -> bytes:
    ihdr = struct.pack(">IIBBBBB", w, h, depth, color_type, 0, 0, interlace)
    body = b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", ihdr)
    for tag, payload in extra_chunks:
        body += png_chunk(tag, payload)
    body += png_chunk(b"IDAT", zlib.compress(raw_scanlines, 9))
    body += png_chunk(b"IEND", b"")
    if corrupt_crc:
        body = body[:-4] + b"\xde\xad\xbe\xef"
    return body


# --------------------------------------------------------------------- OBJ ---

MIXED_OBJ = """# mixed OBJ fixture (CRLF tolerated)
mtllib props.mtl
g body
usemtl wood
v 0.0 0.0 0.0
v 1.0 0.0 0.0
v 1.0 1.0 0.0
v 0.0 1.0 0.0
v 0.0 0.0 0.5
v 1.0 0.0 0.5
vt 0.0 0.0
vt 1.0 0.0
vt 1.0 1.0
vt 0.0 1.0
vt 0.2 0.2
vt 0.8 0.2
vn 0.0 0.0 1.0
vn 0.0 1.0 0.0
f 1/1/1 2/2/1 3/3/1
f 1/1/1 3/3/1 4/4/1 5/5/1
g sign
usemtl neon
v 0.1 0.1 0.6
v 0.9 0.1 0.6
v 0.9 0.9 0.6
v 0.5 1.1 0.6
v 0.1 0.9 0.6
vt 0.1 0.1
vt 0.9 0.1
vt 0.9 0.9
vt 0.5 1.1
vt 0.1 0.9
f -5/-5/-2 -4/-4/-2 -3/-3/-2 -2/-2/-2 -1/-1/-2
"""

NO_ATTR_OBJ = """o simple_tri
v 1 2 3
v 4 2 3
v 1 5 3
f 1 2 3
"""


def _vertex_at(parsed_mesh: dict, idx: int):
    base = idx * 32
    verts = parsed_mesh["vertices"]
    pos = struct.unpack_from("<3f", verts, base)
    nrm = struct.unpack_from("<3b", verts, base + 12)
    if parsed_mesh["vertex_format"] == 0:
        uv0 = struct.unpack_from("<2f", verts, base + 16)
        uv1 = struct.unpack_from("<2f", verts, base + 24)
    else:
        uv0 = struct.unpack_from("<2f", verts, base + 20)
        uv1 = (0.0, 0.0)
    return pos, nrm, uv0, uv1


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--mtool", default=None,
                    help="path to tools/mtool.py (default: sibling of tests/)")
    ap.add_argument("--workdir", default=None,
                    help="keep outputs here instead of a temp dir")
    ap.add_argument("--c-checker", default=None,
                    help="optional test_render_retro_level.exe for --check")
    args = ap.parse_args()

    repo_root = Path(__file__).resolve().parents[2]
    mtool = (Path(args.mtool).resolve() if args.mtool
             else repo_root / "tools" / "mtool.py")
    tools_dir = mtool.parent
    sys.path.insert(0, str(tools_dir))
    import asset_import  # noqa: E402
    import mtlvl_build  # noqa: E402
    from mtgen.texcore import COLOR_GRAY, COLOR_RGB, COLOR_RGBA, encode_png  # noqa: E402

    if args.workdir:
        root = Path(args.workdir)
        if root.exists():
            shutil.rmtree(root)
        root.mkdir(parents=True)
    else:
        root = Path(tempfile.mkdtemp(prefix="mt_asset_import_test_"))
    try:
        print(f"test_asset_import: mtool={mtool} workdir={root}")

        # ================================================================= #
        # 1. OBJ: groups/usemtl, triangle+quad, pentagon, negative indices  #
        # ================================================================= #
        obj_dir = root / "obj"
        obj_dir.mkdir()
        mixed_path = write_text(obj_dir / "mixed.obj",
                                MIXED_OBJ.replace("\n", "\r\n"))
        asset_a = root / "assets_a"
        asset_b = root / "assets_b"
        frag_a = root / "fragment_props.json"
        frag_b = root / "fragment_props_b.json"
        report_a = root / "import_report.json"
        report_b = root / "import_report_b.json"

        base_cmd = ["import-mesh", str(mixed_path), "--name", "levels/x/crate",
                    "--bind-texture", "wood=tex://levels/x/wood.mttex"]
        r = run_tool(mtool, base_cmd + ["--asset-dir", str(asset_a),
                                        "--emit-fragment", str(frag_a),
                                        "--report", str(report_a)])
        check(r.returncode == 0,
              f"import mixed OBJ exit 0 (got {r.returncode}: {r.stderr[:400]})")

        expected = {
            "levels/x/crate__body.mtmesh": (1, 9, 3),
            "levels/x/crate__sign.mtmesh": (1, 9, 3),
        }
        mesh_files = sorted((asset_a / "levels/x").glob("*.mtmesh"))
        check(len(mesh_files) == 2,
              f"2 parts for 2 (group, material) pairs (got {len(mesh_files)})")
        for rel, (vfmt, verts, tris) in expected.items():
            p = asset_a / Path(*rel.split("/"))
            check(p.is_file(), f"expected part file exists: {rel}")
            if not p.is_file():
                continue
            blob = p.read_bytes()
            try:
                parsed = mtlvl_build._parse_mtmesh(blob, "mesh://" + rel)
            except Exception as exc:  # noqa: BLE001
                check(False, f"_parse_mtmesh accepts {rel}: {exc}")
                continue
            check(parsed["vertex_format"] == vfmt, f"{rel}: prop vertex_format")
            check(parsed["vertex_count"] == verts,
                  f"{rel}: vertex_count {parsed['vertex_count']} == {verts}")
            check(parsed["index_count"] // 3 == tris,
                  f"{rel}: triangles {parsed['index_count'] // 3} == {tris}")

        # Determinism x2: same OBJ/name/args -> byte-identical meshes,
        # manifest, report and fragment (no timestamps or absolute paths).
        r = run_tool(mtool, base_cmd + ["--asset-dir", str(asset_b),
                                        "--emit-fragment", str(frag_b),
                                        "--report", str(report_b)])
        check(r.returncode == 0, f"2nd import exit 0: {r.stderr[:300]}")
        for rel in expected:
            pa = asset_a / Path(*rel.split("/"))
            pb = asset_b / Path(*rel.split("/"))
            check(pa.read_bytes() == pb.read_bytes(),
                  f"determinism x2 bytes equal: {rel}")
        check(report_a.read_bytes() == report_b.read_bytes(),
              "determinism x2 report bytes equal")
        manifest_a = asset_a / "levels/x/crate.import.json"
        manifest_b = asset_b / "levels/x/crate.import.json"
        check(manifest_a.is_file() and manifest_b.is_file(),
              "manifest <name>.import.json written next to parts")
        man = json.loads(manifest_a.read_text(encoding="utf-8"))
        check(manifest_a.read_bytes() == manifest_b.read_bytes(),
              "manifest byte-identical across two runs")
        check(man["source_sha256"] == hashlib.sha256(
            mixed_path.read_bytes()).hexdigest(),
            "manifest source_sha256 matches OBJ bytes")
        check(man["material_libraries"] == ["props.mtl"],
              "mtllib name recorded without loading MTL")
        check(man["file_count"] == 2 and man["part_count"] == 2,
              "manifest file_count/part_count == 2")
        check(man["total_vertices"] == 18 and man["total_triangles"] == 6,
              "manifest totals 18 verts / 6 tris")
        by_part = {p["part"]: p for p in man["parts"]}
        check(set(by_part) == {"body", "sign"},
              "manifest parts named body/sign")
        check(by_part["body"]["group"] == "body"
              and by_part["body"]["material"] == "wood"
              and by_part["body"]["ref"] == "mesh://levels/x/crate__body.mtmesh",
              "body part group/material/ref")
        check(by_part["sign"]["group"] == "sign"
              and by_part["sign"]["material"] == "neon"
              and by_part["sign"]["ref"] == "mesh://levels/x/crate__sign.mtmesh",
              "sign part group/material/ref (negative indices)")
        for p in man["parts"]:
            for key in ("ref", "file", "material", "group", "vertex_count",
                        "triangles", "aabb_min", "aabb_max"):
                check(key in p, f"manifest part has required field '{key}'")
            check(len(p["aabb_min"]) == 3 and len(p["aabb_max"]) == 3
                  and all(p["aabb_min"][k] <= p["aabb_max"][k]
                          for k in range(3)),
                  f"manifest AABB ordered for {p['part']}")

        frag = json.loads(frag_a.read_text(encoding="utf-8"))
        check(len(frag["props"]) == 2 and len(frag["materials"]) == 2,
              "fragment emits 2 props + 2 materials")
        check({p["mesh"] for p in frag["props"]}
              == {p["ref"] for p in man["parts"]},
              "fragment mesh:// refs equal manifest refs")
        check({m["id"] for m in frag["materials"]}
              == {p["material"]["id"] for p in frag["props"]},
              "fragment mat:// ids consistent")
        check(all(p["transform"] == {"position": [0.0, 0.0, 0.0],
                                     "rotation": [0.0, 0.0, 0.0, 1.0]}
                  for p in frag["props"]),
              "fragment props use identity transform")
        check(all(m.get("variant") == "prop" for m in frag["materials"]),
              "fragment prop materials have variant prop")
        bound = [m for m in frag["materials"]
                 if m.get("diffuse") == "tex://levels/x/wood.mttex"]
        check(len(bound) == 1,
              "--bind-texture emits a valid tex:// diffuse reference")
        check(json.loads(report_a.read_text(encoding="utf-8")) == man,
              "--report equals the deterministic manifest")

        # static_geometry fragment kind + --out directory alternative
        frag_static = root / "fragment_static.json"
        r = run_tool(mtool, ["import-mesh", str(mixed_path), "--name",
                             "levels/x/crate", "--out", str(asset_b),
                             "--emit-fragment", str(frag_static),
                             "--fragment-kind", "static_geometry", "--force"])
        check(r.returncode == 0, "import-mesh with --out and static fragment")
        fs = json.loads(frag_static.read_text(encoding="utf-8"))
        check("static_geometry" in fs and "materials" in fs
              and len(fs["static_geometry"]) == 2,
              "static_geometry fragment emitted")

        # ================================================================= #
        # 2. OBJ without vn/vt, axis matrix, scale, winding, world format  #
        # ================================================================= #
        simple = write_text(obj_dir / "simple.obj", NO_ATTR_OBJ)
        out_simple = root / "simple_out"
        r = run_tool(mtool, ["import-mesh", str(simple), "--asset-dir",
                             str(out_simple), "--name", "e2e/tri"])
        check(r.returncode == 0, "OBJ without vt/vn imports")
        tri = mtlvl_build._parse_mtmesh(
            (out_simple / "e2e/tri__simple_tri.mtmesh").read_bytes(),
            "mesh://e2e/tri__simple_tri.mtmesh")
        check(tri["vertex_format"] == 1 and tri["vertex_count"] == 3,
              "no-vt/vn OBJ: 3 prop vertices")
        pos, nrm, uv0, _uv1 = _vertex_at(tri, 0)
        check(uv0 == (0.0, 0.0) and nrm == (0, 0, 127),
              f"no-vt/vn OBJ: UV0=(0,0), geometric normal +Z "
              f"(got uv={uv0}, nrm={nrm})")

        # Canonical scale 2.0
        out_scale = root / "scale_out"
        r = run_tool(mtool, ["import-mesh", str(simple), "--asset-dir",
                             str(out_scale), "--name", "e2e/tri",
                             "--scale", "2.0"])
        check(r.returncode == 0, "scale 2.0 import")
        scaled = mtlvl_build._parse_mtmesh(
            (out_scale / "e2e/tri__simple_tri.mtmesh").read_bytes(), "scaled")
        check(all(abs(a - b) < 1e-5 for a, b in
                  zip(scaled["aabb_min"], [2.0, 4.0, 6.0]))
              and all(abs(a - b) < 1e-5 for a, b in
                      zip(scaled["aabb_max"], [8.0, 10.0, 6.0])),
              f"--scale 2.0 doubles AABB (got {scaled['aabb_min']}..{scaled['aabb_max']})")

        # Blender proper rotation: (x,y,z) -> (-x, z, y); det +1
        out_blender = root / "blender_out"
        r = run_tool(mtool, ["import-mesh", str(simple), "--asset-dir",
                             str(out_blender), "--name", "e2e/tri",
                             "--axes", "blender"])
        check(r.returncode == 0, "--axes blender import")
        bl = mtlvl_build._parse_mtmesh(
            (out_blender / "e2e/tri__simple_tri.mtmesh").read_bytes(), "blender")
        check(all(abs(a - b) < 1e-5 for a, b in
                  zip(bl["aabb_min"], [-4.0, 3.0, 2.0]))
              and all(abs(a - b) < 1e-5 for a, b in
                      zip(bl["aabb_max"], [-1.0, 3.0, 5.0])),
              f"--axes blender exact matrix (got {bl['aabb_min']}..{bl['aabb_max']})")
        check(_vertex_at(bl, 0)[1] == (0, 127, 0),
              "--axes blender rotates geometric normal to +Y (no mirroring)")

        # Flip winding flips the geometric normal
        out_flip = root / "flip_out"
        r = run_tool(mtool, ["import-mesh", str(simple), "--asset-dir",
                             str(out_flip), "--name", "e2e/tri",
                             "--flip-winding"])
        check(r.returncode == 0, "--flip-winding import")
        fl = mtlvl_build._parse_mtmesh(
            (out_flip / "e2e/tri__simple_tri.mtmesh").read_bytes(), "flip")
        check(_vertex_at(fl, 0)[1] == (0, 0, -127),
              f"--flip-winding reverses normal to -Z (got {_vertex_at(fl, 0)[1]})")

        # world vertex format (uv1 present, AABB preserved)
        out_world = root / "world_out"
        r = run_tool(mtool, ["import-mesh", str(simple), "--asset-dir",
                             str(out_world), "--name", "e2e/tri",
                             "--vertex-format", "world"])
        check(r.returncode == 0, "--vertex-format world import")
        wo = mtlvl_build._parse_mtmesh(
            (out_world / "e2e/tri__simple_tri.mtmesh").read_bytes(), "world")
        check(wo["vertex_format"] == 0 and _vertex_at(wo, 0)[3] == (0.0, 0.0),
              "world format has uv1 lightmap slot")

        # ================================================================= #
        # 3. Chunking: ~120k vertices -> 2 valid .mtmesh files             #
        # ================================================================= #
        big_obj = obj_dir / "big.obj"
        lines = ["g big"]
        tris = 40000  # 40000 * 3 = 120000 face-corner vertices; 120k 'v' lines
        with big_obj.open("w", encoding="utf-8", newline="\n") as fh:
            fh.write("g big\n")
            for t in range(tris):
                x = (t % 50) * 0.25
                y = (t // 50) * 0.25
                fh.write(f"v {x:.4f} {y:.4f} 0\n")
                fh.write(f"v {x + 0.2:.4f} {y:.4f} 0\n")
                fh.write(f"v {x:.4f} {y + 0.2:.4f} 0\n")
            for t in range(tris):
                b = t * 3 + 1
                fh.write(f"f {b} {b + 1} {b + 2}\n")
        big_dir = root / "big_assets"
        r = run_tool(mtool, ["import-mesh", str(big_obj), "--asset-dir",
                             str(big_dir), "--name", "levels/big/mesh"])
        check(r.returncode == 0,
              f"120k-vertex OBJ import exit 0 (got {r.returncode}: {r.stderr[:400]})")
        chunks = sorted((big_dir / "levels/big").glob("*.mtmesh"))
        check([p.name for p in chunks] ==
              ["mesh__big__c0.mtmesh", "mesh__big__c1.mtmesh"],
              f"chunked into c0/c1 (got {[p.name for p in chunks]})")
        for p in chunks:
            try:
                info = mtlvl_build._parse_mtmesh(p.read_bytes(), p.name)
                check(1 <= info["vertex_count"] <= 60000,
                      f"{p.name}: vertex_count in 1..60000")
                check(info["index_count"] // 3 == 20000,
                      f"{p.name}: 20000 triangles (got {info['index_count'] // 3})")
            except Exception as exc:  # noqa: BLE001
                check(False, f"_parse_mtmesh accepts {p.name}: {exc}")
        big_man = json.loads((big_dir / "levels/big/mesh.import.json")
                             .read_text(encoding="utf-8"))
        check(big_man["file_count"] == 2 and big_man["part_count"] == 1,
              "big manifest: 1 logical part, 2 chunk files")
        check(big_man["total_vertices"] == 120000
              and big_man["total_triangles"] == 40000,
              "big manifest totals 120000 verts / 40000 tris")

        # ================================================================= #
        # 4. Bad OBJ / CLI validation                                      #
        # ================================================================= #
        bad_dir = root / "bad_obj"
        bad_dir.mkdir()
        bad_cases = [
            ("bad_index", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 99\n", 2),
            ("zero_index", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 0 2 3\n", 2),
            ("two_vertex_face", "v 0 0 0\nv 1 0 0\nf 1 2\n", 2),
            ("bad_float", "v 0 0 0\nv 1 x 0\nv 0 1 0\nf 1 2 3\n", 2),
            ("no_faces", "v 0 0 0\nv 1 0 0\nv 0 1 0\n", 2),
            ("crlf_comments", "# only a comment\r\n", 2),
        ]
        for name, text, want_code in bad_cases:
            p = write_text(bad_dir / f"{name}.obj", text)
            r = run_tool(mtool, ["import-mesh", str(p), "--asset-dir",
                                 str(bad_dir / name), "--name", "bad/x"])
            check(r.returncode == want_code,
                  f"bad OBJ '{name}' -> exit {want_code} "
                  f"(got {r.returncode}: {r.stderr[:180]})")
        r = run_tool(mtool, ["import-mesh", str(bad_dir / "missing.obj"),
                             "--asset-dir", str(bad_dir / "missing"),
                             "--name", "bad/x"])
        check(r.returncode == 3, "missing OBJ file -> exit 3")
        r = run_tool(mtool, ["import-mesh", str(mixed_path),
                             "--asset-dir", str(root / "no_name")])
        check(r.returncode == 1, "missing --name -> exit 1")
        for bad_name in ("../evil", "a\\b", "/abs", "x/../y"):
            r = run_tool(mtool, ["import-mesh", str(mixed_path),
                                 "--asset-dir", str(root / "bad_names"),
                                 "--name", bad_name])
            check(r.returncode == 1, f"unsafe --name '{bad_name}' -> exit 1")
        r = run_tool(mtool, ["import-mesh", str(mixed_path),
                             "--asset-dir", str(root / "no_root")])
        check(r.returncode == 1, "missing --asset-dir/--out -> exit 1")
        existing = root / "existing_out"
        r = run_tool(mtool, ["import-mesh", str(mixed_path),
                             "--asset-dir", str(existing),
                             "--name", "levels/x/crate"])
        check(r.returncode == 0, "first import into existing_out")
        before = (existing / "levels/x/crate__body.mtmesh").read_bytes()
        r = run_tool(mtool, ["import-mesh", str(mixed_path),
                             "--asset-dir", str(existing),
                             "--name", "levels/x/crate"])
        check(r.returncode == 3 and
              (existing / "levels/x/crate__body.mtmesh").read_bytes() == before,
              "existing outputs without --force -> exit 3, no overwrite")
        r = run_tool(mtool, ["import-mesh", str(mixed_path),
                             "--asset-dir", str(existing),
                             "--name", "levels/x/crate", "--force"])
        check(r.returncode == 0 and
              (existing / "levels/x/crate__body.mtmesh").read_bytes() == before,
              "--force overwrite is deterministic")

        # ================================================================= #
        # 5. PNG decoder: RGB/RGBA via encode_png, filters 0..4, other ct  #
        # ================================================================= #
        w, h = 4, 4
        rgb = bytearray()
        for y in range(h):
            for x in range(w):
                rgb += bytes(((17 + x * 53 + y * 19) & 255,
                             (40 + x * 31) & 255,
                             (200 - y * 37) & 255))
        rgb = bytes(rgb)
        rgba = bytearray()
        for i in range(w * h):
            rgba += rgb[i * 3:i * 3 + 3] + bytes(((i * 61) & 255,))
        rgba = bytes(rgba)

        png_rgb = encode_png(w, h, COLOR_RGB, rgb)
        dw, dh, dec_rgb, alpha_rgb = asset_import.decode_png_rgba(png_rgb)
        exp_rgb_rgba = b"".join(
            rgb[i * 3:i * 3 + 3] + b"\xff" for i in range(w * h))
        check((dw, dh) == (w, h) and dec_rgb == exp_rgb_rgba
              and not alpha_rgb,
              "decode_png_rgba(encode_png RGB) exact RGBA round-trip")

        png_rgba = encode_png(w, h, COLOR_RGBA, rgba)
        dw, dh, dec_rgba, alpha_rgba = asset_import.decode_png_rgba(png_rgba)
        check((dw, dh) == (w, h) and dec_rgba == rgba and alpha_rgba,
              "decode_png_rgba(encode_png RGBA) exact round-trip")

        for ftype in range(5):
            raw = make_filtered_scanlines(rgba, w, h, 4, ftype)
            png_data = assemble_png(w, h, 8, 6, raw)
            dw, dh, decoded, _ = asset_import.decode_png_rgba(png_data)
            check((dw, dh) == (w, h) and decoded == rgba,
                  f"PNG unfilter filter={ftype} exact RGBA")

        # mixed filter per row + multiple IDAT chunks
        raw_mixed = make_filtered_scanlines(rgba, w, h, 4, lambda y: y % 5)
        comp = zlib.compress(raw_mixed, 9)
        mid = len(comp) // 2
        png_multi = (b"\x89PNG\r\n\x1a\n"
                     + png_chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                     + png_chunk(b"IDAT", comp[:mid])
                     + png_chunk(b"IDAT", comp[mid:])
                     + png_chunk(b"IEND", b""))
        _, _, dec_multi, _ = asset_import.decode_png_rgba(png_multi)
        check(dec_multi == rgba, "PNG mixed filters 0..4 + multiple IDAT")

        # grayscale (0) + gray+alpha (4) + palette (3, depth 8 and 4)
        gray = bytes((x * 37 + y * 29) & 255 for y in range(h) for x in range(w))
        raw = make_filtered_scanlines(gray, w, h, 1, 3)
        _, _, dec_gray, a_gray = asset_import.decode_png_rgba(
            assemble_png(w, h, 8, 0, raw))
        check(dec_gray == bytes(g for v in gray for g in (v, v, v, 255))
              and not a_gray, "PNG grayscale color type 0 -> RGBA")

        ga = bytearray()
        for i, v in enumerate(gray):
            ga += bytes((v, (i * 71) & 255))
        raw = make_filtered_scanlines(bytes(ga), w, h, 2, 4)
        _, _, dec_ga, a_ga = asset_import.decode_png_rgba(
            assemble_png(w, h, 8, 4, raw))
        check(dec_ga == bytes(v for i, v in enumerate(gray)
                              for v in (v, v, v, (i * 71) & 255)) and a_ga,
              "PNG gray+alpha color type 4 -> RGBA")

        palette = bytes((255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 0))
        trns = bytes((255, 128, 64, 0))
        idx8 = bytes((i % 4) for i in range(w * h))
        raw = make_filtered_scanlines(idx8, w, h, 1, 1)
        _, _, dec_pal, a_pal = asset_import.decode_png_rgba(
            assemble_png(w, h, 8, 3, raw,
                         extra_chunks=[(b"PLTE", palette), (b"tRNS", trns)]))
        exp_pal = b"".join(bytes((palette[(i % 4) * 3],
                                  palette[(i % 4) * 3 + 1],
                                  palette[(i % 4) * 3 + 2],
                                  trns[i % 4])) for i in range(w * h))
        check(dec_pal == exp_pal and a_pal,
              "PNG palette color type 3 (depth 8, PLTE+tRNS) -> RGBA")

        # 4-bit packed palette
        idx4 = bytes(((i % 4) << 4) | ((i + 1) % 4) for i in range(h * 2))
        # 4 packed pixels/row -> 2 raw scanline bytes/row (filter bpp = 1)
        raw = make_filtered_scanlines(idx4, 2, h, 1, 0)
        _, _, dec_pal4, _ = asset_import.decode_png_rgba(
            assemble_png(w, h, 4, 3, raw,
                         extra_chunks=[(b"PLTE", palette), (b"tRNS", trns)]))
        exp_pal4 = b"".join(bytes((palette[((i // 2) + i % 2) % 4 * 3],
                                   palette[((i // 2) + i % 2) % 4 * 3 + 1],
                                   palette[((i // 2) + i % 2) % 4 * 3 + 2],
                                   trns[((i // 2) + i % 2) % 4]))
                            for i in range(w * h))
        check(dec_pal4 == exp_pal4, "PNG palette depth 4 packed indices")

        # explicit 16-bit and interlace errors
        for name, data, needle in (
                ("16-bit", assemble_png(2, 2, 16, 2, b"\x00" * (2 * 7)), "16-bit"),
                ("interlaced", assemble_png(2, 2, 8, 6, b"\x00" * 10,
                                            interlace=1), "interlaced"),
                ("bad_crc", assemble_png(2, 2, 8, 6, b"\x00" * 10,
                                         corrupt_crc=True), "CRC"),
                ("bad_sig", b"not a png", "signature"),
                ("bad_zlib", (b"\x89PNG\r\n\x1a\n"
                              + png_chunk(b"IHDR", struct.pack(
                                  ">IIBBBBB", 2, 2, 8, 6, 0, 0, 0))
                              + png_chunk(b"IDAT", b"\xff\xff")
                              + png_chunk(b"IEND", b"")), "zlib")):
            try:
                asset_import.decode_png_rgba(data)
                check(False, f"decode rejects {name}")
            except asset_import.AssetImportError as exc:
                check(exc.code == 2 and needle in exc.message,
                      f"decode rejects {name} with code 2 / '{needle}' "
                      f"(got {exc.code}: {exc.message})")

        # ================================================================= #
        # 6. pack-texture: POT, mips, formats, resize, determinism, errors #
        # ================================================================= #
        png_dir = root / "png"
        png_dir.mkdir()
        (png_dir / "rgba.png").write_bytes(encode_png(8, 8, COLOR_RGBA,
                                                      (rgba * 16)[:8 * 8 * 4]))
        (png_dir / "rgb.png").write_bytes(encode_png(8, 8, COLOR_RGB,
                                                     (rgb * 16)[:8 * 8 * 3]))
        tex_a = root / "tex_a"
        tex_b = root / "tex_b"
        tex_report = root / "pack_report.json"
        r = run_tool(mtool, ["pack-texture", str(png_dir / "rgba.png"),
                             "--out", str(tex_a / "rgba.mttex"),
                             "--report", str(tex_report)])
        check(r.returncode == 0,
              f"pack RGBA png exit 0 (got {r.returncode}: {r.stderr[:300]})")
        blob_a = (tex_a / "rgba.mttex").read_bytes()
        ti = mtlvl_build._parse_mttex(blob_a, "tex://rgba.mttex")
        check(ti["width"] == 64 and ti["height"] == 64,
              f"auto POT fit clamps 8x8 -> 64x64 (got {ti['width']}x{ti['height']})")
        check(ti["format"] == 0 and ti["mip_count"] == 7,
              f"default rgba8 + full mip chain (got fmt={ti['format']} mips={ti['mip_count']})")
        check(bool(ti["flags"] & 4), "rgba8 with alpha sets flags bit2")
        rep = json.loads(tex_report.read_text(encoding="utf-8"))
        check(rep["source_size"] == [8, 8] and rep["output_size"] == [64, 64]
              and rep["parameters"]["resize"] == "box-area",
              "pack report records source/output size and resize rule")

        r = run_tool(mtool, ["pack-texture", str(png_dir / "rgba.png"),
                             "--out", str(tex_b / "rgba.mttex")])
        check(r.returncode == 0 and (tex_b / "rgba.mttex").read_bytes() == blob_a,
              "pack-texture determinism x2 byte-identical")

        # --no-mips, --size, rgb565, dxt1
        r = run_tool(mtool, ["pack-texture", str(png_dir / "rgb.png"),
                             "--out", str(tex_a / "nomips.mttex"),
                             "--no-mips"])
        check(r.returncode == 0 and
              mtlvl_build._parse_mttex((tex_a / "nomips.mttex").read_bytes(),
                                       "nomips")["mip_count"] == 1,
              "--no-mips produces 1 mip and passes _parse_mttex")
        r = run_tool(mtool, ["pack-texture", str(png_dir / "rgb.png"),
                             "--out", str(tex_a / "sized.mttex"),
                             "--size", "128", "--format", "rgb565"])
        check(r.returncode == 0 and
              (lambda i: i["width"] == 128 and i["height"] == 128
               and i["format"] == 1)(
                  mtlvl_build._parse_mttex((tex_a / "sized.mttex").read_bytes(),
                                           "sized")),
              "--size 128 + rgb565 passes _parse_mttex")
        r = run_tool(mtool, ["pack-texture", str(png_dir / "rgb.png"),
                             "--out", str(tex_a / "dxt1.mttex"),
                             "--format", "dxt1"])
        check(r.returncode == 0 and
              mtlvl_build._parse_mttex((tex_a / "dxt1.mttex").read_bytes(),
                                       "dxt1")["format"] == 2,
              "--format dxt1 passes _parse_mttex")

        # deterministic box downscale: 128x128 half-red/half-blue -> 64x64
        half = bytearray()
        for y in range(128):
            for x in range(128):
                half += (b"\xff\x00\x00\xff" if x < 64
                         else b"\x00\x00\xff\xff")
        (png_dir / "halves.png").write_bytes(
            encode_png(128, 128, COLOR_RGBA, bytes(half)))
        r = run_tool(mtool, ["pack-texture", str(png_dir / "halves.png"),
                             "--out", str(tex_a / "halves.mttex"),
                             "--size", "64", "--no-mips"])
        check(r.returncode == 0, "area resize 128->64 pack")
        hi = mtlvl_build._parse_mttex((tex_a / "halves.mttex").read_bytes(),
                                      "halves")
        # mip0 starts at offset 48; RGBA8 layout
        px0 = bytes(hi["data"][0:4])
        px_left = bytes(hi["data"][31 * 4:31 * 4 + 4])   # src [62,64) -> red
        px_right = bytes(hi["data"][32 * 4:32 * 4 + 4])  # src [64,66) -> blue
        check(px0 == b"\xff\x00\x00\xff"
              and px_left == b"\xff\x00\x00\xff"
              and px_right == b"\x00\x00\xff\xff",
              "box area downscale keeps red/blue halves at x=31/32 boundary "
              f"(got {px0},{px_left},{px_right})")

        bad_png = png_dir / "broken.png"
        bad_png.write_bytes(b"\x89PNG\r\n\x1a\n" + b"\x00" * 24)
        for name, path in (("broken", bad_png), ("missing", png_dir / "nope.png")):
            r = run_tool(mtool, ["pack-texture", str(path),
                                 "--out", str(tex_a / f"{name}.mttex")])
            check(r.returncode == 2 if name == "broken" else r.returncode == 3,
                  f"pack-texture {name} -> nonzero "
                  f"(got {r.returncode}: {r.stderr[:160]})")
        r = run_tool(mtool, ["pack-texture", str(png_dir / "rgb.png"),
                             "--out", str(tex_a / "badsize.mttex"),
                             "--size", "100"])
        check(r.returncode == 1, "--size 100 (non-POT) -> exit 1")

        # ================================================================= #
        # 7. End-to-end minimal level: import + pack + validate/compile/info #
        # ================================================================= #
        e2e = root / "e2e"
        e2e.mkdir()
        e2e_assets = e2e / "assets"
        write_text(e2e / "props.obj", """g crate
usemtl crate_mat
v -0.3 0 -0.3
v 0.3 0 -0.3
v 0.3 0.6 -0.3
v -0.3 0.6 -0.3
v -0.3 0 0.3
v 0.3 0 0.3
v 0.3 0.6 0.3
v -0.3 0.6 0.3
vt 0 0
vt 1 0
vt 1 1
vt 0 1
vn 0 0 -1
vn 0 0 1
vn 1 0 0
vn -1 0 0
vn 0 1 0
vn 0 -1 0
f 1/1/1 2/2/1 3/3/1 4/4/1
f 5/1/2 8/4/2 7/3/2 6/2/2
f 2/1/3 6/2/3 7/3/3 3/4/3
f 1/1/4 4/4/4 8/3/4 5/2/4
f 4/1/5 3/2/5 7/3/5 8/4/5
f 1/1/6 5/2/6 6/3/6 2/4/6
g sign
usemtl neon_mat
v 1.2 0.5 0
v 1.8 0.5 0
v 1.8 0.9 0
v 1.2 0.9 0
f -4/-4 -3/-3 -2/-2 -1/-1
""")
        write_text(e2e / "ground.obj", """g ground
v -12 0 -12
v -12 0 12
v 12 0 12
v 12 0 -12
vn 0 1 0
vt 0 0
vt 0 1
vt 1 1
vt 1 0
f 1/1/1 2/2/1 3/3/1 4/4/1
""")
        r = run_tool(mtool, ["import-mesh", str(e2e / "props.obj"),
                             "--asset-dir", str(e2e_assets),
                             "--name", "levels/e2e/props",
                             "--emit-fragment", str(e2e / "fragment.json")])
        check(r.returncode == 0, "e2e props import")
        r = run_tool(mtool, ["import-mesh", str(e2e / "ground.obj"),
                             "--asset-dir", str(e2e_assets),
                             "--name", "levels/e2e/ground",
                             "--vertex-format", "world"])
        check(r.returncode == 0, "e2e ground import (world format)")
        for fname, ctype, payload in (
                ("crate", COLOR_RGB, bytes([120, 80, 40]) * 16),
                ("neon", COLOR_RGBA, bytes([20, 255, 120, 255]) * 16),
                ("ground", COLOR_RGB, bytes([70, 70, 72]) * 16)):
            (e2e / f"{fname}.png").write_bytes(
                encode_png(4, 4, ctype, payload))
            r = run_tool(mtool, ["pack-texture", str(e2e / f"{fname}.png"),
                                 "--out", str(e2e_assets / f"levels/e2e/{fname}.mttex")])
            check(r.returncode == 0, f"e2e pack {fname}.png")

        level = {
            "format_version": "1.1",
            "meta": {
                "id": "e2e_import", "name": "E2E Import", "mode": "freestyle",
                "author": "dev-h", "license": "CC0-1.0", "difficulty": 2,
                "class": "5inch_freestyle",
                "created": "2026-12-31", "modified": "2026-12-31",
            },
            "world": {
                "bounds": {"min": [-30.0, -2.0, -30.0],
                           "max": [30.0, 40.0, 30.0]},
                "geometry_mode": "grid",
                "grid": {"cell_size_m": 20.0, "pvs_mode": "heightfield",
                         "pvs_eye_height_m": 1.5},
                "sky": {
                    "kind": "gradient",
                    "zenith_color": [0.1, 0.2, 0.4],
                    "horizon_color": [0.6, 0.58, 0.5],
                    "ground_color": [0.16, 0.14, 0.12],
                    "sun": {"direction": [-0.4, 0.8, 0.4],
                            "color": [1.0, 0.95, 0.85], "intensity": 2.0,
                            "angular_radius_deg": 0.8, "disc": True},
                    "clouds": {"coverage": 0.3, "scale": 1.2,
                               "speed_m_s": 2.0, "height_m": 900.0},
                    "stars": False,
                },
                "fog": {"mode": "exp2", "color": [0.58, 0.56, 0.52],
                        "start_m": 40.0, "end_m": 140.0, "density": 0.006,
                        "height_falloff": 0.25, "ground_z": 0.0},
                "ambient": {"color": [0.25, 0.27, 0.32], "intensity": 1.0},
                "lightmap": {"page_size": 512, "format": "rgb565",
                             "max_pages": 8, "default_luxels_per_meter": 6.0,
                             "overbright_scale": 2.0, "bounce": 1},
            },
            "static_geometry": [{
                "id": "sg_ground",
                "mesh": "mesh://levels/e2e/ground__ground.mtmesh",
                "material": {
                    "id": "mat://e2e/ground", "variant": "lightmap",
                    "diffuse": "tex://levels/e2e/ground.mttex",
                    "uv_scale": [4.0, 4.0],
                },
                "transform": {"position": [0.0, 0.0, 0.0]},
                "lightmap": {"mode": "bake"},
                "collision": "none", "flags": [],
            }],
            "props": [
                {
                    "id": "pr_crate",
                    "mesh": "mesh://levels/e2e/props__crate.mtmesh",
                    "material": {
                        "id": "mat://e2e/crate", "variant": "prop",
                        "diffuse": "tex://levels/e2e/crate.mttex",
                    },
                    "transform": {"position": [0.0, 0.0, 0.0],
                                  "rotation": [0.0, 0.0, 0.0, 1.0]},
                    "static": True, "shadow": "blob",
                },
                {
                    "id": "pr_sign",
                    "mesh": "mesh://levels/e2e/props__sign.mtmesh",
                    "material": {
                        "id": "mat://e2e/sign", "variant": "emissive",
                        "emissive": 2.5,
                        "diffuse": "tex://levels/e2e/neon.mttex",
                    },
                    "transform": {"position": [0.0, 0.0, 0.0],
                                  "rotation": [0.0, 0.0, 0.0, 1.0]},
                    "static": True, "shadow": "none",
                },
            ],
            "spawn_points": [{
                "id": "sp_0",
                "transform": {"position": [0.0, 2.0, 8.0],
                              "rotation": [0.0, 0.0, 0.0, 1.0]},
                "kind": "freestyle", "drone_class": "5inch_freestyle",
                "altitude_agl_m": 2.0, "clearance_check": True,
            }],
            "colliders": [{
                "id": "col_ground", "type": "box",
                "transform": {"position": [0.0, -0.5, 0.0]},
                "half_extents": [12.0, 0.5, 12.0],
                "material": {"friction": 0.85, "restitution": 0.1,
                             "surface": "concrete"},
                "flags": ["solid"],
            }],
            "gates": [], "checkpoints": [],
        }
        level_path = write_json(e2e / "level.json", level)
        r = run_tool(mtool, ["validate", str(level_path),
                             "--asset-dir", str(e2e_assets), "--json"])
        check(r.returncode == 0, f"e2e validate exit 0: {r.stderr[:400]}")
        try:
            issues = json.loads(r.stdout)
        except Exception:  # noqa: BLE001
            issues = []
        errs = [i for i in issues if i.get("severity") == "error"]
        check(not errs, f"e2e validate 0 errors (got {errs[:3]})")

        mtlvl_path = e2e / "e2e.mtlvl"
        r = run_tool(mtool, ["compile", str(level_path), "-o", str(mtlvl_path),
                             "--asset-dir", str(e2e_assets),
                             "--synthetic-lightmaps", "--force"])
        check(r.returncode == 0,
              f"e2e compile exit 0: {r.stdout[-300:]} {r.stderr[-400:]}")

        r = run_tool(mtool, ["info", str(mtlvl_path), "--json"])
        check(r.returncode == 0, "e2e info --json exit 0")
        if r.returncode == 0:
            info = json.loads(r.stdout)
            check(info["mesh_count"] == 3 and info["texture_count"] == 3
                  and info["lightmap_count"] == 1 and info["tri_count"] == 16,
                  f"e2e info counts mesh=3 tex=3 lm=1 tris=16 "
                  f"(got {info['mesh_count']}/{info['texture_count']}/"
                  f"{info['lightmap_count']}/{info['tri_count']})")
            check(all(info["checks"].values()),
                  "e2e .mtlvl header/content hashes OK")
            check(info["content_hash"].startswith("0x")
                  and info["file_hash"].startswith("0x")
                  and len(info["content_hash"]) == 18,
                  "e2e info exposes content_hash and file_hash")

        if args.c_checker and Path(args.c_checker).is_file():
            r = subprocess.run([str(args.c_checker), "--check",
                                str(mtlvl_path)], capture_output=True,
                               text=True, encoding="utf-8", errors="replace")
            check(r.returncode == 0 and "check: OK" in r.stdout,
                  f"C loader --check accepts e2e .mtlvl "
                  f"(got {r.returncode}: {r.stdout[-200:]} {r.stderr[-200:]})")
        else:
            print("SKIP: C loader --check (no --c-checker provided)")

        print(f"checks={checks} fails={fails}")
        return 0 if fails == 0 else 1
    finally:
        if not args.workdir:
            shutil.rmtree(root, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
