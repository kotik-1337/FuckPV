#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""cc0_pipeline.py - shared helper for the per-asset convert.py wrappers.

T-005a-nemotron-new-levels.

Each ``src/cc0/<asset_id>/convert.py`` is a tiny wrapper that supplies an
``ASSET`` configuration dict and calls :func:`cli`.  This module implements the
reproducible one-time conversion path:

1. resolve the original model (an explicit ``--source`` file/directory, a
   previously downloaded cache, or ``--download`` from the recorded URL);
2. build the headless Blender job;
3. run ``blender_convert.py`` inside Blender 5.x (geometry bake/decimate/
   normalise + embedded-texture downscale to 512 px PNG);
4. the neutral ``<asset_id>.obj`` / ``<asset_id>.mtl`` / ``*.png`` land next to
   the wrapper.

The runtime/CI rebuild path does NOT use this module and does NOT need Blender:
``levels/bando_v2/build_cc0_assets.py`` rebuilds ``.mtmesh/.mttex`` from the
committed OBJ/PNG through ``tools/mtool.py``.

Stdlib only.  All paths are ASCII-safe in the committed configuration.
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

CC0_DIR = Path(__file__).resolve().parent
DEFAULT_BLENDER = r"C:\Program Files\Blender Foundation\Blender 5.3\blender.exe"
USER_AGENT = ("Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
              "AppleWebKit/537.36 (KHTML, like Gecko) "
              "Chrome/131.0.0.0 Safari/537.36")


def cache_root() -> Path:
    root = os.environ.get("BV_CC0_CACHE")
    if root:
        return Path(root)
    return Path(tempfile.gettempdir()) / "bv_cc0_sources"


def _http_get(url: str, binary: bool = True, tries: int = 3, timeout: int = 180):
    import time
    last = None
    for attempt in range(tries):
        try:
            req = urllib.request.Request(
                url, headers={"User-Agent": USER_AGENT, "Accept": "*/*"})
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                data = resp.read()
            return data if binary else data.decode("utf-8", "replace")
        except Exception as exc:  # noqa: BLE001
            last = exc
            time.sleep(1.5 * (attempt + 1))
    raise RuntimeError(f"download failed {url}: {last!r}")


def _write(path: Path, data: bytes) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return path


def download_grab3d(asset: dict, cache: Path) -> Path:
    slug = asset["source_id"]
    d = cache / "grab3d" / asset["id"]
    glb = d / f"{slug}.glb"
    if not glb.exists():
        url = f"https://grab3d.com/dl/{slug}/{slug}.glb"
        _write(glb, _http_get(url))
    lic = d / "LICENSE.txt"
    if not lic.exists():
        try:
            _write(lic, _http_get(
                f"https://grab3d.com/dl/{slug}/LICENSE.txt"))
        except Exception:  # noqa: BLE001 - provenance only
            pass
    return glb


def download_polyhaven(asset: dict, cache: Path) -> Path:
    sid = asset["source_id"]
    d = cache / "polyhaven" / asset["id"]
    files = json.loads(_http_get(
        f"https://api.polyhaven.com/files/{sid}", binary=False))
    gltf_node = files.get("gltf", {})
    res = next((r for r in ("1k", "2k", "4k", "8k") if r in gltf_node), None)
    if res is None:
        res = sorted(gltf_node.keys())[0]
    node = gltf_node[res]["gltf"]
    main_name = Path(node["url"].split("?")[0]).name
    main_path = d / main_name
    if not main_path.exists():
        _write(main_path, _http_get(node["url"]))
    for rel, info in node.get("include", {}).items():
        p = d / Path(*rel.split("/"))
        if not p.exists():
            _write(p, _http_get(info["url"]))
    return main_path


