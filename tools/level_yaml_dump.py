#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""level_yaml_dump.py — deterministic level JSON -> authoring YAML emitter (T-156, ADR-042).

Converts a level document (JSON or YAML source loaded into the JSON-compatible
object model) into authoring YAML:

  * formatting: ``safe_dump(..., sort_keys=False, allow_unicode=True,
    default_flow_style=None, width=120)`` (RESEARCH-10; reproduces
    ``output/bando-level.yaml`` byte-for-byte with anchors disabled);
  * anchors/aliases only for repeated dict/list subtrees whose canonical JSON
    representation is **>= 75 bytes** (``ANCHOR_MIN_BYTES``); smaller repeats
    remain expanded; short deterministic anchor names are ``a0``, ``a1``, ...
    in first-occurrence order;
  * comments ``#`` are allowed in YAML and do not affect ``canonical_json`` /
    ``source_hash``; the emitter output is deterministic (fixed dump options,
    no time/random/OS-dependent data, UTF-8 with LF);
  * only the vendored PyYAML 6.0.5 from ``tools/_vendor/yaml`` is used (no
    system ``yaml`` and no new dependencies).

API:
  ``dump_level_yaml(doc, *, anchors=True, min_anchor_bytes=75) -> str``
  ``dump_level_yaml_bytes(doc, ...) -> bytes``
  ``convert_level_file(path, fmt=None, *, anchors=True, min_anchor_bytes=75) -> str``

CLI: ``python tools/level_yaml_dump.py INPUT [-o OUT] [--format json|yaml]
      [--no-anchors] [--min-anchor-bytes N] [--force]``
