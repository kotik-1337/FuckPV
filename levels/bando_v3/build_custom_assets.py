#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""build_custom_assets.py - rebuild bando_v3 custom .mtmesh from neutral sources.

T-011-nemotron-new-levels.  Handles two source conventions:

* **new Blender-skill assets** (``bv3_*``): committed neutral exports from
  ``tools/blender/export_scene.py`` (per-(group, material) canonical OBJ parts
  + ``manifest.json`` + ``asset.json``).  All part OBJs are merged
  deterministically into one canonical OBJ (``_custom_src/<id>.obj`` under
  the asset dir) and imported once with ``--axes canonical --vertex-format
  prop`` -> ``mesh://levels/bando_v3/custom/<id>__<part>.mtmesh``.
* **legacy bando_v2 custom models** copied as-is (``bv_glow_cross_unit``,
  ``bv_light_mast``, ``bv_gantry_crane``): single raw Blender-frame
  ``<id>/<id>.obj`` imported with ``--axes blender`` (same convention as
  bando_v2) -> same ``levels/bando_v3/custom/<id>__<part>.mtmesh`` naming.

No Blender is required.  Verifies per-part vertex limits, asset.json tri/part
consistency, and a combined triangle budget of 130000 (T-010: new models
~101k + legacy ~2k, level budget 220-280k total).  Deterministic: two runs
into different asset dirs give byte-identical .mtmesh files.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path

SCRIPT = Path(__file__).resolve()
LEVEL_DIR = SCRIPT.parent                 # levels/bando_v3
REPO_ROOT = LEVEL_DIR.parents[1]           # repo root
CUSTOM_DIR = LEVEL_DIR / "src" / "custom"
MTOOL = REPO_ROOT / "tools" / "mtool.py"

IMPORT_NAME_PREFIX = "levels/bando_v3/custom"
TOTAL_TRI_BUDGET = 130000
PART_VERT_LIMIT = 60000


def discover_assets():
    """Return [(asset_id, kind, payload)] sorted by id."""
    assets = []
    for d in sorted(CUSTOM_DIR.iterdir()):
        if not d.is_dir():
            continue
        manifest = d / "manifest.json"
        legacy_obj = d / (d.name + ".obj")
        if manifest.is_file():
            assets.append((d.name, "skill", manifest))
        elif legacy_obj.is_file():
            assets.append((d.name, "legacy", legacy_obj))
    return assets


def merge_skill_parts(asset_id: str, manifest_path: Path, out_obj: Path) -> dict:
    """Concatenate canonical per-part OBJs into one deterministic OBJ."""
    folder = manifest_path.parent
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    parts = sorted(manifest["parts"], key=lambda p: p["obj"])
    lines = ["# bando_v3 merged neutral source (from export_scene.py parts)",
             "o " + asset_id]
    v_off = vt_off = vn_off = 0
    for p in parts:
        src = folder / p["obj"]
        if not src.is_file():
            raise SystemExit(f"missing part OBJ: {src}")
        cur_group = None
        cur_mat = None
        for raw in src.read_text(encoding="utf-8").splitlines():
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            if line.startswith("mtllib ") or line.startswith("o "):
                continue
            if line.startswith("v "):
                lines.append(line)
            elif line.startswith("vt "):
                lines.append(line)
            elif line.startswith("vn "):
                lines.append(line)
            elif line.startswith("g "):
                cur_group = line[2:].strip()
                lines.append("g " + cur_group)
            elif line.startswith("usemtl "):
                cur_mat = line[7:].strip()
                lines.append("usemtl " + cur_mat)
            elif line.startswith("f "):
                toks = []
                for tok in line[2:].split():
                    bits = tok.split("/")
                    v = int(bits[0]) + v_off
                    if len(bits) > 1 and bits[1]:
                        vt = int(bits[1]) + vt_off
                    else:
                        vt = None
                    if len(bits) > 2 and bits[2]:
                        vn = int(bits[2]) + vn_off
                    else:
                        vn = None
                    t = str(v)
                    if vt is not None or vn is not None:
                        t += "/" + (str(vt) if vt is not None else "")
                    if vn is not None:
                        t += "/" + str(vn)
                    toks.append(t)
                lines.append("f " + " ".join(toks))
        # advance offsets by counts in this part
        n_v = n_vt = n_vn = 0
        for raw in src.read_text(encoding="utf-8").splitlines():
            if raw.startswith("v "):
                n_v += 1
            elif raw.startswith("vt "):
                n_vt += 1
            elif raw.startswith("vn "):
                n_vn += 1
        v_off += n_v
        vt_off += n_vt
        vn_off += n_vn
    out_obj.parent.mkdir(parents=True, exist_ok=True)
    out_obj.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    return manifest