def resolve_source(asset: dict, source: str | None, do_download: bool,
                   cache: Path) -> Path:
    if source:
        p = Path(source).expanduser().resolve()
        if p.is_dir():
            # a gltf bundle directory: prefer the recorded main file name
            main = asset.get("main_file")
            if main and (p / main).exists():
                return p / main
            cands = sorted(list(p.glob("*.glb")) + list(p.glob("*.gltf"))
                           + list(p.glob("*.fbx")) + list(p.glob("*.obj")))
            if not cands:
                raise FileNotFoundError(f"no model file in directory {p}")
            return cands[0]
        if not p.exists():
            raise FileNotFoundError(f"--source not found: {p}")
        return p

    # cached download?
    if asset["source"] == "grab3d":
        cached = cache / "grab3d" / asset["id"] / f"{asset['source_id']}.glb"
    else:
        cached = cache / "polyhaven" / asset["id"] / asset.get("main_file", "")
    if cached and cached.exists():
        return cached

    if do_download:
        if asset["source"] == "grab3d":
            return download_grab3d(asset, cache)
        return download_polyhaven(asset, cache)

    raise SystemExit(
        "No source model. Re-run with --source <file-or-dir>, --download "
        f"(fetches {asset.get('source_page', asset['source_id'])}), or place "
        f"the original model in the cache ({cache}).")


def find_blender(explicit: str | None) -> str:
    if explicit:
        return explicit
    env = os.environ.get("BLENDER_EXE")
    if env and Path(env).exists():
        return env
    if Path(DEFAULT_BLENDER).exists():
        return DEFAULT_BLENDER
    found = shutil.which("blender")
    if found:
        return found
    raise SystemExit(
        "Blender 5.x not found. Pass --blender /path/to/blender(.exe) or set "
        "BLENDER_EXE.")


def run_conversion(asset: dict, source_path: Path, blender: str,
                   out_dir: Path) -> dict:
    cache = cache_root()
    report_path = cache / "reports" / f"{asset['id']}.convert_report.json"
    job = {
        "id": asset["id"],
        "source_path": str(source_path),
        "out_dir": str(out_dir),
        "target_tris": int(asset.get("target_tris", 0) or 0),
        "scale": float(asset.get("scale", 1.0) or 1.0),
        "expected_dims_m": asset.get("expected_dims_m"),
        "texture_max": int(asset.get("texture_max", 512)),
        "report_path": str(report_path),
    }
    job_path = cache / "jobs" / f"{asset['id']}.job.json"
    job_path.parent.mkdir(parents=True, exist_ok=True)
    job_path.write_text(json.dumps(job, indent=2), encoding="utf-8")

    converter = CC0_DIR / "blender_convert.py"
    cmd = [blender, "--background", "--factory-startup",
           "--python", str(converter), "--", "--job", str(job_path)]
    proc = subprocess.run(cmd, capture_output=True, text=True,
                          encoding="utf-8", errors="replace")
    sys.stdout.write(proc.stdout or "")
    if proc.returncode != 0:
        sys.stderr.write(proc.stderr or "")
        raise SystemExit(f"Blender conversion failed for {asset['id']} "
                         f"(exit {proc.returncode})")
    report = json.loads(report_path.read_text(encoding="utf-8"))
    if not report.get("ok"):
        raise SystemExit(f"Converter reported failure for {asset['id']}: "
                         f"{report.get('error')}")
    return report


def build_arg_parser(asset: dict) -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(
        description=f"Convert CC0 asset {asset['id']} to neutral OBJ/PNG.")
    ap.add_argument("--source", default=None,
                    help="original model file (.glb/.gltf/.fbx/.obj) or bundle dir")
    ap.add_argument("--download", action="store_true",
                    help="download the source from the recorded URL into cache")
    ap.add_argument("--cache", default=None, help="source cache directory")
    ap.add_argument("--blender", default=None, help="path to blender executable")
    return ap


def cli(asset: dict, argv=None) -> int:
    args = build_arg_parser(asset).parse_args(argv)
    cache = Path(args.cache).resolve() if args.cache else cache_root()
    out_dir = CC0_DIR / asset["id"]
    out_dir.mkdir(parents=True, exist_ok=True)
    source = resolve_source(asset, args.source, args.download, cache)
    blender = find_blender(args.blender)
    print(f"[cc0_pipeline] {asset['id']}: source={source}")
    report = run_conversion(asset, source, blender, out_dir)
    print(f"[cc0_pipeline] OK {asset['id']}: "
          f"tris {report.get('tris_before_decimate')} -> "
          f"{report.get('tris_after_decimate')}, "
          f"textures {len(report.get('textures', []))}")
    return 0
