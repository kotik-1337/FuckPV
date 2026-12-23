#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""test_level_yaml_dual_format.py — T-157 dual-format level tests.

Checks:
  * levels/race_ring and levels/bando ship authoring level.yaml next to
    level.json (JSON kept unchanged and still valid);
  * level.yaml matches byte-for-byte regeneration from level.json through the
    T-156 emitter (anchors/aliases >=75 B) and is deterministic;
  * canonical_json round-trip JSON == YAML and source_hash matches committed
    .mtlvl (race_ring 0xd8405dad2886210c, bando 0x0b8842e57011ca06);
  * check-source PASS for JSON, YAML and extensionless directory name
    (priority level.yaml) via mtlvl_build and mtool;
  * temporary compile JSON <-> YAML is byte-identical for both levels;
  * .mtlvl/golden files are unchanged (sizes + source_hash).
"""
from __future__ import annotations

import argparse
import json
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

checks = 0
fails = 0

LEVELS = {
    "race_ring": {
        "yaml_bytes": 31068,
        "anchors": 8,
        "aliases": 56,
        "source_hash": 0xd8405dad2886210c,
        "mtlvl_bytes": 3838472,
        "compile_bytes": 20232,
    },
    "bando": {
        "yaml_bytes": 79395,
        "anchors": 18,
        "aliases": 85,
        "source_hash": 0x0b8842e57011ca06,
        "mtlvl_bytes": 3365656,
        "compile_bytes": 39560,
    },
}


def check(cond, msg):
    global checks, fails
    checks += 1
    if not cond:
        fails += 1
        print(f"FAIL: {msg}")


def run_tool(script: Path, args, cwd=None):
    env = dict(os.environ)
    env["PYTHONUTF8"] = "1"
    env["MT_REF_RENDER"] = ""
    return subprocess.run(
        [sys.executable, str(script)] + [str(a) for a in args],
        cwd=cwd, env=env, capture_output=True, text=True,
        encoding="utf-8", errors="replace")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tools", default=str(Path(__file__).resolve().parents[2] / "tools"))
    args = ap.parse_args()
    tools_dir = Path(args.tools).resolve()
    repo_root = tools_dir.parent
    if str(tools_dir) not in sys.path:
        sys.path.insert(0, str(tools_dir))
    import level_yaml as ly  # noqa: E402
    import level_yaml_dump as dump_mod  # noqa: E402
    import mtlvl_hash  # noqa: E402
    import mtlvl_schema as schema_mod  # noqa: E402

    build_tool = tools_dir / "mtlvl_build.py"
    mtool_tool = tools_dir / "mtool.py"
    dump_tool = tools_dir / "level_yaml_dump.py"

    # T-163: Windows checkout contract — YAML attributes must force LF.
    ga_path = repo_root / ".gitattributes"
    check(ga_path.is_file(), ".gitattributes present (LF checkout contract)")
    ga_lines = (ga_path.read_text(encoding="utf-8").splitlines()
                if ga_path.is_file() else [])
    ga_norm = {ln.strip() for ln in ga_lines}
    for rule in ("*.yaml text eol=lf", "*.yml text eol=lf",
                 "levels/**/*.yaml text eol=lf"):
        check(rule in ga_norm, f".gitattributes has rule: {rule}")

    with tempfile.TemporaryDirectory(prefix="t157_dual_") as td:
        tmp = Path(td)
        for name, meta in LEVELS.items():
            ldir = repo_root / "levels" / name
            jpath = ldir / "level.json"
            ypath = ldir / "level.yaml"
            mpath = ldir / f"{name}.mtlvl"
            check(jpath.is_file(), f"{name}: level.json present")
            check(ypath.is_file(), f"{name}: level.yaml present")
            if not (jpath.is_file() and ypath.is_file() and mpath.is_file()):
                continue

            # JSON remains valid and unchanged semantics
            jdoc = schema_mod.load_level_file(jpath)
            ydoc = schema_mod.load_level_file(ypath)
            jc = mtlvl_hash.canonical_json(jdoc)
            yc = mtlvl_hash.canonical_json(ydoc)
            check(jc == yc, f"{name}: canonical_json JSON == YAML")
            sh = mtlvl_hash.xxh64(yc, 0)
            check(sh == meta["source_hash"],
                  f"{name}: source_hash {hex(sh)} != {hex(meta['source_hash'])}")

            # YAML is reproducible byte-for-byte via T-156 emitter
            regen = dump_mod.convert_level_file(jpath).encode("utf-8")
            committed = ypath.read_bytes()
            check(regen == committed,
                  f"{name}: level.yaml reproduces via emitter byte-for-byte")
            check(committed == dump_mod.convert_level_file(jpath).encode("utf-8"),
                  f"{name}: emitter deterministic across calls")
            # T-163: explicit reconversion via CLI emitter + LF contract
            check(b"\r" not in committed and b"\r\n" not in committed,
                  f"{name}: level.yaml uses LF only (no CR/CRLF)")
            check(committed.endswith(b"\n"),
                  f"{name}: level.yaml ends with LF")
            reconverted = tmp / f"{name}.reconverted.yaml"
            rr = run_tool(mtool_tool, ["emit-yaml", jpath, "-o", reconverted,
                                       "--force"])
            check(rr.returncode == 0 and reconverted.is_file()
                  and "emit-yaml: OK" in rr.stdout,
                  f"{name}: mtool emit-yaml reconversion exit 0: "
                  f"{rr.returncode} {rr.stderr[:200]}")
            if reconverted.is_file():
                check(reconverted.read_bytes() == committed,
                      f"{name}: CLI reconversion matches committed level.yaml bytes")
            check(len(committed) == meta["yaml_bytes"],
                  f"{name}: level.yaml size {len(committed)} != {meta['yaml_bytes']}")
            stats = dump_mod.emitter_stats(committed.decode("utf-8"))
            check((stats["anchors"], stats["aliases"])
                  == (meta["anchors"], meta["aliases"]),
                  f"{name}: anchors/aliases {stats['anchors']}/{stats['aliases']} "
                  f"!= {meta['anchors']}/{meta['aliases']}")
            check(ly.load_level_document(ypath) == ydoc,
                  f"{name}: restricted loader accepts committed level.yaml")

            # committed .mtlvl unchanged
            mbytes = mpath.read_bytes()
            check(len(mbytes) == meta["mtlvl_bytes"],
                  f"{name}: .mtlvl size {len(mbytes)} != {meta['mtlvl_bytes']}")
            stored = struct.unpack_from("<Q", mbytes, 40)[0]
            check(stored == meta["source_hash"],
                  f"{name}: committed .mtlvl source_hash {hex(stored)}")
            golden = json.loads((ldir / "golden.json").read_text(encoding="utf-8"))
            if "source_hash" in golden:
                gsh = golden["source_hash"]
                if isinstance(gsh, str):
                    gsh = int(gsh, 16)
                check(gsh == meta["source_hash"],
                      f"{name}: golden source_hash unchanged")

            # priority: extensionless directory resolves level.yaml
            resolved, fmt = schema_mod.resolve_level_source(ldir)
            check(resolved == ypath and fmt == "yaml",
                  f"{name}: extensionless dir prefers level.yaml: {resolved} {fmt}")

            # check-source: JSON, YAML, and extensionless dir (YAML precedence)
            for label, src_arg in (("json", jpath), ("yaml", ypath),
                                   ("dir", ldir)):
                r = run_tool(build_tool, ["check-source", src_arg, mpath])
                check(r.returncode == 0 and "check-source: OK" in r.stdout,
                      f"{name} {label}: mtlvl_build check-source OK: "
                      f"{r.stdout}{r.stderr[:200]}")
                r = run_tool(mtool_tool, ["check-source", src_arg, mpath])
                check(r.returncode == 0 and "check-source: OK" in r.stdout,
                      f"{name} {label}: mtool check-source OK: "
                      f"{r.stdout}{r.stderr[:200]}")
            # explicit --format json still selects JSON path
            r = run_tool(build_tool, ["check-source", jpath, mpath, "--format", "json"])
            check(r.returncode == 0, f"{name}: --format json check-source OK: {r.stderr[:200]}")

            # temp compile JSON <-> YAML byte-identical (no assets path)
            out_j = tmp / f"{name}_json.mtlvl"
            out_y = tmp / f"{name}_yaml.mtlvl"
            rj = run_tool(build_tool, ["compile", jpath, "-o", out_j, "--force"])
            ry = run_tool(build_tool, ["compile", ypath, "-o", out_y, "--force"])
            check(rj.returncode == 0, f"{name}: compile JSON exit 0: {rj.stderr[:200]}")
            check(ry.returncode == 0, f"{name}: compile YAML exit 0: {ry.stderr[:200]}")
            if out_j.is_file() and out_y.is_file():
                bj, by = out_j.read_bytes(), out_y.read_bytes()
                check(bj == by, f"{name}: compile JSON == YAML bytes")
                check(len(bj) == meta["compile_bytes"],
                      f"{name}: temp compile size {len(bj)} != {meta['compile_bytes']}")
                compiled_sh = struct.unpack_from("<Q", bj, 40)[0]
                check(compiled_sh == meta["source_hash"],
                      f"{name}: temp compile source_hash {hex(compiled_sh)}")

    # fixture/example_level regression: T-156 emitter still round-trips fixture
    fixture = repo_root / "tests" / "fixtures" / "mtlvl" / "example_level.json"
    if fixture.is_file():
        doc = json.loads(fixture.read_text(encoding="utf-8-sig"))
        canon = mtlvl_hash.canonical_json(doc)
        check(mtlvl_hash.xxh64(canon, 0) == 0xe60c85054bfe1557,
              "example_level source_hash unchanged")
        emitted = dump_mod.dump_level_yaml(doc)
        check(mtlvl_hash.canonical_json(ly.loads_level_document(emitted)) == canon,
              "example_level emitted YAML round-trip")

    print(f"checks={checks} fails={fails}")
    return 1 if fails else 0


if __name__ == "__main__":
    raise SystemExit(main())
