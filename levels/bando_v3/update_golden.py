#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""update_golden.py - refresh levels/bando_v3/golden.json after bake-level.

Reads the freshly baked/compiled ``bando_v3.mtlvl``, ``info --json`` and
``bake_report.json`` and writes the mt_level_golden-1.0 record (same shape as
``levels/bando_v2/golden.json``).

Usage:
    python levels/bando_v3/update_golden.py --mtlvl <path> --info-json <path>
        --bake-report <path> [--out levels/bando_v3/golden.json]
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mtlvl",
                    default=str(HERE / "bando_v3.mtlvl"))
    ap.add_argument("--info-json", required=True)
    ap.add_argument("--bake-report", required=True)
    ap.add_argument("--out", default=str(HERE / "golden.json"))
    args = ap.parse_args()
    data = Path(args.mtlvl).read_bytes()
    info = json.loads(Path(args.info_json).read_text(encoding="utf-8"))
    bake = json.loads(Path(args.bake_report).read_text(encoding="utf-8"))
    sid = {}
    for sec in info["sections"]:
        sid[sec["tag"]] = sid.get(sec["tag"], 0) + int(sec["count"])
    surf = sid.get("SURF", 0)
    prop = sid.get("PROP", 0)
    dyn = 0
    golden = {
        "schema": "mt_level_golden-1.0",
        "format_version": "1.1",
        "level_id": "bando_v3",
        "content_hash": info["content_hash"],
        "source_hash": info["source_hash"],
        "mtlvl_sha256": hashlib.sha256(data).hexdigest(),
        "mtlvl_size": len(data),
        "file_hash": info["file_hash"],
        "header_hash": info["header_hash"],
        "uuid": info["uuid"],
        "tri_count": info["tri_count"],
        "mesh_count": info["mesh_count"],
        "texture_count": info["texture_count"],
        "texture_bytes": info["texture_bytes"],
        "geometry_bytes": info["geometry_bytes"],
        "lightmap_count": info["lightmap_count"],
        "lightmap_bytes": info["lightmap_bytes"],
        "lightmap_page_size": 512,
        "lightmap_format": "rgb565",
        "max_pages": 8,
        "lightmap_pages_hash": bake["pages_hash"],
        "section_counts": sid,
        "visible_surf_count": surf,
        "visible_prop_count": prop,
        "dynamic_prop_count": dyn,
        "visible_objects": surf + prop + dyn,
        "collider_count": sid.get("COLL", 0),
    }
    Path(args.out).write_text(
        json.dumps(golden, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8", newline="\n")
    print("golden:", args.out, "tris=%d size=%d surf=%d prop=%d" % (
        golden["tri_count"], golden["mtlvl_size"], surf, prop))


if __name__ == "__main__":
    main()
