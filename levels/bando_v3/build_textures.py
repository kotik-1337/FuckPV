#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""build_textures.py - deterministic .mttex builder for bando_v3 (T-011).

Rebuilds every texture of ``bando_v3`` from the committed source PNGs in
``src/textures/`` into an asset root::

    python levels/bando_v3/build_textures.py --asset-dir <asset-root>

Outputs ``<asset-root>/levels/bando_v3/<id>.mttex`` with
``tex://levels/bando_v3/<id>.mttex``.  Same canonical writer/validator as
bando_v2 (``mtgen.texcore.encode_mttex`` + ``mtlvl_build._parse_mttex``);
standard library only, no Blender, byte-deterministic (two runs into
different asset roots produce identical .mttex files).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent          # levels/bando_v3
TEX_DIR = HERE / "src" / "textures"
MANIFEST = TEX_DIR / "texture_manifest.json"


def _find_repo_root(start: Path) -> Path:
    p = start
    for _ in range(8):
        if (p / "tools" / "mtool.py").is_file():
            return p
        p = p.parent
    raise SystemExit("build_textures: cannot locate repo root (tools/mtool.py)")


REPO_ROOT = _find_repo_root(HERE)
_TOOLS = REPO_ROOT / "tools"
if str(_TOOLS) not in sys.path:
    sys.path.insert(0, str(_TOOLS))

import asset_import as ai          # noqa: E402
import mtlvl_build                 # noqa: E402
from mtgen import texcore          # noqa: E402

_FORMAT = {
    "rgba8": texcore.FORMAT_RGBA8,
    "rgb565": texcore.FORMAT_RGB565,
    "dxt1": texcore.FORMAT_DXT1,
    "r8": texcore.FORMAT_R8,
}


def _items(manifest: dict):
    for slot in manifest["slots"]:
        yield slot
        for variant in slot.get("variants", []) or []:
            yield variant


def build(asset_dir: Path, *, verify_source_hash: bool = True) -> dict:
    if not MANIFEST.is_file():
        raise SystemExit("build_textures: manifest not found: %s" % MANIFEST)
    manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))

    asset_root = Path(asset_dir).resolve()
    out_dir = asset_root / "levels" / "bando_v3"
    out_dir.mkdir(parents=True, exist_ok=True)

    records = []
    errors = []
    for item in _items(manifest):
        tid = item["id"]
        fname = item["file"]
        png_path = TEX_DIR / fname
        if not png_path.is_file():
            errors.append("%s: missing source PNG %s" % (tid, fname))
            continue
        raw = png_path.read_bytes()
        if verify_source_hash and item.get("sha256"):
            actual = hashlib.sha256(raw).hexdigest()
            if actual != item["sha256"]:
                errors.append(
                    "%s: source PNG sha256 mismatch (manifest stale? "
                    "re-run gen_bv3_textures.py)\n  manifest %s\n  actual   %s"
                    % (tid, item["sha256"], actual))
                continue
        w, h, rgba, _alpha_used = ai.decode_png_rgba(raw)
        if [w, h] != list(item["size"]):
            errors.append("%s: decoded size %dx%d != manifest %s"
                          % (tid, w, h, item["size"]))
            continue
        fmt_name = item["format"]
        if fmt_name not in _FORMAT:
            errors.append("%s: unsupported format %r" % (tid, fmt_name))
            continue
        fmt = _FORMAT[fmt_name]
        tileable = bool(item.get("tileable"))
        atlas = item.get("atlas") or None
        cols = int(atlas["cols"]) if atlas else 0
        rows = int(atlas["rows"]) if atlas else 0

        if fmt_name == "r8":
            gray = bytes(rgba[i] for i in range(0, len(rgba), 4))
            img = texcore.TexImage(
                w, h, 1, gray, tileable=tileable,
                atlas_cols=cols, atlas_rows=rows, has_alpha=False,
                default_format=texcore.FORMAT_R8)
        elif fmt_name == "rgba8":
            img = texcore.TexImage(
                w, h, 4, rgba, tileable=tileable,
                atlas_cols=cols, atlas_rows=rows, has_alpha=True,
                default_format=texcore.FORMAT_RGBA8)
        else:
            img = texcore.TexImage(
                w, h, 4, rgba, tileable=tileable,
                atlas_cols=cols, atlas_rows=rows, has_alpha=False,
                default_format=texcore.FORMAT_DXT1)

        blob, info = texcore.encode_mttex(img, fmt)
        ref = "tex://levels/bando_v3/%s.mttex" % tid
        try:
            parsed = mtlvl_build._parse_mttex(blob, ref)
        except Exception as exc:  # noqa: BLE001
            errors.append("%s: _parse_mttex failed: %s" % (tid, exc))
            continue
        out_path = out_dir / (tid + ".mttex")
        tmp_path = out_path.with_name(out_path.name + ".tmp")
        tmp_path.write_bytes(blob)
        tmp_path.replace(out_path)
        records.append({
            "id": tid, "file": fname,
            "mttex": "levels/bando_v3/%s.mttex" % tid,
            "tex_ref": ref,
            "size": [w, h],
            "format": info["format_name"],
            "format_id": info["format"],
            "flags": info["flags"],
            "tileable": tileable,
            "atlas": atlas is not None,
            "mip_count": info["mip_count"],
            "bytes": len(blob),
            "sha256": hashlib.sha256(blob).hexdigest(),
            "file_hash": info["file_hash"],
            "parsed_format": parsed["format"],
            "parsed_flags": parsed["flags"],
        })
        print("  %-28s %4dx%-4d %-6s flags=%d mips=%2d %8d B"
              % (tid, w, h, info["format_name"], info["flags"],
                 info["mip_count"], len(blob)))

    if errors:
        for e in errors:
            print("ERROR:", e, file=sys.stderr)
        raise SystemExit("build_textures: %d error(s)" % len(errors))

    report = {
        "schema": "bv3_texture_build_report-1.0",
        "level": "bando_v3",
        "asset_dir": str(asset_root),
        "mttex_prefix": "levels/bando_v3",
        "texture_count": len(records),
        "total_bytes": sum(r["bytes"] for r in records),
        "textures": records,
    }
    report_path = out_dir / "texture_build_report.json"
    report_path.write_text(
        json.dumps(report, indent=2, ensure_ascii=True) + "\n",
        encoding="utf-8")
    print("build_textures: %d .mttex, %d bytes -> %s"
          % (len(records), report["total_bytes"], out_dir))
    print("build_textures: report -> %s" % report_path)
    return report


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(
        description="Pack all bando_v3 PNG sources into deterministic .mttex.")
    ap.add_argument("--asset-dir", required=True)
    ap.add_argument("--no-verify-source-hash", action="store_true")
    args = ap.parse_args(argv)
    build(Path(args.asset_dir),
          verify_source_hash=not args.no_verify_source_hash)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
