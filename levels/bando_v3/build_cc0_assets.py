#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""build_cc0_assets.py - rebuild bando_v3 CC0 .mtmesh/.mttex from neutral sources.

T-011-nemotron-new-levels.  Reuses 30 CC0 models copied from the archived
bando_v2 source tree (see src/cc0/ATTRIBUTION.md and asset_manifest.json).
Committed neutral sources live in ``src/cc0/<asset_id>/<asset_id>.obj`` +
``*.png`` + ``asset.json`` in the native Blender frame (Z-up, -Y forward), so
they are imported with ``--axes blender`` exactly like bando_v2.

Outputs into ``--asset-dir``:
  levels/bando_v3/cc0/<asset_id>/<asset_id>__<part>.mtmesh (+ <name>.import.json)
  levels/bando_v3/cc0/<asset_id>/<stem>.mttex (via pack-texture)

No Blender, no downloads, stdlib only; deterministic.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path

SCRIPT = Path(__file__).resolve()
BANDO_DIR = SCRIPT.parent                      # levels/bando_v3
LEVELS_DIR = BANDO_DIR.parent                 # levels
REPO_ROOT = LEVELS_DIR.parent                  # repository root
CC0_SRC = BANDO_DIR / "src" / "cc0"
MTOOL = REPO_ROOT / "tools" / "mtool.py"
ASSET_PREFIX = "levels/bando_v3/cc0"
TRI_BUDGET = 50000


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

    manifests = sorted(asset_dir.glob(f"{ASSET_PREFIX}/**/*.import.json"))
    assets_summary = {}
    total_tris = 0
    total_verts = 0
    for mf in manifests:
        data = json.loads(mf.read_text(encoding="utf-8"))
        name = data["parameters"]["name"]
        asset_id = name.split("/")[3] if name.startswith(ASSET_PREFIX + "/") else "?"
        tris = int(data.get("total_triangles", 0))
        verts = int(data.get("total_vertices", 0))
        total_tris += tris
        total_verts += verts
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
        "schema": "bv3_cc0_build-1.0",
        "asset_dir": str(asset_dir),
        "obj_count": len(objs),
        "png_count": len(pngs),
        "mesh_file_count": len(mtmesh_files),
        "texture_file_count": len(mttex_files),
        "total_triangles": total_tris,
        "total_vertices": total_verts,
        "triangle_budget": TRI_BUDGET,
        "within_triangle_budget": total_tris <= TRI_BUDGET,
        "assets": [assets_summary[k] for k in sorted(assets_summary)],
        "textures": [
            {"asset_id": a, "stem": s, "ref": f"tex://{r}"}
            for (a, s, r) in tex_jobs
        ],
    }
    print("\n=== CC0 build summary ===")
    for a in summary["assets"]:
        print(f"  {a['asset_id']:<28} tris={a['triangles']:>6} "
              f"verts={a['vertices']:>6} parts={len(a['parts'])}")
    print(f"  {'TOTAL':<28} tris={total_tris:>6} verts={total_verts:>6} "
          f"meshes={len(mtmesh_files)} textures={len(mttex_files)}")
    if total_tris > TRI_BUDGET:
        print("  WARNING: CC0 triangle total exceeds budget!", file=sys.stderr)
    if report_path is not None:
        report_path = report_path.resolve()
        report_path.parent.mkdir(parents=True, exist_ok=True)
        report_path.write_text(
            json.dumps(summary, ensure_ascii=False, indent=2, sort_keys=True)
            + "\n", encoding="utf-8")
        print(f"report -> {report_path}")
    if len(mtmesh_files) < len(objs):
        raise SystemExit(
            f"build_cc0_assets: only {len(mtmesh_files)} mtmesh for "
            f"{len(objs)} OBJ inputs")
    return summary


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(
        description="Rebuild bando_v3 CC0 .mtmesh/.mttex from src/cc0 OBJ/PNG.")
    ap.add_argument("--asset-dir", required=True)
    ap.add_argument("--texture-format", default="rgba8",
                    choices=("rgba8", "rgb565", "dxt1"))
    ap.add_argument("--no-force", dest="force", action="store_false")
    ap.set_defaults(force=True)
    ap.add_argument("--report", default=None)
    args = ap.parse_args(argv)
    build(Path(args.asset_dir), args.texture_format, args.force,
          Path(args.report) if args.report else None)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
