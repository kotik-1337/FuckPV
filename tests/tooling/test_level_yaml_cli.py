#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""test_level_yaml_cli.py — T-155 YAML/JSON CLI integration tests.

Covers:
  * explicit format selection: extension (.json/.yaml/.yml), extensionless
    name/directory precedence level.yaml -> level.json, --format override,
    no silent fallback between extensions, unsupported extension;
  * canonical_json round-trip and committed .mtlvl source_hash for
    example_level, race_ring and bando (JSON and YAML);
  * byte-identical compile JSON<->YAML (no assets) for all three levels;
  * check-source PASS for JSON and YAML (mtlvl_build and mtool);
  * negative YAML errors with MT-E-FORMAT and line:col through
    mtlvl_schema / mtlvl_build / mtool preview;
  * mtool preview --report subject.sha256 from canonical_json
    (format-independent; PNG and report hash equal for JSON and YAML);
  * JSON path regression: compile/validate/check-source unchanged.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

checks = 0
fails = 0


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


def write_yaml(ly, path: Path, doc):
    text = ly._yaml.safe_dump(doc, sort_keys=False, allow_unicode=True,
                              default_flow_style=None, width=120)
    path.write_text(text, encoding="utf-8")
    return text


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tools", default=str(Path(__file__).resolve().parents[2] / "tools"))
    args = ap.parse_args()
    tools_dir = Path(args.tools).resolve()
    repo_root = tools_dir.parent
    if str(tools_dir) not in sys.path:
        sys.path.insert(0, str(tools_dir))
    import level_yaml as ly  # noqa: E402
    import mtlvl_hash  # noqa: E402
    import mtlvl_schema as schema_mod  # noqa: E402
    import mtool  # noqa: E402

    build_tool = tools_dir / "mtlvl_build.py"
    mtool_tool = tools_dir / "mtool.py"
    fixture_json = repo_root / "tests" / "fixtures" / "mtlvl" / "example_level.json"
    fixture_mlvl = repo_root / "tests" / "fixtures" / "mtlvl" / "example_level.mtlvl"
    fixture = json.loads(fixture_json.read_text(encoding="utf-8-sig"))

    levels = [
        ("example_level", fixture_json, None, fixture_mlvl, 0xe60c85054bfe1557),
        ("race_ring", repo_root / "levels" / "race_ring" / "level.json", None,
         repo_root / "levels" / "race_ring" / "race_ring.mtlvl", 0xd8405dad2886210c),
        ("bando", repo_root / "levels" / "bando" / "level.json", None,
         repo_root / "levels" / "bando" / "bando.mtlvl", 0x0b8842e57011ca06),
    ]

    with tempfile.TemporaryDirectory(prefix="t155_yaml_cli_") as td:
        tmp = Path(td)
        fixture_yaml = tmp / "example_level.yaml"
        write_yaml(ly, fixture_yaml, fixture)
        # prepare YAML for all levels in the temp directory
        prepared = []
        for name, jpath, ypath, mpath, expected_hash in levels:
            if not jpath.is_file():
                check(False, f"{name}: missing {jpath}")
                continue
            if ypath is None:
                ypath = tmp / f"{name}.yaml"
                doc = json.loads(jpath.read_text(encoding="utf-8-sig"))
                write_yaml(ly, ypath, doc)
            prepared.append((name, jpath, ypath, mpath, expected_hash))

        # ---- 1. canonical_json round-trip and source_hash (committed .mtlvl) ----
        for name, jpath, ypath, mpath, expected_hash in prepared:
            jdoc = schema_mod.load_level_file(jpath)
            ydoc = schema_mod.load_level_file(ypath)
            jc = mtlvl_hash.canonical_json(jdoc)
            yc = mtlvl_hash.canonical_json(ydoc)
            check(jc == yc, f"{name}: canonical_json JSON == YAML")
            check(mtlvl_hash.xxh64(yc, 0) == expected_hash,
                  f"{name}: source_hash {hex(mtlvl_hash.xxh64(yc, 0))} != {hex(expected_hash)}")
            if mpath.is_file():
                stored = int.from_bytes(mpath.read_bytes()[40:48], "little")
                check(stored == expected_hash,
                      f"{name}: committed .mtlvl source_hash matches {hex(expected_hash)}")

        # ---- 2. format resolution rules (explicit, no silent fallback) ----
        both = tmp / "both"
        both.mkdir()
        mini_yaml_doc = {"format_version": "1.0", "meta": {"id": "mini_yaml"},
                         "world": {"bounds": {"min": [-5.0, -1.0, -5.0],
                                              "max": [5.0, 5.0, 5.0]}}}
        mini_json_doc = {"format_version": "1.0", "meta": {"id": "mini_json"},
                         "world": {"bounds": {"min": [-5.0, -1.0, -5.0],
                                              "max": [5.0, 5.0, 5.0]}}}
        (both / "level.yaml").write_text(
            ly._yaml.safe_dump(mini_yaml_doc, sort_keys=False), encoding="utf-8")
        (both / "level.json").write_text(json.dumps(mini_json_doc), encoding="utf-8")
        rpath, fmt = schema_mod.resolve_level_source(both)
        check(rpath == both / "level.yaml" and fmt == "yaml",
              f"dir prefers level.yaml: {rpath} {fmt}")
        rpath, fmt = schema_mod.resolve_level_source(both / "level")
        check(rpath == both / "level.yaml" and fmt == "yaml",
              f"extensionless name prefers level.yaml: {rpath} {fmt}")
        rpath, fmt = schema_mod.resolve_level_source(both, "json")
        check(rpath == both / "level.json" and fmt == "json",
              f"--format json picks level.json: {rpath} {fmt}")
        rpath, fmt = schema_mod.resolve_level_source(both / "level", "json")
        check(rpath == both / "level.json" and fmt == "json",
              f"--format json extensionless picks .json: {rpath} {fmt}")
        check(schema_mod.load_level_file(both)["meta"]["id"] == "mini_yaml",
              "dir load picks YAML document")
        check(schema_mod.load_level_file(both, "json")["meta"]["id"] == "mini_json",
              "--format json overrides extensionless priority")
        # .json extension is strict: missing .json must NOT fall back to level.yaml
        only_yaml_dir = tmp / "only_yaml_dir"
        only_yaml_dir.mkdir()
        (only_yaml_dir / "level.yaml").write_text(
            ly._yaml.safe_dump(mini_yaml_doc, sort_keys=False), encoding="utf-8")
        rpath, fmt = schema_mod.resolve_level_source(only_yaml_dir)
        check(rpath == only_yaml_dir / "level.yaml" and fmt == "yaml",
              "dir with only level.yaml resolves it")
        try:
            schema_mod.load_level_file(only_yaml_dir / "level.json")
            check(False, "missing .json must not fall back to sibling .yaml")
        except FileNotFoundError:
            check(True, "missing .json does not fall back to .yaml")
        # explicit extension override: YAML content in a .json path via --format yaml
        misnamed = tmp / "actually_yaml.json"
        misnamed.write_text(ly._yaml.safe_dump(mini_yaml_doc, sort_keys=False), encoding="utf-8")
        check(schema_mod.load_level_file(misnamed, "yaml")["meta"]["id"] == "mini_yaml",
              "explicit --format yaml overrides .json extension")
        try:
            schema_mod.load_level_file(misnamed)
            check(False, "misnamed YAML .json without --format must fail as JSON")
        except schema_mod.JsonError:
            check(True, "misnamed YAML .json fails as JSON without --format")
        # unsupported extension
        weird = tmp / "level.txt"
        weird.write_text("{}", encoding="utf-8")
        try:
            schema_mod.load_level_file(weird)
            check(False, "unsupported extension must raise LevelFormatError")
        except schema_mod.LevelFormatError as exc:
            check(exc.code == "MT-E-FORMAT", f"unsupported extension code {exc.code}")
        # load_json_file keeps dispatching YAML (backward-compatible API)
        check(schema_mod.load_json_file(only_yaml_dir / "level.yaml")["meta"]["id"]
              == "mini_yaml", "load_json_file dispatches .yaml to restricted loader")

        # ---- 3. compile JSON <-> YAML byte-identical (no assets) ----
        for name, jpath, ypath, mpath, expected_hash in prepared:
            out_j = tmp / f"{name}_json.mtlvl"
            out_y = tmp / f"{name}_yaml.mtlvl"
            rj = run_tool(build_tool, ["compile", jpath, "-o", out_j, "--force"])
            ry = run_tool(build_tool, ["compile", ypath, "-o", out_y, "--force"])
            check(rj.returncode == 0, f"{name}: compile JSON exit 0 (got {rj.returncode}): {rj.stderr[:200]}")
            check(ry.returncode == 0, f"{name}: compile YAML exit 0 (got {ry.returncode}): {ry.stderr[:200]}")
            if out_j.exists() and out_y.exists():
                bj, by = out_j.read_bytes(), out_y.read_bytes()
                check(bj == by, f"{name}: compile JSON==YAML bytes ({len(bj)} vs {len(by)})")
                src_j = int.from_bytes(bj[40:48], "little")
                check(src_j == expected_hash,
                      f"{name}: compiled source_hash {hex(src_j)} == {hex(expected_hash)}")

        # ---- 4. check-source PASS for JSON and YAML (mtlvl_build + mtool) ----
        for name, jpath, ypath, mpath, expected_hash in prepared:
            if not mpath.is_file():
                continue
            for label, path in (("json", jpath), ("yaml", ypath)):
                r = run_tool(build_tool, ["check-source", path, mpath])
                check(r.returncode == 0 and "check-source: OK" in r.stdout,
                      f"{name} {label}: mtlvl_build check-source OK: {r.stdout}{r.stderr[:200]}")
                r = run_tool(mtool_tool, ["check-source", path, mpath])
                check(r.returncode == 0 and "check-source: OK" in r.stdout,
                      f"{name} {label}: mtool check-source OK: {r.stdout}{r.stderr[:200]}")
            # explicit --format flag works too
            r = run_tool(build_tool, ["check-source", ypath, mpath, "--format", "yaml"])
            check(r.returncode == 0, f"{name}: check-source --format yaml exit 0: {r.stderr[:200]}")

        # ---- 5. validate JSON and YAML (mtlvl_build + mtool) ----
        r = run_tool(build_tool, ["validate", fixture_yaml, "--json"])
        check(r.returncode == 0, f"validate YAML fixture exit 0 (got {r.returncode}): {r.stderr[:200]}")
        try:
            issues = json.loads(r.stdout)
            check(not any(i.get("severity") == "error" for i in issues),
                  f"validate YAML fixture no errors: {issues[:2]}")
        except Exception as exc:  # noqa: BLE001
            check(False, f"validate YAML fixture JSON parse: {exc}")
        # JSON path regression
        r = run_tool(build_tool, ["validate", fixture_json, "--json"])
        check(r.returncode == 0, f"validate JSON fixture regression exit 0: {r.stderr[:200]}")
        r = run_tool(mtool_tool, ["validate", fixture_yaml, "--format", "yaml"])
        check(r.returncode == 0, f"mtool validate --format yaml exit 0: {r.stderr[:200]}")

        # ---- 6. preview JSON/YAML: identical PNG and canonical sha256 ----
        jpng = tmp / "json.png"
        jrep = tmp / "json.report.json"
        ypng = tmp / "yaml.png"
        yrep = tmp / "yaml.report.json"
        rj = run_tool(mtool_tool, ["preview", fixture_json, "--out", jpng,
                                   "--report", jrep, "--force"])
        ry = run_tool(mtool_tool, ["preview", fixture_yaml, "--out", ypng,
                                   "--report", yrep, "--force"])
        check(rj.returncode == 0, f"preview JSON exit 0: {rj.stderr[:200]}")
        check(ry.returncode == 0, f"preview YAML exit 0: {ry.stderr[:200]}")
        if jpng.is_file() and ypng.is_file():
            check(jpng.read_bytes() == ypng.read_bytes(),
                  "preview PNG identical for JSON and YAML")
        if jrep.is_file() and yrep.is_file():
            jr = json.loads(jrep.read_text(encoding="utf-8"))
            yr = json.loads(yrep.read_text(encoding="utf-8"))
            canon_sha = hashlib.sha256(
                mtlvl_hash.canonical_json(fixture)).hexdigest()
            check(jr.get("subject", {}).get("sha256") == canon_sha,
                  "preview JSON report sha256 == sha256(canonical_json)")
            check(yr.get("subject", {}).get("sha256") == canon_sha,
                  "preview YAML report sha256 == sha256(canonical_json)")
            check(jr.get("subject", {}).get("sha256") == yr.get("subject", {}).get("sha256"),
                  "preview report sha256 format-independent (JSON == YAML)")
        # preview directory (extensionless) uses level.yaml priority
        prev_dir = tmp / "prev_dir"
        prev_dir.mkdir()
        (prev_dir / "level.json").write_text(json.dumps(mini_json_doc), encoding="utf-8")
        (prev_dir / "level.yaml").write_text(
            ly._yaml.safe_dump(mini_yaml_doc, sort_keys=False), encoding="utf-8")
        r = run_tool(mtool_tool, ["preview", prev_dir, "--out", tmp / "dir_y.png",
                                  "--report", tmp / "dir_y.json", "--force"])
        check(r.returncode == 0, f"preview directory picks level.yaml (got {r.returncode}): {r.stderr[:200]}")
        if (tmp / "dir_y.json").is_file():
            rep = json.loads((tmp / "dir_y.json").read_text(encoding="utf-8"))
            check(rep.get("subject", {}).get("level_id") == "mini_yaml",
                  f"preview dir id mini_yaml (got {rep.get('subject', {}).get('level_id')})")
        r = run_tool(mtool_tool, ["preview", prev_dir, "--format", "json",
                                  "--out", tmp / "dir_j.png",
                                  "--report", tmp / "dir_j.json", "--force"])
        check(r.returncode == 0, f"preview dir --format json (got {r.returncode}): {r.stderr[:200]}")
        if (tmp / "dir_j.json").is_file():
            rep = json.loads((tmp / "dir_j.json").read_text(encoding="utf-8"))
            check(rep.get("subject", {}).get("level_id") == "mini_json",
                  f"preview dir --format json id mini_json (got {rep.get('subject', {}).get('level_id')})")
        # extensionless sibling name (prev2/level without suffix)
        prev2 = tmp / "prev2"
        prev2.mkdir()
        (prev2 / "level.json").write_text(json.dumps(mini_json_doc), encoding="utf-8")
        (prev2 / "level.yaml").write_text(
            ly._yaml.safe_dump(mini_yaml_doc, sort_keys=False), encoding="utf-8")
        r = run_tool(mtool_tool, ["preview", prev2 / "level",
                                  "--out", tmp / "stem.png", "--force"])
        check(r.returncode == 0, f"preview extensionless level stem (got {r.returncode}): {r.stderr[:200]}")
        # .json missing with .yaml sibling: no silent fallback -> IO error
        only = tmp / "onlyyaml"
        only.mkdir()
        (only / "level.yaml").write_text(
            ly._yaml.safe_dump(mini_yaml_doc, sort_keys=False), encoding="utf-8")
        r = run_tool(mtool_tool, ["preview", only / "level.json",
                                  "--out", tmp / "no_fb.png", "--force"])
        check(r.returncode == 3 and "MT-E-IO-NOTFOUND" in r.stderr,
              f"preview missing .json no fallback (got {r.returncode}): {r.stderr[:200]}")
        check(not (tmp / "no_fb.png").exists(), "no fallback creates no PNG")

        # ---- 7. negative YAML errors: MT-E-FORMAT + line:col ----
        bad_dup = tmp / "bad_dup.yaml"
        bad_dup.write_text("format_version: '1.0'\nmeta:\n  id: a\n  id: b\n", encoding="utf-8")
        try:
            schema_mod.load_level_file(bad_dup)
            check(False, "YAML duplicate key must raise LevelFormatError")
        except schema_mod.LevelFormatError as exc:
            check(exc.code == "MT-E-FORMAT" and exc.line == 4 and exc.col == 3,
                  f"LevelFormatError duplicate line:col {exc.line}:{exc.col} code={exc.code}")
        bad_multi = tmp / "bad_multi.yaml"
        bad_multi.write_text("a: 1\n---\nb: 2\n", encoding="utf-8")
        bad_tag = tmp / "bad_tag.yaml"
        bad_tag.write_text("a: !!python/object/apply:os.system ['x']\n", encoding="utf-8")

        r = run_tool(build_tool, ["validate", bad_dup, "--json"])
        check(r.returncode == 1, f"validate bad YAML exit 1 (got {r.returncode})")
        out = r.stdout + r.stderr
        check("MT-E-FORMAT" in out and "line 4 col 3" in out,
              f"validate bad YAML MT-E-FORMAT line:col: {out[:300]}")
        r = run_tool(build_tool, ["validate", bad_multi])
        check(r.returncode == 1 and "MT-E-FORMAT" in (r.stdout + r.stderr)
              and "line 2 col 1" in (r.stdout + r.stderr),
              f"validate multi-doc MT-E-FORMAT line:col: {r.stdout}{r.stderr}")
        r = run_tool(build_tool, ["validate", bad_tag])
        check(r.returncode == 1 and "MT-E-FORMAT" in (r.stdout + r.stderr)
              and "line 1 col 4" in (r.stdout + r.stderr),
              f"validate bad tag MT-E-FORMAT line:col: {r.stdout}{r.stderr}")
        out_bad_compile = tmp / "bad_compile.mtlvl"
        r = run_tool(build_tool, ["compile", bad_dup, "-o", out_bad_compile, "--force"])
        check(r.returncode == 1 and "MT-E-FORMAT" in (r.stdout + r.stderr)
              and "line 4 col 3" in (r.stdout + r.stderr),
              f"compile bad YAML MT-E-FORMAT line:col: {r.stdout}{r.stderr}")
        check(not out_bad_compile.exists(), "bad YAML compile creates no output")
        r = run_tool(build_tool, ["check-source", bad_dup, fixture_mlvl])
        check(r.returncode == 1 and "MT-E-FORMAT" in r.stderr
              and "line 4 col 3" in r.stderr,
              f"check-source bad YAML MT-E-FORMAT line:col: {r.stderr[:300]}")
        r = run_tool(mtool_tool, ["validate", bad_dup])
        check(r.returncode == 1 and "MT-E-FORMAT" in (r.stdout + r.stderr)
              and "line 4 col 3" in (r.stdout + r.stderr),
              f"mtool validate bad YAML MT-E-FORMAT line:col: {r.stdout}{r.stderr}")
        r = run_tool(mtool_tool, ["preview", bad_dup, "--out", tmp / "bad.png", "--force"])
        check(r.returncode == 1 and "MT-E-FORMAT" in r.stderr
              and "line 4 col 3" in r.stderr,
              f"mtool preview bad YAML MT-E-FORMAT line:col: {r.stderr[:300]}")
        check(not (tmp / "bad.png").exists(), "bad YAML preview creates no PNG")
        r = run_tool(mtool_tool, ["preview", weird, "--out", tmp / "weird.png", "--force"])
        check(r.returncode == 1 and "MT-E-FORMAT" in r.stderr,
              f"unsupported extension preview MT-E-FORMAT (got {r.returncode}): {r.stderr[:200]}")

        # ---- 8. negative JSON path regression (strict duplicate still works) ----
        bad_json = tmp / "bad_dup.json"
        bad_json.write_text('{"a": 1, "a": 2}', encoding="utf-8")
        r = run_tool(build_tool, ["validate", bad_json, "--json"])
        check(r.returncode == 1, f"duplicate JSON exit 1 (got {r.returncode})")
        try:
            issues = json.loads(r.stdout)
            check(any("duplicate JSON key" in i.get("message", "") for i in issues),
                  f"duplicate JSON message: {issues[:2]}")
        except Exception as exc:  # noqa: BLE001
            check(False, f"duplicate JSON parse: {exc}")
        r = run_tool(mtool_tool, ["preview", bad_json, "--out", tmp / "bj.png", "--force"])
        check(r.returncode == 1 and "MT-E-FORMAT" in r.stderr,
              f"preview bad JSON MT-E-FORMAT (got {r.returncode}): {r.stderr[:200]}")
        r = run_tool(build_tool, ["check-source", bad_json, fixture_mlvl])
        check(r.returncode == 1 and "MT-E-FORMAT" in r.stderr,
              f"check-source bad JSON MT-E-FORMAT: {r.stderr[:200]}")

        # ---- 9. bake parsers expose --format (full bake covered by slow tests) ----
        for command in ("bake-lightmaps", "bake-level"):
            r = run_tool(mtool_tool, [command, "--help"])
            check(r.returncode == 0 and "--format" in r.stdout,
                  f"{command} help exposes --format")
        # mtool preview --format rejects .mtlvl explicitly
        r = run_tool(mtool_tool, ["preview", fixture_mlvl, "--format", "yaml",
                                  "--out", tmp / "fmt_mtlvl.png", "--force"])
        check(r.returncode == 1 and "MT-E-ARG" in r.stderr,
              f"preview --format on .mtlvl rejected (got {r.returncode}): {r.stderr[:200]}")

        # ensure mtool import path helpers did not alter JSON load_subject basics
        subj = mtool.load_subject(fixture_yaml)
        check(subj["kind"] == "level_source" and subj["level_id"] == fixture["meta"]["id"],
              "mtool.load_subject YAML basics")
        check(subj["sha256"] == hashlib.sha256(
            mtlvl_hash.canonical_json(fixture)).hexdigest(),
              "mtool.load_subject YAML canonical sha256")

    print(f"checks={checks} fails={fails}")
    return 1 if fails else 0


if __name__ == "__main__":
    raise SystemExit(main())
