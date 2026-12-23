#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""test_level_yaml.py — T-154 tests for vendored PyYAML and restricted loader.

Covers:
  * vendored pure-Python PyYAML 6.0.5 in tools/_vendor/yaml (no C extension,
    MIT LICENSE present, vendored package actually loaded);
  * offline use without a system ``yaml`` package (subprocess with -I -S);
  * positive loading and canonical_json round-trip for example_level and the
    race_ring/bando levels, including source_hash equality and file loading
    (BOM/CRLF, Path API) plus anchors/aliases;
  * explicit scalar resolution: null/bool/int/finite float; yes/no/on/off,
    dates/times, 010, 1:30 and .inf/.nan stay strings; 1e5 is a float;
  * negative cases with LevelYAMLError code MT-E-FORMAT and line:col:
    multi-document input, unsafe/custom tags, merge keys, duplicate keys,
    non-string keys, non-finite floats, tabs, bad indentation, empty input,
    recursive/undefined aliases and duplicate anchors;
  * limits: nesting depth, expanded canonical_json size, alias bomb;
  * AST guard: no yaml.load / Loader / FullLoader / UnsafeLoader usage.
"""
from __future__ import annotations

import argparse
import ast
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


def expect_error(func, label, *, fragment=None, line=None, col=None):
    try:
        func()
    except Exception as exc:  # LevelYAMLError is checked below
        if not isinstance(exc, Exception):
            check(False, f"{label}: non-exception {exc!r}")
            return
        if not hasattr(exc, "code") or not hasattr(exc, "line") or not hasattr(exc, "col"):
            check(False, f"{label}: expected LevelYAMLError, got {type(exc).__name__}: {exc}")
            return
        check(isinstance(exc, ValueError), f"{label}: not a ValueError subclass")
        check(exc.code == "MT-E-FORMAT", f"{label}: code {exc.code!r}")
        check(isinstance(exc.line, int) and exc.line >= 1,
              f"{label}: line must be 1-based int, got {exc.line!r} ({exc})")
        check(isinstance(exc.col, int) and exc.col >= 1,
              f"{label}: col must be 1-based int, got {exc.col!r} ({exc})")
        if fragment is not None:
            check(fragment.lower() in str(exc).lower(),
                  f"{label}: {fragment!r} not in error {str(exc)!r}")
        if line is not None:
            check(exc.line == line, f"{label}: line {exc.line} != {line} ({exc})")
        if col is not None:
            check(exc.col == col, f"{label}: col {exc.col} != {col} ({exc})")
        return exc
    check(False, f"{label}: expected MT-E-FORMAT error, but no exception was raised")


def expect_value(text, key, expected_type, expected_value, label):
    doc = ly.loads_level_document(text)
    value = doc[key]
    check(type(value) is expected_type,
          f"{label}: type {type(value).__name__}, expected {expected_type.__name__}")
    check(value == expected_value, f"{label}: value {value!r} != {expected_value!r}")


def main() -> int:
    global ly
    ap = argparse.ArgumentParser()
    ap.add_argument("--tools", default=str(Path(__file__).resolve().parents[2] / "tools"))
    args = ap.parse_args()
    tools_dir = Path(args.tools).resolve()
    repo_root = tools_dir.parent
    if str(tools_dir) not in sys.path:
        sys.path.insert(0, str(tools_dir))
    import level_yaml as ly  # noqa: E402
    import mtlvl_hash  # noqa: E402

    vendor_root = tools_dir / "_vendor" / "yaml"
    # --- vendored package (no C extension, license, version) ---
    check(vendor_root.is_dir(), f"vendor dir missing: {vendor_root}")
    py_files = sorted(p.name for p in vendor_root.glob("*.py"))
    check("__init__.py" in py_files and "loader.py" in py_files,
          f"vendored PyYAML .py files missing: {py_files}")
    binaries = [p for p in vendor_root.rglob("*")
                if p.suffix.lower() in (".pyd", ".so", ".dll", ".dylib")]
    check(not binaries, f"vendor contains C extension binaries: {binaries}")
    lic = vendor_root / "LICENSE"
    check(lic.is_file(), "vendored PyYAML LICENSE missing")
    if lic.is_file():
        lic_text = lic.read_text(encoding="utf-8")
        check("Permission is hereby granted" in lic_text, "PyYAML LICENSE text")
        check("Ingy" in lic_text and "Kirill Simonov" in lic_text,
              "PyYAML LICENSE copyright holders")
    check((repo_root / "LICENSES" / "MIT.txt").is_file(), "LICENSES/MIT.txt missing")
    check(ly._yaml.__version__ == "6.0.5",
          f"vendored PyYAML version {ly._yaml.__version__}")
    yaml_file = Path(ly._yaml.__file__).resolve()
    check(vendor_root.resolve() in yaml_file.parents,
          f"vendored yaml not loaded from _vendor: {yaml_file}")
    check(getattr(ly._yaml, "__name__", "") == "_mt_vendor_yaml",
          f"vendored package name {getattr(ly._yaml, '__name__', None)!r}")
    check(ly._yaml.__with_libyaml__ is False,
          "vendored PyYAML must not load libyaml/C extension")
    check(issubclass(ly.RestrictedLoader, ly._yaml.SafeLoader),
          "RestrictedLoader must subclass vendored SafeLoader")
    check("tag:yaml.org,2002:merge" not in ly.RestrictedLoader.yaml_constructors,
          "merge tag must not have a constructor")
    check(set(ly.RestrictedLoader.yaml_constructors) - {None} == set(ly.ALLOWED_TAGS),
          "only JSON-compatible core tags may have constructors")

    # --- offline/vendored without system yaml ---
    probe = (
        "import sys, importlib.util\n"
        f"sys.path.insert(0, {str(tools_dir)!r})\n"
        "assert importlib.util.find_spec('yaml') is None, 'system yaml is visible'\n"
        "import level_yaml as ly\n"
        "assert ly._yaml.__version__ == '6.0.5', ly._yaml.__version__\n"
        "assert ly._yaml.__with_libyaml__ is False\n"
        "assert 'yaml' not in sys.modules or sys.modules['yaml'] is None\n"
        "doc = ly.loads_level_document('a: 1\\nb: [true, 2.5, null]\\n')\n"
        "assert doc == {'a': 1, 'b': [True, 2.5, None]}, doc\n"
        "print('OFFLINE_OK')\n"
    )
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    proc = subprocess.run(
        [sys.executable, "-I", "-S", "-c", probe],
        capture_output=True, text=True, encoding="utf-8", errors="replace", env=env)
    check(proc.returncode == 0 and "OFFLINE_OK" in proc.stdout,
          f"offline/vendored probe failed rc={proc.returncode}: "
          f"{proc.stdout!r} {proc.stderr[-500:]!r}")
    check(proc.returncode != 0 or proc.stderr.strip() == "",
          f"offline probe wrote stderr: {proc.stderr[:300]!r}")

    # --- positive round-trips: example_level, race_ring, bando ---
    cases = [
        (repo_root / "tests" / "fixtures" / "mtlvl" / "example_level.json",
         0xe60c85054bfe1557),
        (repo_root / "levels" / "race_ring" / "level.json", 0xd8405dad2886210c),
        (repo_root / "levels" / "bando" / "level.json", 0x0b8842e57011ca06),
    ]
    for json_path, expected_hash in cases:
        if not json_path.is_file():
            check(False, f"missing level source: {json_path}")
            continue
        raw_doc = json.loads(json_path.read_text(encoding="utf-8-sig"))
        expected_canon = mtlvl_hash.canonical_json(raw_doc)
        yaml_text = ly._yaml.safe_dump(
            raw_doc, sort_keys=False, allow_unicode=True,
            default_flow_style=None, width=120)
        loaded = ly.loads_level_document(yaml_text)
        got_canon = mtlvl_hash.canonical_json(loaded)
        check(got_canon == expected_canon,
              f"{json_path.name}: canonical_json round-trip mismatch")
        check(got_canon == mtlvl_hash.canonical_json(loaded),
              f"{json_path.name}: canonical_json deterministic")
        check(mtlvl_hash.xxh64(got_canon, 0) == expected_hash,
              f"{json_path.name}: source_hash mismatch "
              f"{hex(mtlvl_hash.xxh64(got_canon, 0))} != {hex(expected_hash)}")
        # file loading via Path and str, with BOM + CRLF
        with tempfile.TemporaryDirectory() as td:
            ypath = Path(td) / (json_path.stem + ".yaml")
            ypath.write_bytes(b"\xef\xbb\xbf" + yaml_text.replace("\n", "\r\n").encode("utf-8"))
            from_file = ly.load_level_document(ypath)
            check(mtlvl_hash.canonical_json(from_file) == expected_canon,
                  f"{json_path.name}: file round-trip mismatch")
            check(ly.load_level_document(str(ypath)) == from_file,
                  f"{json_path.name}: str path mismatch")

    # --- comments, anchors/aliases, quoted keys ---
    yaml_anchor = """\
