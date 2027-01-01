#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""build_cc0_assets.py - rebuild bando_v2 CC0 .mtmesh/.mttex from neutral sources.

T-005a-nemotron-new-levels.

The committed source of truth for the imported CC0 library is the neutral
Wavefront/PNG content under::

    levels/bando_v2/src/cc0/<asset_id>/<asset_id>.obj
    levels/bando_v2/src/cc0/<asset_id>/*.png
    levels/bando_v2/src/cc0/<asset_id>/asset.json

This script is the *offline* rebuild step.  It does NOT need Blender and does
NOT download anything: the heavy one-time conversion (glTF/GLB/FBX -> decimated
OBJ + 512 px PNG) is performed by ``src/cc0/blender_convert.py`` (run inside
headless Blender) and the per-asset ``convert.py`` wrappers.  CI/level builds
only need the OBJ/PNG files and this script.

For every ``src/cc0/*/*.obj`` it runs::

    python tools/mtool.py import-mesh <obj> \\
        --asset-dir <ASSET_DIR> \\
        --name levels/bando_v2/cc0/<asset_id>/<obj_stem> \\
        --axes blender --vertex-format prop --force

The committed OBJ files are in the *native Blender* frame (Z up, -Y forward;
the Blender OBJ exporter is invoked with forward=+Y/up=Z so coordinates are
unchanged).  ``--axes blender`` applies the single documented proper-rotation
matrix to the project canonical frame (Y up, -Z forward); see
``docs/handoff/asset_import.md`` and ADR-001.

For every ``src/cc0/*/*.png`` it runs ``pack-texture`` into the matching
``levels/bando_v2/cc0/<asset_id>/`` directory of the asset root.

The generated ``.mtmesh``/``.mttex``/``.import.json`` trees are byte
deterministic for a fixed source tree and tool version; run the script twice
into two different asset directories and compare the ``.mtmesh``/``.mttex``
files to verify.

Usage:
    python levels/bando_v2/build_cc0_assets.py --asset-dir <DIR> [--force]
                                               [--texture-format rgba8]
                                               [--report PATH]
"""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path

SCRIPT = Path(__file__).resolve()
BANDO_DIR = SCRIPT.parent                      # levels/bando_v2
LEVELS_DIR = BANDO_DIR.parent                 # levels
REPO_ROOT = LEVELS_DIR.parent                  # repository root
CC0_SRC = BANDO_DIR / "src" / "cc0"
MTOOL = REPO_ROOT / "tools" / "mtool.py"
ASSET_PREFIX = "levels/bando_v2/cc0"

# mtool import-mesh chunks at 20 000 tris / 60 000 vertices; our assets are
# decimated well below that, but keep the constant for the summary.
MESH_LIMIT_TRIS = 20000


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for block in iter(lambda: fh.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def run_mtool(args, cwd: Path) -> None:
    cmd = [sys.executable, str(MTOOL)] + args
    proc = subprocess.run(cmd, cwd=str(cwd), capture_output=True, text=True,
                          encoding="utf-8", errors="replace")
    if proc.returncode != 0:
        sys.stderr.write(proc.stdout or "")
        sys.stderr.write(proc.stderr or "")
        raise SystemExit(
            f"build_cc0_assets: mtool failed ({proc.returncode}): "
            f"{' '.join(args[:2])}")
    # keep the console output concise: forward only OK/manifest lines
    for line in (proc.stdout or "").splitlines():
        if line.startswith(("import-mesh: OK", "import-mesh: manifest",
                            "pack-texture: OK")):
            print(line)


def discover():
    objs = sorted(CC0_SRC.glob("*/*.obj"))
    pngs = sorted(CC0_SRC.glob("*/*.png"))
    if not objs:
        raise SystemExit(f"build_cc0_assets: no OBJ files under {CC0_SRC}")
    return objs, pngs


def rel_posix(path: Path) -> str:
    return path.relative_to(REPO_ROOT).as_posix()


