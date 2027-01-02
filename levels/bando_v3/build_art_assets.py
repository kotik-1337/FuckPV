#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""build_art_assets.py - T-011 base merged world-space art mesh builder for bando_v3.

Reads the base layout from ``bv3_art.py`` (perimeter steppe terrain ring with
material ``steppe``; T-012 extends), writes one deterministic world-space OBJ
per ``(zone_mesh, material)`` bucket and imports it with
``mtool import-mesh --vertex-format world --axes canonical`` into
``<asset-dir>/levels/bando_v3/art/<bucket>__art.mtmesh``.

Run after build_cc0_assets.py / build_custom_assets.py / build_textures.py
into the same asset root.

Usage:
    python levels/bando_v3/build_art_assets.py --asset-dir <DIR> [--json-out P]
"""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO_ROOT = HERE.parents[1]
MTOOL = REPO_ROOT / "tools" / "mtool.py"
_TOOLS = REPO_ROOT / "tools"
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))
if str(_TOOLS) not in sys.path:
    sys.path.insert(0, str(_TOOLS))

import bv3_art_base as B          # noqa: E402
import bv3_art                    # noqa: E402
import bv3_ground as G            # noqa: E402

MAX_TRIS_PER_PART = 20000


def write_bake_pad(asset_dir: Path) -> tuple:
    """Write the organic baked concrete apron (boiler front) mesh.

    T-017 review: replaces the old 36x10 axis-aligned terrain gen-mesh.
    Flat fan polygon with ragged outline, raised BAKE_PAD_Y above the flat
    terrain, tile UV0 and a planar [0,1] uv1 chart required by bake-lightmaps.
    """
    from mtgen.meshlib import MeshBuilder, write_mtmesh
    ring = G.bake_pad_ring(56)
    xs = [p[0] for p in ring]
    zs = [p[1] for p in ring]
    x0, x1 = min(xs), max(xs)
    z0, z1 = min(zs), max(zs)
    y = G.BAKE_PAD_Y
    cx = sum(xs) / float(len(xs))
    cz = sum(zs) / float(len(zs))
    tile = 8.0

    def uv1(x, z):
        return ((x - x0) / (x1 - x0), (z - z0) / (z1 - z0))

    b = MeshBuilder(vertex_format=0)
    nrm = (0.0, 1.0, 0.0)
    ca = 15 << 4
    cidx = b.add_vertex((cx, y, cz), nrm, (cx / tile, cz / tile),
                        uv1(cx, cz), ca=ca)
    ridx = []
    for (x, z) in ring:
        ridx.append(b.add_vertex((x, y, z), nrm, (x / tile, z / tile),
                                 uv1(x, z), ca=ca))
    n = len(ridx)
    for i in range(n):
        x1p, z1p = ring[i]
        x2p, z2p = ring[(i + 1) % n]
        ny = (z1p - cz) * (x2p - cx) - (x1p - cx) * (z2p - cz)
        if ny >= 0.0:
            b.add_tri_idx(cidx, ridx[i], ridx[(i + 1) % n])
        else:
            b.add_tri_idx(cidx, ridx[(i + 1) % n], ridx[i])
    blob, info = write_mtmesh(b, lod_count=1)
    out_dir = asset_dir / "levels" / "bando_v3" / "ground"
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "pad0.mtmesh").write_bytes(blob)
    return info, len(ring)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--asset-dir", required=True)
    ap.add_argument("--json-out", default=None)
    args = ap.parse_args(argv)
    asset_dir = Path(args.asset_dir).resolve()
    asset_dir.mkdir(parents=True, exist_ok=True)
    src_dir = asset_dir / "_art_src"
    src_dir.mkdir(parents=True, exist_ok=True)
    for old in src_dir.glob("*.obj"):
        old.unlink()

    g = bv3_art.build_geo()
    buckets = sorted(k for k, v in g.buckets.items() if v)
    errors = []
    mesh_files = []
    total_tris = 0
    for mesh, mat_key in buckets:
        tris = g.buckets[(mesh, mat_key)]
        name_tok = B.bucket_name(mesh, mat_key)
        if len(tris) > MAX_TRIS_PER_PART:
            errors.append("%s: %d tris > %d (split the bucket)" %
                          (name_tok, len(tris), MAX_TRIS_PER_PART))
            continue
        total_tris += len(tris)
        obj_path = src_dir / (name_tok + ".obj")
        # T-019: alpha-tested (masked, class 2) materials are drawn by
        # alpha_test.glsl, which reads a_color (RGBA) as baked irradiance.
        # World-format vertices only carry a 1-byte luminance `ca`, which the
        # shader interprets as R=ca, G=B=0 (pink/red decals).  Import all
        # masked buckets as prop-format vertices with a white RGBA colour.
        masked = B.MAT_SPECS.get(mat_key, {}).get("variant") == "masked"
        vfmt = "prop" if masked else "world"
        ca_fn = None
        if not masked:
            ca_fn = ((lambda pos: bv3_art.steppe_ca(pos[0], pos[2]))
                     if mat_key == "steppe" else None)
        nrm_fn = ((lambda pos: bv3_art.steppe_normal(pos[0], pos[2]))
                  if mat_key == "steppe" else None)
        if not masked and mat_key.startswith("gv_"):
            import bv3_ground as _G
            ca_fn = lambda pos: _G.ca(pos[0], pos[2])
            nrm_fn = lambda pos: _G.normal(pos[0], pos[2])
        obj_path.write_text(B.obj_bytes(g, mesh, mat_key, ca_fn=ca_fn,
                                        nrm_fn=nrm_fn),
                            encoding="utf-8", newline="\n")
        name = "levels/bando_v3/art/" + name_tok
        cmd = [sys.executable, str(MTOOL), "import-mesh", str(obj_path),
               "--asset-dir", str(asset_dir), "--name", name,
               "--axes", "canonical", "--vertex-format", vfmt, "--force"]
        proc = subprocess.run(cmd, capture_output=True, text=True,
                              encoding="utf-8", errors="replace")
        if proc.returncode != 0:
            sys.stderr.write(proc.stdout or "")
            sys.stderr.write(proc.stderr or "")
            errors.append("%s: import-mesh rc=%d" % (name_tok, proc.returncode))
            continue
        mf_path = asset_dir / ("levels/bando_v3/art/" + name_tok +
                               ".import.json")
        if not mf_path.is_file():
            errors.append("%s: missing import manifest" % name_tok)
            continue
        mf = json.loads(mf_path.read_text(encoding="utf-8"))
        ref = mf["parts"][0]["ref"]
        mesh_files.append({
            "bucket": name_tok, "material": mat_key, "ref": ref,
            "file": mf["parts"][0]["file"],
            "triangles": int(mf["total_triangles"]),
            "vertices": int(mf["total_vertices"]),
            "parts": len(mf["parts"]),
            "vertex_format": mf.get("vertex_format", vfmt),
        })
        if len(mf["parts"]) != 1:
            errors.append("%s: expected 1 part, got %d" %
                          (name_tok, len(mf["parts"])))
        print("[art] %-34s tris=%6d verts=%7d" %
              (name_tok, int(mf["total_triangles"]),
               int(mf["total_vertices"])))

    pad_info, pad_verts = write_bake_pad(asset_dir)
    print("[art] ground_pad0 (organic baked apron) verts=%d tris=%d" %
          (pad_verts + 1, pad_verts))

    summary = {
        "schema": "bv3_art_build-1.0",
        "asset_dir": str(asset_dir),
        "bucket_count": len(buckets),
        "total_triangles": total_tris,
        "buckets": mesh_files,
        "errors": errors,
    }
    if args.json_out:
        out = Path(args.json_out)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(json.dumps(summary, indent=2, sort_keys=True) + "\n",
                       encoding="utf-8", newline="\n")
    digest = hashlib.sha256()
    for mf in mesh_files:
        p = asset_dir / mf["file"]
        digest.update(mf["file"].encode("utf-8"))
        digest.update(b"\0")
        digest.update(p.read_bytes())
        digest.update(b"\0")
    print("[art] buckets=%d tris=%d mtmesh=%d tree_sha256=%s" %
          (len(buckets), total_tris, len(mesh_files), digest.hexdigest()))
    if errors:
        for e in errors:
            print("[art] ERROR: " + e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