# leading comment
base: &base
  mode: vertex      # trailing comment
  cast_shadow: true
  opts: [1, 2.5, null]
a: *base
b: *base
list: &lst [x, y]
list2: *lst
"1": quoted numeric key
"""
    doc = ly.loads_level_document(yaml_anchor)
    check(doc["base"] == {"mode": "vertex", "cast_shadow": True, "opts": [1, 2.5, None]},
          f"anchor base: {doc.get('base')}")
    check(doc["a"] == doc["base"] and doc["b"] == doc["base"],
          "alias values must equal anchored value")
    check(doc["a"] is doc["base"], "alias should reuse anchored object identity")
    check(doc["list2"] == ["x", "y"], f"alias list: {doc.get('list2')}")
    check(doc["1"] == "quoted numeric key", "quoted numeric key must be a string key")
    check("#" not in doc["base"]["mode"], "comments must not enter object model")
    expected_anchor = {
        "base": {"mode": "vertex", "cast_shadow": True, "opts": [1, 2.5, None]},
        "a": {"mode": "vertex", "cast_shadow": True, "opts": [1, 2.5, None]},
        "b": {"mode": "vertex", "cast_shadow": True, "opts": [1, 2.5, None]},
        "list": ["x", "y"], "list2": ["x", "y"], "1": "quoted numeric key",
    }
    check(mtlvl_hash.canonical_json(doc) == mtlvl_hash.canonical_json(expected_anchor),
          "anchors/aliases/comment canonical_json mismatch")

    # --- explicit resolver: JSON-compatible scalars only ---
    scalar_yaml = """\
