#!/usr/bin/env python3
"""build_custom_assets.py - rebuild bando_v2 custom .mtmesh from OBJ sources.

T-005b-nemotron-new-levels.

This is the deterministic OBJ -> .mtmesh step for the original procedural
models in ``levels/bando_v2/src/custom/<id>/``.  It does NOT run Blender: the
committed neutral sources are the ``<id>.obj`` files produced by the
``build_<id>.py`` Blender scripts in each asset folder.

For every ``src/custom/<id>/<id>.obj`` it runs the T-001 importer with the
fixed project contract::

    python tools/mtool.py import-mesh <id>.obj \
        --asset-dir <DIR> --name levels/bando_v2/custom/<id> \
        --axes blender --vertex-format prop --force

It then verifies:
  * every imported part is within the 60000-vertex .mtmesh v1 limit;
  * the combined triangle count is within the T-005b 45000 tri budget;
  * each ``asset.json`` tri/part summary matches the import manifest.

Two runs into different asset dirs produce byte-identical ``.mtmesh`` files
(the importer is deterministic and this script passes stable relative source
paths).

Usage:
    python levels/bando_v2/build_custom_assets.py --asset-dir <DIR>
    python levels/bando_v2/build_custom_assets.py --asset-dir <DIR> \
        --json-out report.json
"""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path

SCRIPT = Path(__file__).resolve()
LEVEL_DIR = SCRIPT.parent                 # levels/bando_v2
REPO_ROOT = SCRIPT.parents[2]             # repo root
CUSTOM_DIR = LEVEL_DIR / "src" / "custom"
MTOOL = REPO_ROOT / "tools" / "mtool.py"

IMPORT_NAME_PREFIX = "levels/bando_v2/custom"
TOTAL_TRI_BUDGET = 45000
PART_VERT_LIMIT = 60000


def discover_assets():
    """Return [(asset_id, obj_path)] sorted by id for stable processing."""
    if not CUSTOM_DIR.is_dir():
        raise SystemExit(f"custom source dir not found: {CUSTOM_DIR}")
    assets = []
    for obj_path in sorted(CUSTOM_DIR.glob("*/*.obj")):
        asset_id = obj_path.parent.name
        if obj_path.stem != asset_id:
            # The contract is <id>/<id>.obj; do not silently import odd files.
            raise SystemExit(
                f"OBJ stem {obj_path.stem!r} does not match folder id "
                f"{asset_id!r}: {obj_path}"
            )
        assets.append((asset_id, obj_path))
    return assets


def run_import(asset_id: str, obj_path: Path, asset_dir: Path) -> dict:
    rel_obj = obj_path.relative_to(REPO_ROOT).as_posix()
    name = f"{IMPORT_NAME_PREFIX}/{asset_id}"
    cmd = [
        sys.executable, str(MTOOL), "import-mesh", rel_obj,
        "--asset-dir", str(asset_dir),
        "--name", name,
        "--axes", "blender",
        "--vertex-format", "prop",
        "--force",
    ]
    proc = subprocess.run(
        cmd, cwd=str(REPO_ROOT), capture_output=True, text=True,
        encoding="utf-8", errors="replace",
    )
    if proc.returncode != 0:
        sys.stderr.write(proc.stdout)
        sys.stderr.write(proc.stderr)
        raise SystemExit(f"import-mesh failed for {asset_id} (rc={proc.returncode})")
    manifest_path = asset_dir / f"{name}.import.json"
    if not manifest_path.is_file():
        raise SystemExit(f"missing import manifest: {manifest_path}")
    return json.loads(manifest_path.read_text(encoding="utf-8"))