def build(asset_dir: Path, texture_format: str, do_force: bool,
          report_path: Path | None) -> dict:
    if not MTOOL.exists():
        raise SystemExit(f"build_cc0_assets: cannot find {MTOOL}")
    objs, pngs = discover()
    asset_dir = asset_dir.resolve()
    asset_dir.mkdir(parents=True, exist_ok=True)

    force_flag = ["--force"] if do_force else []
    mesh_jobs = []
    tex_jobs = []

    print(f"build_cc0_assets: repo={REPO_ROOT}")
    print(f"build_cc0_assets: source={CC0_SRC}")
    print(f"build_cc0_assets: asset-dir={asset_dir}")
    print(f"build_cc0_assets: {len(objs)} OBJ, {len(pngs)} PNG")

    # ---- meshes --------------------------------------------------------- #
    for obj in objs:
        asset_id = obj.parent.name
        stem = obj.stem
        name = f"{ASSET_PREFIX}/{asset_id}/{stem}"
        args = ["import-mesh", rel_posix(obj),
                "--asset-dir", str(asset_dir),
                "--name", name,
                "--axes", "blender",
                "--vertex-format", "prop"] + force_flag
        run_mtool(args, REPO_ROOT)
        mesh_jobs.append((asset_id, stem, name))

    # ---- textures ------------------------------------------------------- #
    for png in pngs:
        asset_id = png.parent.name
        stem = png.stem
        out_rel = f"{ASSET_PREFIX}/{asset_id}/{stem}.mttex"
        out_path = asset_dir / Path(*out_rel.split("/"))
        args = ["pack-texture", rel_posix(png),
                "--out", str(out_path),
                "--format", texture_format] + force_flag
        run_mtool(args, REPO_ROOT)
        tex_jobs.append((asset_id, stem, out_rel))

    # ---- aggregate import manifests ------------------------------------- #
    # Each OBJ produced <name>.import.json next to its .mtmesh files.
    manifests = sorted(asset_dir.glob(f"{ASSET_PREFIX}/**/*.import.json"))
    assets_summary = {}
    total_tris = 0
    total_verts = 0
    total_mesh_files = 0
    for mf in manifests:
        data = json.loads(mf.read_text(encoding="utf-8"))
        name = data["parameters"]["name"]
        asset_id = name.split("/")[3] if name.startswith(ASSET_PREFIX + "/") else "?"
        tris = int(data.get("total_triangles", 0))
        verts = int(data.get("total_vertices", 0))
        total_tris += tris
        total_verts += verts
        total_mesh_files += int(data.get("file_count", 0))
        entry = assets_summary.setdefault(asset_id, {
            "asset_id": asset_id, "triangles": 0, "vertices": 0,
            "mesh_files": 0, "parts": []})
        entry["triangles"] += tris
        entry["vertices"] += verts
        entry["mesh_files"] += int(data.get("file_count", 0))
        for p in data.get("parts", []):
            entry["parts"].append({
                "file": p["file"], "ref": p["ref"],
                "part": p["part"], "material": p.get("material"),
                "triangles": p["triangles"], "vertices": p["vertex_count"],
                "aabb_min": p["aabb_min"], "aabb_max": p["aabb_max"],
            })

    mttex_files = sorted(asset_dir.glob(f"{ASSET_PREFIX}/**/*.mttex"))
    mtmesh_files = sorted(asset_dir.glob(f"{ASSET_PREFIX}/**/*.mtmesh"))

    summary = {
        "schema": "bv_cc0_build-1.0",
        "asset_dir": str(asset_dir),
        "obj_count": len(objs),
        "png_count": len(pngs),
        "mesh_file_count": len(mtmesh_files),
        "texture_file_count": len(mttex_files),
        "total_triangles": total_tris,
        "total_vertices": total_verts,
        "triangle_budget": 55000,
        "within_triangle_budget": total_tris <= 55000,
        "assets": [assets_summary[k] for k in sorted(assets_summary)],
        "textures": [
            {"asset_id": a, "stem": s,
             "ref": f"tex://{r}"} for (a, s, r) in tex_jobs
        ],
    }

    print("\n=== CC0 build summary ===")
    for a in summary["assets"]:
        print(f"  {a['asset_id']:<28} tris={a['triangles']:>6} "
              f"verts={a['vertices']:>6} parts={len(a['parts'])}")
    print(f"  {'TOTAL':<28} tris={total_tris:>6} verts={total_verts:>6} "
          f"meshes={len(mtmesh_files)} textures={len(mttex_files)}")
    if total_tris > 55000:
        print("  WARNING: CC0 triangle total exceeds 55000 budget!",
              file=sys.stderr)

    if report_path is not None:
        report_path = report_path.resolve()
        report_path.parent.mkdir(parents=True, exist_ok=True)
        report_path.write_text(
            json.dumps(summary, ensure_ascii=False, indent=2, sort_keys=True)
            + "\n", encoding="utf-8")
        print(f"report -> {report_path}")

    # Hard validation: every OBJ must have produced at least one mtmesh.
    if len(mtmesh_files) < len(objs):
        raise SystemExit(
            f"build_cc0_assets: only {len(mtmesh_files)} mtmesh for "
            f"{len(objs)} OBJ inputs")
    return summary


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(
        description="Rebuild bando_v2 CC0 .mtmesh/.mttex from src/cc0 OBJ/PNG.")
    ap.add_argument("--asset-dir", required=True,
                    help="output asset root (contains levels/... tree)")
    ap.add_argument("--texture-format", default="rgba8",
                    choices=("rgba8", "rgb565", "dxt1"))
    ap.add_argument("--no-force", dest="force", action="store_false",
                    help="do not overwrite existing outputs")
    ap.set_defaults(force=True)
    ap.add_argument("--report", default=None,
                    help="optional JSON summary output path")
    args = ap.parse_args(argv)
    build(Path(args.asset_dir), args.texture_format, args.force,
          Path(args.report) if args.report else None)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