"""
from __future__ import annotations

import argparse
import collections
import json
import os
import re
import sys
from pathlib import Path

_TOOLS_DIR = str(Path(__file__).resolve().parent)
if _TOOLS_DIR not in sys.path:
    sys.path.insert(0, _TOOLS_DIR)

import mtlvl_schema as schema_mod  # noqa: E402
from mtlvl_hash import canonical_json  # noqa: E402

ANCHOR_MIN_BYTES = 75
YAML_DUMP_OPTIONS = {
    "sort_keys": False,
    "allow_unicode": True,
    "default_flow_style": None,
    "width": 120,
}
_ANCHOR_RE = re.compile(r"&a[0-9]+")
_ALIAS_RE = re.compile(r"\*a[0-9]+")


def _vendor_yaml():
    import level_yaml
    return level_yaml._yaml


def _short_anchor_dumper(yaml_mod):
    class ShortAnchorDumper(yaml_mod.SafeDumper):
        def __init__(self, *args, **kwargs):
            super().__init__(*args, **kwargs)
            self._anchor_n = 0

        def ignore_aliases(self, data):
            # Only dict/list subtrees are interned; scalars are never anchored.
            return not isinstance(data, (dict, list))

        def generate_anchor(self, node):
            name = f"a{self._anchor_n}"
            self._anchor_n += 1
            return name

    return ShortAnchorDumper


def _selective_intern(doc, min_bytes: int):
    """Share identical dict/list subtrees whose canonical JSON is >= min_bytes.

    First pass counts canonical representations of every container subtree;
    second pass rebuilds the document and reuses one object for each repeated
    qualifying value (so PyYAML emits anchors/aliases). Smaller repeats stay
    as independent copies. Traversal follows input key/element order, making
    the output deterministic for a given document.
    """
    if not isinstance(min_bytes, int) or isinstance(min_bytes, bool) or min_bytes < 1:
        raise ValueError("min_anchor_bytes must be a positive integer")
    counts = collections.Counter()

    def count(value):
        if isinstance(value, dict):
            counts[canonical_json(value)] += 1
            for child in value.values():
                count(child)
        elif isinstance(value, list):
            counts[canonical_json(value)] += 1
            for child in value:
                count(child)

    count(doc)
    memo = {}

    def walk(value):
        if isinstance(value, dict):
            out = {k: walk(v) for k, v in value.items()}
            key = canonical_json(out)
        elif isinstance(value, list):
            out = [walk(v) for v in value]
            key = canonical_json(out)
        else:
            return value
        if counts[key] >= 2 and len(key) >= min_bytes:
            if key in memo:
                return memo[key]
            memo[key] = out
        return out

    return walk(doc)


def dump_level_yaml(doc, *, anchors: bool = True,
                    min_anchor_bytes: int = ANCHOR_MIN_BYTES) -> str:
    """Serialize a JSON-compatible level object to deterministic authoring YAML."""
    yaml_mod = _vendor_yaml()
    if anchors:
        prepared = _selective_intern(doc, min_anchor_bytes)
        text = yaml_mod.dump(
            prepared, Dumper=_short_anchor_dumper(yaml_mod), **YAML_DUMP_OPTIONS)
    else:
        if not isinstance(min_anchor_bytes, int) or isinstance(min_anchor_bytes, bool) \
                or min_anchor_bytes < 1:
            raise ValueError("min_anchor_bytes must be a positive integer")
        text = yaml_mod.safe_dump(doc, **YAML_DUMP_OPTIONS)
    return text


def dump_level_yaml_bytes(doc, *, anchors: bool = True,
                          min_anchor_bytes: int = ANCHOR_MIN_BYTES) -> bytes:
    return dump_level_yaml(doc, anchors=anchors,
                           min_anchor_bytes=min_anchor_bytes).encode("utf-8")


def convert_level_file(path, fmt=None, *, anchors: bool = True,
                       min_anchor_bytes: int = ANCHOR_MIN_BYTES) -> str:
    """Load a level source (.json/.yaml/.yml) and emit authoring YAML."""
    doc = schema_mod.load_level_file(path, fmt)
    return dump_level_yaml(doc, anchors=anchors, min_anchor_bytes=min_anchor_bytes)


def emitter_stats(text: str) -> dict:
    return {
        "anchors": len(_ANCHOR_RE.findall(text)),
        "aliases": len(_ALIAS_RE.findall(text)),
        "bytes": len(text.encode("utf-8")),
    }


def build_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(
        prog="level_yaml_dump.py",
        description="emit deterministic authoring YAML from a level source "
                    "(anchors/aliases for repeated canonical_json subtrees >= 75 bytes)")
    ap.add_argument("input", metavar="LEVEL",
                    help="level source (.json/.yaml/.yml) or extensionless level name")
    ap.add_argument("-o", "--out", default=None, metavar="YAML",
                    help="output YAML path (default: stdout)")
    ap.add_argument("--format", choices=schema_mod.LEVEL_FORMATS, default=None,
                    help="level source format: json|yaml (default: by extension)")
    ap.add_argument("--no-anchors", action="store_true",
                    help="disable anchors/aliases (plain safe_dump format)")
    ap.add_argument("--min-anchor-bytes", type=int, default=ANCHOR_MIN_BYTES,
                    metavar="N",
                    help=f"minimum canonical_json subtree size to anchor "
                         f"(default: {ANCHOR_MIN_BYTES})")
    ap.add_argument("--stats", action="store_true",
                    help="print JSON stats (anchors/aliases/bytes) to stderr")
    ap.add_argument("--force", action="store_true",
                    help="overwrite existing --out")
    return ap


def main(argv=None) -> int:
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            pass
    ap = build_parser()
    args = ap.parse_args(argv)
    try:
        text = convert_level_file(
            Path(args.input), args.format,
            anchors=not args.no_anchors,
            min_anchor_bytes=args.min_anchor_bytes)
    except OSError as exc:
        print(f"error: MT-E-IO-NOTFOUND: {exc}", file=sys.stderr)
        return 3
    except schema_mod.LevelFormatError as exc:
        print(f"error: {exc.code}: {exc}", file=sys.stderr)
        return 1
    except schema_mod.JsonError as exc:
        print(f"error: MT-E-FORMAT: {exc}", file=sys.stderr)
        return 1
    except ValueError as exc:
        print(f"error: MT-E-FORMAT: {exc}", file=sys.stderr)
        return 1
    data = text.encode("utf-8")
    if args.out:
        out = Path(args.out)
        if out.exists() and not args.force:
            print(f"error: MT-E-IO-EXISTS: {out} exists (use --force)",
                  file=sys.stderr)
            return 3
        try:
            out.parent.mkdir(parents=True, exist_ok=True)
            tmp = out.with_name(out.name + ".tmp")
            tmp.write_bytes(data)
            os.replace(tmp, out)
        except OSError as exc:
            print(f"error: MT-E-IO-WRITE: {exc}", file=sys.stderr)
            return 3
        if args.stats:
            print(json.dumps(emitter_stats(text), ensure_ascii=False,
                             sort_keys=True), file=sys.stderr)
        print(f"emit-yaml: OK {out.name} bytes={len(data)}")
        return 0
    if args.stats:
        print(json.dumps(emitter_stats(text), ensure_ascii=False,
                         sort_keys=True), file=sys.stderr)
    sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
