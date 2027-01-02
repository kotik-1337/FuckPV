#!/usr/bin/env python3
"""rebuild_sources.py - authoring-time rebuild of bv3 custom neutral sources.

Runs the headless Blender authoring scripts and ``tools/blender/export_scene.py``
for every ``bv3_*`` asset folder under ``levels/bando_v3/src/custom/``.
Blender is an AUTHORING tool only: the committed neutral sources are the
exported OBJ/MTL + manifest.json + asset.json; CI/level builds use
``build_custom_assets.py`` and never need Blender.

Usage:
    python levels/bando_v3/src/custom/rebuild_sources.py
        [--only bv3_cex1,bv3_panel5] [--jobs 4] [--blender PATH]
"""
from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
CUSTOM_DIR = HERE
REPO_ROOT = HERE.parents[3]
EXPORT_SCENE = REPO_ROOT / "tools" / "blender" / "export_scene.py"
DEFAULT_BLENDER = r"C:\Program Files\Blender Foundation\Blender 5.3\blender.exe"
AUTHOR = "FuckPV content (T-011-nemotron-new-levels)"
SOURCE_URL = "https://github.com/kotik-1337/FuckPV"


def discover():
    out = []
    for d in sorted(CUSTOM_DIR.iterdir()):
        if not d.is_dir() or not d.name.startswith("bv3_"):
            continue
        script = d / f"build_{d.name}.py"
        if script.is_file():
            out.append((d.name, script))
    return out


def run_one(item, blender: str, blend_root: Path):
    asset_id, script = item
    folder = script.parent
    # remove previous neutral exports (keep build script, asset.json, previews)
    for pat in ("*.obj", "*.mtl", "manifest.json"):
        for old in folder.glob(pat):
            old.unlink()
    blend = blend_root / f"{asset_id}.blend"
    cmd_build = [
        blender, "--background", "--factory-startup", "--python", str(script),
        "--", "--out-dir", str(folder), "--blend-out", str(blend),
    ]
    p1 = subprocess.run(cmd_build, capture_output=True, text=True,
                        encoding="utf-8", errors="replace", cwd=str(REPO_ROOT))
    if p1.returncode != 0:
        return {"id": asset_id, "ok": False, "stage": "build",
                "rc": p1.returncode, "log": (p1.stdout + p1.stderr)[-2000:]}
    report = None
    for line in p1.stdout.splitlines():
        if line.startswith("BV3_BUILD_REPORT "):
            report = json.loads(line[len("BV3_BUILD_REPORT "):])
    if not report or not report.get("ok"):
        return {"id": asset_id, "ok": False, "stage": "build-report",
                "log": (p1.stdout + p1.stderr)[-2000:]}
    cmd_export = [
        blender, "--background", "--factory-startup", "--python",
        str(EXPORT_SCENE), "--",
        "--input", str(blend), "--out", str(folder), "--name", asset_id,
        "--author", AUTHOR, "--source-url", SOURCE_URL,
        "--license", "CC0-1.0", "--vertex-format", "prop",
    ]
    p2 = subprocess.run(cmd_export, capture_output=True, text=True,
                        encoding="utf-8", errors="replace", cwd=str(REPO_ROOT))
    if p2.returncode != 0:
        return {"id": asset_id, "ok": False, "stage": "export",
                "rc": p2.returncode, "log": (p2.stdout + p2.stderr)[-2000:]}
    exp = None
    for line in p2.stdout.splitlines():
        line = line.strip()
        if line.startswith("{") and '"ok"' in line:
            try:
                exp = json.loads(line)
            except json.JSONDecodeError:
                pass
    if not exp or not exp.get("ok"):
        return {"id": asset_id, "ok": False, "stage": "export-report",
                "log": (p2.stdout + p2.stderr)[-2000:]}
    return {"id": asset_id, "ok": True, "tris": report.get("tris"),
            "parts": exp.get("parts"),
            "vertices": exp.get("vertices"),
            "colliders": len(report.get("aabb") or [])}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--only", default=None,
                    help="comma-separated asset ids")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--blender", default=DEFAULT_BLENDER)
    args = ap.parse_args(argv)
    items = discover()
    if args.only:
        want = {s.strip() for s in args.only.split(",") if s.strip()}
        items = [it for it in items if it[0] in want]
    if not items:
        raise SystemExit("rebuild_sources: no matching bv3_* assets")
    blend_root = Path(tempfile.gettempdir()) / "bv3_build"
    blend_root.mkdir(parents=True, exist_ok=True)
    failures = []
    results = []
    if args.jobs <= 1:
        for it in items:
            r = run_one(it, args.blender, blend_root)
            results.append(r)
            print(json.dumps(r, ensure_ascii=True))
    else:
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
            futs = {ex.submit(run_one, it, args.blender, blend_root): it
                    for it in items}
            for fut in concurrent.futures.as_completed(futs):
                r = fut.result()
                results.append(r)
                print(json.dumps(r, ensure_ascii=True))
                if not r.get("ok"):
                    failures.append(r)
    ok = [r for r in results if r.get("ok")]
    total_tris = sum(int(r.get("tris") or 0) for r in ok)
    print("SUMMARY assets=%d ok=%d fail=%d total_tris=%d" %
          (len(results), len(ok), len(results) - len(ok), total_tris))
    if failures:
        for f in failures:
            print("FAILED:", json.dumps(f, ensure_ascii=True), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