n1: ~
n2: null
n3: NULL
n4:
b1: true
b2: False
b3: TRUE
i1: 0
i2: -42
i3: +7
f1: 1.5
f2: -0.25
f3: 1e5
f4: .5
f5: 1.
s_yes: yes
s_no: no
s_on: on
s_off: off
s_date: 2026-12-16
s_dt: 2026-12-16T10:00:00Z
s_010: 010
s_oct: 0o10
s_hex: 0x10
s_under: 1_000
s_time: 1:30
s_inf: .inf
s_ninf: -.Inf
s_nan: .NaN
q_yes: "yes"
q_date: '2026-12-16'
q_010: "010"
q_inf: ".inf"
"""
    sv = ly.loads_level_document(scalar_yaml)
    for k in ("n1", "n2", "n3", "n4"):
        check(sv[k] is None, f"null resolution {k}: {sv[k]!r}")
    check(sv["b1"] is True and sv["b2"] is False and sv["b3"] is True,
          f"bool resolution: {[sv[k] for k in ('b1', 'b2', 'b3')]}")
    for k, exp in (("i1", 0), ("i2", -42), ("i3", 7)):
        check(type(sv[k]) is int and sv[k] == exp, f"int resolution {k}: {sv[k]!r}")
    for k, exp in (("f1", 1.5), ("f2", -0.25), ("f3", 100000.0), ("f4", 0.5), ("f5", 1.0)):
        check(type(sv[k]) is float and sv[k] == exp, f"float resolution {k}: {sv[k]!r}")
    for k, exp in (
        ("s_yes", "yes"), ("s_no", "no"), ("s_on", "on"), ("s_off", "off"),
        ("s_date", "2026-12-16"), ("s_dt", "2026-12-16T10:00:00Z"),
        ("s_010", "010"), ("s_oct", "0o10"), ("s_hex", "0x10"), ("s_under", "1_000"),
        ("s_time", "1:30"), ("s_inf", ".inf"), ("s_ninf", "-.Inf"),
        ("s_nan", ".NaN"), ("q_yes", "yes"), ("q_date", "2026-12-16"),
        ("q_010", "010"), ("q_inf", ".inf"),
    ):
        check(type(sv[k]) is str and sv[k] == exp,
              f"ambiguous/quoted scalar {k}: {sv[k]!r} ({type(sv[k]).__name__})")

    # --- negative: unsafe/custom tags ---
    tag_cases = [
        ("python-apply", '!!python/object/apply:os.system ["echo pwned"]\n'),
        ("python-new", '!!python/object/new:os.system []\n'),
        ("python-name", "!!python/name:os.system\n"),
        ("tag-timestamp", "a: !!timestamp 2026-12-16\n"),
        ("tag-binary", "a: !!binary aGk=\n"),
        ("tag-set", "a: !!set {x: null}\n"),
        ("tag-omap", "a: !!omap [x: 1]\n"),
        ("tag-pairs", "a: !!pairs [x: 1]\n"),
        ("tag-custom", "a: !foo 1\n"),
        ("tag-uri", "a: !<tag:example.com,2026:foo> 1\n"),
        ("tag-merge-value", "a: !!merge x\n"),
        ("float-inf", "a: !!float .inf\n"),
        ("float-nan", "a: !!float .nan\n"),
        ("int-hex", "a: !!int 0x10\n"),
        ("int-octal", "a: !!int 010\n"),
        ("int-underscore", "a: !!int 1_000\n"),
        ("bool-yes", "a: !!bool yes\n"),
        ("null-bad", "a: !!null foo\n"),
    ]
    for label, text in tag_cases:
        expect_error(lambda t=text: ly.loads_level_document(t), label,
                     fragment="tag" if label.startswith(("python", "tag-")) else None)
    expect_error(lambda: ly.loads_level_document("base: &b {x: 1}\nitem:\n  <<: *b\n"),
                 "merge-key", fragment="merge")
    expect_error(lambda: ly.loads_level_document("base: &b {x: 1}\nitem:\n  <<: [*b]\n"),
                 "merge-key-list", fragment="merge")

    # --- negative: duplicate keys and non-string keys ---
    expect_error(lambda: ly.loads_level_document("a: 1\na: 2\n"),
                 "duplicate-root", fragment="duplicate", line=2, col=1)
    expect_error(lambda: ly.loads_level_document("x:\n  a: 1\n  a: 2\n"),
                 "duplicate-nested", fragment="duplicate", line=3, col=3)
    expect_error(lambda: ly.loads_level_document("a: {b: 1, b: 2}\n"),
                 "duplicate-flow", fragment="duplicate", line=1)
    expect_error(lambda: ly.loads_level_document("- {k: 1, k: 2}\n"),
                 "duplicate-in-seq", fragment="duplicate", line=1)
    for label, text in (
        ("int-key", "1: a\n"),
        ("neg-int-key", "-1: a\n"),
        ("bool-key", "true: a\n"),
        ("null-key", "null: a\n"),
        ("tilde-key", "~: a\n"),
        ("float-key", "1.5: a\n"),
        ("seq-key", "[a, b]: 1\n"),
        ("map-key", "{a: 1}: 2\n"),
        ("alias-int-key", "k: &k 1\n*x: 1\n"),
    ):
        if label == "alias-int-key":
            # alias as key is fine for strings; use an int alias key instead
            text = "k: &k 1\n? *k\n: 1\n"
        expect_error(lambda t=text: ly.loads_level_document(t), label,
                     fragment="keys must be strings")

    # --- negative: multi-doc, empty document, syntax ---
    expect_error(lambda: ly.loads_level_document("a: 1\n---\na: 2\n"),
                 "multi-doc", fragment="one YAML document", line=2, col=1)
    expect_error(lambda: ly.loads_level_document("---\na: 1\n...\n---\nb: 2\n"),
                 "multi-doc-end", fragment="one YAML document")
    expect_error(lambda: ly.loads_level_document(""), "empty-stream",
                 fragment="one YAML document", line=1, col=1)
    expect_error(lambda: ly.loads_level_document("# only a comment\n"), "comments-only",
                 fragment="one YAML document", line=1, col=1)
    expect_error(lambda: ly.loads_level_document("a:\n\tb: 1\n"), "tab-indent",
                 fragment="yaml error", line=2)
    expect_error(lambda: ly.loads_level_document("a:\n  b: 1\n c: 2\n"), "bad-indent",
                 fragment="yaml error", line=3)
    expect_error(lambda: ly.loads_level_document("a: [1, 2\n"), "unclosed-flow",
                 fragment="yaml error")
    expect_error(lambda: ly.loads_level_document("a: *missing\n"), "undefined-alias",
                 fragment="alias", line=1)
    expect_error(lambda: ly.loads_level_document("a: &x 1\nb: &x 2\n"), "duplicate-anchor",
                 fragment="anchor")
    expect_error(lambda: ly.loads_level_document("a: &a [*a]\n"), "recursive-alias",
                 fragment="recursive", line=1)

    # --- limits: depth, canonical size, alias bomb ---
    expected_deep = 1
    for _ in range(20):
        expected_deep = [expected_deep]
    deep_ok = ly.loads_level_document("[" * 20 + "1" + "]" * 20,
                                      max_depth=21)
    check(deep_ok == expected_deep, "depth within limit must load")
    expect_error(lambda: ly.loads_level_document("[" * 80 + "1" + "]" * 80),
                 "depth-default", fragment="depth")
    expect_error(lambda: ly.loads_level_document("a: {b: {c: 1}}", max_depth=3),
                 "depth-custom", fragment="depth")
    expect_error(lambda: ly.loads_level_document("a: 1", max_canonical_bytes=5),
                 "size-custom", fragment="expanded canonical json")
    expect_error(lambda: ly.loads_level_document('a: "' + "x" * 100 + '"',
                                                 max_canonical_bytes=50),
                 "size-string", fragment="expanded canonical json")
    bomb = (
        "a: &a [x,x,x,x,x,x,x,x,x,x]\n"
        "b: &b [*a,*a,*a,*a,*a,*a,*a,*a,*a,*a]\n"
        "c: &c [*b,*b,*b,*b,*b,*b,*b,*b,*b,*b]\n"
        "d: &d [*c,*c,*c,*c,*c,*c,*c,*c,*c,*c]\n"
        "e: &e [*d,*d,*d,*d,*d,*d,*d,*d,*d,*d]\n"
        "f: [*e,*e,*e,*e,*e,*e,*e,*e,*e,*e]\n"
    )
    expect_error(lambda: ly.loads_level_document(bomb), "alias-bomb",
                 fragment="expanded canonical json", line=6)
    # small limits permit small docs but reject modest expansion
    check(ly.loads_level_document("a: [1, 2]", max_depth=4, max_canonical_bytes=64)
          == {"a": [1, 2]}, "custom limits allow small document")

    # --- file errors: invalid UTF-8, path loading ---
    with tempfile.TemporaryDirectory() as td:
        bad = Path(td) / "bad.yaml"
        bad.write_bytes(b"a: 1\nb: \xff\xfe\n")
        expect_error(lambda: ly.load_level_document(bad), "invalid-utf8",
                     fragment="utf-8", line=2)
        empty = Path(td) / "empty.yaml"
        empty.write_bytes(b"")
        expect_error(lambda: ly.load_level_document(empty), "empty-file",
                     fragment="one YAML document", line=1, col=1)

    # --- AST guard: forbidden PyYAML loaders ---
    lvl_src = (tools_dir / "level_yaml.py").read_text(encoding="utf-8")
    tree = ast.parse(lvl_src)
    forbidden_names = {"Loader", "FullLoader", "UnsafeLoader", "CLoader",
                       "CFullLoader", "CUnsafeLoader"}
    for node in ast.walk(tree):
        if isinstance(node, ast.Attribute):
            check(node.attr not in forbidden_names,
                  f"forbidden PyYAML loader attribute: {node.attr}")
            if node.attr == "load":
                check(False, "yaml.load call is forbidden in level_yaml.py")
        elif isinstance(node, ast.Name):
            check(node.id not in forbidden_names,
                  f"forbidden PyYAML loader name: {node.id}")
        elif isinstance(node, ast.Call):
            func = node.func
            if isinstance(func, ast.Name) and func.id == "load":
                check(False, "unqualified load() call is forbidden in level_yaml.py")

    print(f"checks={checks} fails={fails}")
    return 1 if fails else 0


if __name__ == "__main__":
    raise SystemExit(main())