def run_import(asset_id: str, obj_arg: str, axes: str, asset_dir: Path) -> dict:
    name = f"{IMPORT_NAME_PREFIX}/{asset_id}"
    cmd = [
        sys.executable, str(MTOOL), "import-mesh", obj_arg,
        "--asset-dir", str(asset_dir),
        "--name", name,
        "--axes", axes,
        "--vertex-format", "prop",
        "--force",
    ]
    proc = subprocess.run(cmd, cwd=str(REPO_ROOT), capture_output=True,
                          text=True, encoding="utf-8", errors="replace")
    if proc.returncode != 0:
        sys.stderr.write(proc.stdout or "")
        sys.stderr.write(proc.stderr or "")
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
    ap.add_argument("--asset-dir", required=True)
    ap.add_argument("--json-out", default=None)
    args = ap.parse_args()
    asset_dir = Path(args.asset_dir).resolve()
    asset_dir.mkdir(parents=True, exist_ok=True)
    src_dir = asset_dir / "_custom_src"
    src_dir.mkdir(parents=True, exist_ok=True)

    assets = discover_assets()
    if not assets:
        raise SystemExit(f"no custom assets found under {CUSTOM_DIR}")

    report_assets = []
    grand_tris = 0
    grand_parts = 0
    errors = []

    for asset_id, kind, payload in assets:
        asset_json = load_asset_json(asset_id)
        if kind == "skill":
            merged = src_dir / f"{asset_id}.obj"
            exp_manifest = merge_skill_parts(asset_id, payload, merged)
            rel_obj = str(merged)  # absolute path; only .mtmesh is compared
            manifest = run_import(asset_id, rel_obj, "canonical", asset_dir)
            # export manifest tri check
            exp_tris = sum(int(p["triangles"]) for p in exp_manifest["parts"])
            if exp_tris != int(manifest["total_triangles"]):
                errors.append(f"{asset_id}: export manifest tris {exp_tris} != "
                              f"import tris {manifest['total_triangles']}")
        else:
            rel_obj = payload.relative_to(REPO_ROOT).as_posix()
            manifest = run_import(asset_id, rel_obj, "blender", asset_dir)

        tris = int(manifest["total_triangles"])
        verts = int(manifest["total_vertices"])
        parts = manifest["parts"]
        grand_tris += tris
        grand_parts += len(parts)
        for rec in parts:
            if int(rec["vertex_count"]) > PART_VERT_LIMIT:
                errors.append(f"{asset_id}/{rec['part']}: {rec['vertex_count']} "
                              f"verts > {PART_VERT_LIMIT}")
        json_tris = int(asset_json.get("tris", -1))
        if json_tris != tris:
            errors.append(f"{asset_id}: asset.json tris={json_tris} but import "
                          f"manifest total_triangles={tris}")
        manifest_groups = sorted({r["group"] for r in parts if r.get("group")})
        json_parts = sorted(asset_json.get("parts", []))
        if json_parts and manifest_groups and json_parts != manifest_groups:
            errors.append(f"{asset_id}: asset.json parts {json_parts} != "
                          f"import groups {manifest_groups}")
        report_assets.append({
            "id": asset_id, "kind": kind,
            "obj": (payload.relative_to(REPO_ROOT).as_posix()
                    if kind == "legacy" else f"manifest:{asset_id}"),
            "triangles": tris, "vertices": verts,
            "part_count": len({r["part"] for r in parts}),
            "parts": sorted({r["part"] for r in parts}),
            "groups": manifest_groups,
            "source_sha256": manifest["source_sha256"],
        })
        print(f"[custom-assets] {asset_id:24s} [{kind:6s}] tris={tris:6d} "
              f"parts={len({r['part'] for r in parts}):3d} verts={verts:7d}")

    if grand_tris > TOTAL_TRI_BUDGET:
        errors.append(f"combined custom model triangles {grand_tris} exceed "
                      f"budget {TOTAL_TRI_BUDGET}")

    report = {
        "schema": "bv3_custom_asset_build-1.0",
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
          f"budget={TOTAL_TRI_BUDGET} -> {'OK' if not errors else 'FAIL'}")
    if errors:
        for e in errors:
            print(f"[custom-assets] ERROR: {e}", file=sys.stderr)
        return 1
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