def load_asset_json(asset_id: str) -> dict:
    path = CUSTOM_DIR / asset_id / "asset.json"
    if not path.is_file():
        raise SystemExit(f"missing asset.json for {asset_id}: {path}")
    return json.loads(path.read_text(encoding="utf-8"))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--asset-dir", required=True,
                    help="Output root for .mtmesh files (e.g. a temp dir or "
                         "the level asset directory).")
    ap.add_argument("--json-out", default=None,
                    help="Optional path for a machine-readable rebuild report.")
    args = ap.parse_args()

    asset_dir = Path(args.asset_dir).resolve()
    asset_dir.mkdir(parents=True, exist_ok=True)

    assets = discover_assets()
    if not assets:
        raise SystemExit(f"no <id>/<id>.obj assets found under {CUSTOM_DIR}")

    report_assets = []
    grand_tris = 0
    grand_parts = 0
    errors = []

    for asset_id, obj_path in assets:
        manifest = run_import(asset_id, obj_path, asset_dir)
        asset_json = load_asset_json(asset_id)

        tris = int(manifest["total_triangles"])
        verts = int(manifest["total_vertices"])
        parts = manifest["parts"]
        grand_tris += tris
        grand_parts += len(parts)

        # Per-part hard limit (chunks would be __cK; our parts are tiny).
        for rec in parts:
            if int(rec["vertex_count"]) > PART_VERT_LIMIT:
                errors.append(
                    f"{asset_id}/{rec['part']}: {rec['vertex_count']} verts "
                    f"> {PART_VERT_LIMIT}"
                )

        # asset.json consistency.
        json_tris = int(asset_json.get("tris", -1))
        if json_tris != tris:
            errors.append(
                f"{asset_id}: asset.json tris={json_tris} but import "
                f"manifest total_triangles={tris}"
            )
        json_parts = list(asset_json.get("parts", []))
        manifest_parts = sorted({r["part"] for r in parts})
        if sorted(json_parts) != manifest_parts:
            errors.append(
                f"{asset_id}: asset.json parts {sorted(json_parts)} != "
                f"import parts {manifest_parts}"
            )

        report_assets.append({
            "id": asset_id,
            "obj": obj_path.relative_to(REPO_ROOT).as_posix(),
            "triangles": tris,
            "vertices": verts,
            "part_count": len(manifest_parts),
            "parts": manifest_parts,
            "source_sha256": manifest["source_sha256"],
        })
        print(f"[custom-assets] {asset_id:24s} tris={tris:5d} "
              f"parts={len(manifest_parts):2d} verts={verts:6d}")

    if grand_tris > TOTAL_TRI_BUDGET:
        errors.append(
            f"combined custom model triangles {grand_tris} exceed budget "
            f"{TOTAL_TRI_BUDGET}"
        )

    report = {
        "schema": "bv_custom_asset_build-1.0",
        "asset_dir": str(asset_dir),
        "asset_count": len(assets),
        "total_triangles": grand_tris,
        "total_parts": grand_parts,
        "tri_budget": TOTAL_TRI_BUDGET,
        "budget_ok": grand_tris <= TOTAL_TRI_BUDGET,
        "assets": report_assets,
        "errors": errors,
    }

    if args.json_out:
        out = Path(args.json_out)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n",
                       encoding="utf-8", newline="\n")

    print(f"[custom-assets] TOTAL tris={grand_tris} parts={grand_parts} "
          f"budget={TOTAL_TRI_BUDGET} -> "
          f"{'OK' if not errors else 'FAIL'}")
    if errors:
        for e in errors:
            print(f"[custom-assets] ERROR: {e}", file=sys.stderr)
        return 1

    # Deterministic content hash of every produced .mtmesh (relative path +
    # bytes), useful for the two-run byte-identity check.
    mesh_files = sorted((asset_dir / IMPORT_NAME_PREFIX).rglob("*.mtmesh"))
    digest = hashlib.sha256()
    for mf in mesh_files:
        rel = mf.relative_to(asset_dir).as_posix()
        digest.update(rel.encode("utf-8"))
        digest.update(b"\0")
        digest.update(mf.read_bytes())
        digest.update(b"\0")
    print(f"[custom-assets] mtmesh files={len(mesh_files)} "
          f"tree_sha256={digest.hexdigest()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
