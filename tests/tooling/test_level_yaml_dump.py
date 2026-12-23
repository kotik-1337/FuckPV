#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""test_level_yaml_dump.py — T-156 tests for deterministic YAML emitter.

Covers:
  * plain safe_dump format reproduces the RESEARCH-10 reference:
    bando 90 120 B, race_ring 38 470 B, example_level 20 399 B; the
    bando reference SHA-256 matches output/bando-level.yaml;
  * anchors/aliases only for repeated containers with canonical_json >=75 B;
    small repeats are not interned (synthetic threshold boundary + real levels:
    bando 18/85, race_ring 8/56);
  * round-trip emitted YAML -> restricted loader -> canonical_json equals the
    source for example_level/race_ring/bando (plain and anchors); comments do
    not change canonical_json/source_hash;
  * byte-for-byte stability across repeated calls and PYTHONHASHSEED values;
  * CLI (`level_yaml_dump.py` and `mtool emit-yaml`), atomic write/--force,
    --no-anchors, --min-anchor-bytes, --stats, errors;
  * regression: emitted YAML compiles byte-identically to JSON for
    example_level and passes check-source against the committed .mtlvl.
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

BANDO_REFERENCE_SHA256 = "ed6fc851f1ba049184e47cb35999b8281dab18f7316f2395033dcc0585da7932"


def check(cond, msg):
    global checks, fails
    checks += 1
    if not cond:
        fails += 1
        print(f"FAIL: {msg}")


def run_tool(script: Path, args, cwd=None, env_extra=None):
    env = dict(os.environ)
    env["PYTHONUTF8"] = "1"
    env["MT_REF_RENDER"] = ""
    if env_extra:
        env.update(env_extra)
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

    dump_tool = tools_dir / "level_yaml_dump.py"
    mtool_tool = tools_dir / "mtool.py"
    build_tool = tools_dir / "mtlvl_build.py"

    sources = [
        ("example_level", repo_root / "tests" / "fixtures" / "mtlvl" / "example_level.json",
         20399, 0xe60c85054bfe1557),
        ("race_ring", repo_root / "levels" / "race_ring" / "level.json",
         38470, 0xd8405dad2886210c),
        ("bando", repo_root / "levels" / "bando" / "level.json",
         90120, 0x0b8842e57011ca06),
    ]
    docs = {}
    plain_texts = {}
    anchor_texts = {}
    for name, path, plain_bytes, expected_hash in sources:
        doc = json.loads(path.read_text(encoding="utf-8-sig"))
        docs[name] = doc
        canon = mtlvl_hash.canonical_json(doc)
        plain = dump_mod.dump_level_yaml(doc, anchors=False)
        anch = dump_mod.dump_level_yaml(doc)
        plain_texts[name] = plain
        anchor_texts[name] = anch
        check(len(plain.encode("utf-8")) == plain_bytes,
              f"{name}: plain YAML size {len(plain.encode('utf-8'))} != {plain_bytes}")
        check(dump_mod.dump_level_yaml_bytes(doc, anchors=False)
              == plain.encode("utf-8"),
              f"{name}: bytes helper matches str encode")
        # round-trip plain + anchors through the restricted loader
        for label, text in (("plain", plain), ("anchors", anch)):
            loaded = ly.loads_level_document(text)
            check(mtlvl_hash.canonical_json(loaded) == canon,
                  f"{name} {label}: canonical_json round-trip")
            check(mtlvl_hash.xxh64(mtlvl_hash.canonical_json(loaded), 0)
                  == expected_hash,
                  f"{name} {label}: source_hash {hex(expected_hash)}")
        # anchors are deterministic and must not alter canonical bytes
        check(anch == dump_mod.dump_level_yaml(doc),
              f"{name}: anchors emission deterministic (repeat call)")
        check(len(anch.encode("utf-8")) <= len(plain.encode("utf-8")),
              f"{name}: anchors do not grow output")
        # comments in YAML are ignored and do not change hashes
        commented = "# comment before\n" + anch + "# comment after\n"
        cdoc = ly.loads_level_document(commented)
        check(mtlvl_hash.canonical_json(cdoc) == canon,
              f"{name}: comments do not change canonical_json")

    # ---- reference reproduction (RESEARCH-10 output/bando-level.yaml) ----
    bando_plain = dump_mod.dump_level_yaml_bytes(docs["bando"], anchors=False)
    check(len(bando_plain) == 90120, f"bando reference size {len(bando_plain)}")
    check(hashlib.sha256(bando_plain).hexdigest() == BANDO_REFERENCE_SHA256,
          "bando plain YAML matches RESEARCH-10 output/bando-level.yaml sha256")
    check(bando_plain.startswith(b"format_version: '1.1'\nmeta:\n  id: bando\n"),
          "bando plain YAML starts with reference key order")

    # ---- anchors counts and threshold >=75 B ----
    expected_counts = {
        "example_level": (1, 1),
        "race_ring": (8, 56),
        "bando": (18, 85),
    }
    for name, (want_a, want_al) in expected_counts.items():
        stats = dump_mod.emitter_stats(anchor_texts[name])
        check((stats["anchors"], stats["aliases"]) == (want_a, want_al),
              f"{name}: anchors/aliases {stats['anchors']}/{stats['aliases']} "
              f"!= {want_a}/{want_al}")
        stats_plain = dump_mod.emitter_stats(plain_texts[name])
        check((stats_plain["anchors"], stats_plain["aliases"]) == (0, 0),
              f"{name}: plain output has no anchors/aliases")

    # threshold boundary: repeated subtree is anchored iff canonical size >= min
    small = {"a": 1, "b": 2}
    small_key = mtlvl_hash.canonical_json(small)
    check(len(small_key) < 75, f"synthetic small subtree size {len(small_key)}")
    small_doc = {"items": [small, small, small, small]}
    small_yaml = dump_mod.dump_level_yaml(small_doc)
    check(dump_mod.emitter_stats(small_yaml) == {"anchors": 0, "aliases": 0,
                                                 "bytes": len(small_yaml.encode("utf-8"))},
          f"small repeated subtree (<75 B) must not be anchored: "
          f"{dump_mod.emitter_stats(small_yaml)}")
    check(mtlvl_hash.canonical_json(ly.loads_level_document(small_yaml))
          == mtlvl_hash.canonical_json(small_doc), "small subtree round-trip")

    big = {"mode": "vertex", "cast_shadow": True, "receive_shadow": True,
           "material": "mat://concrete_wall", "v": "x" * 40}
    big_key = mtlvl_hash.canonical_json(big)
    check(len(big_key) >= 75, f"synthetic big subtree size {len(big_key)}")
    big_doc = {"items": [big, big, big]}
    # exact threshold boundary: len(big_key) anchors, len+1 does not
    y_at = dump_mod.dump_level_yaml(big_doc, min_anchor_bytes=len(big_key))
    st_at = dump_mod.emitter_stats(y_at)
    check(st_at["anchors"] == 1 and st_at["aliases"] == 2,
          f"threshold == canonical size must anchor: {st_at}")
    y_above = dump_mod.dump_level_yaml(big_doc, min_anchor_bytes=len(big_key) + 1)
    check(dump_mod.emitter_stats(y_above)["anchors"] == 0,
          "threshold above canonical size must not anchor")
    y_high = dump_mod.dump_level_yaml(docs["bando"], min_anchor_bytes=100000)
    check(dump_mod.emitter_stats(y_high)["anchors"] == 0,
          "huge threshold disables anchors")
    for label, text in (("at", y_at), ("above", y_above), ("high", y_high)):
        check(mtlvl_hash.canonical_json(ly.loads_level_document(text))
              == mtlvl_hash.canonical_json(big_doc if label != "high" else docs["bando"]),
              f"threshold case {label} round-trip")
    # 75 B constant and names a0..aN
    check(dump_mod.ANCHOR_MIN_BYTES == 75, "ANCHOR_MIN_BYTES == 75")
    check("&a0" in anchor_texts["bando"] and "&a17" in anchor_texts["bando"],
          "bando short anchor names a0..a17 present")
    check("&a18" not in anchor_texts["bando"],
          "bando anchor naming stops at a17")

    # direct convert_level_file API (JSON and YAML input)
    conv_json = dump_mod.convert_level_file(sources[0][1])
    check(conv_json == anchor_texts["example_level"],
          "convert_level_file JSON matches dump")
    conv_plain = dump_mod.convert_level_file(sources[0][1], anchors=False)
    check(conv_plain == plain_texts["example_level"],
          "convert_level_file anchors=False matches")
    with tempfile.TemporaryDirectory(prefix="t156_dump_") as td:
        tmp = Path(td)
        example_json = sources[0][1]
        example_mlvl = repo_root / "tests" / "fixtures" / "mtlvl" / "example_level.mtlvl"
        emitted = tmp / "example_level.yaml"
        # ---- CLI: default anchors, --force/--stats, no overwrite ----
        r = run_tool(dump_tool, [example_json, "-o", emitted, "--force", "--stats"])
        check(r.returncode == 0 and emitted.is_file(),
              f"CLI emit exit 0: {r.returncode} {r.stderr[:200]}")
        check(emitted.read_bytes() == anchor_texts["example_level"].encode("utf-8"),
              "CLI default anchors output matches API")
        check("emit-yaml: OK" in r.stdout, f"CLI stdout: {r.stdout[:120]}")
        try:
            stats = json.loads(r.stderr.strip().splitlines()[0])
            check(stats.get("anchors") == 1 and stats.get("aliases") == 1,
                  f"CLI --stats: {stats}")
        except Exception as exc:  # noqa: BLE001
            check(False, f"CLI --stats parse: {exc} stderr={r.stderr!r}")
        r = run_tool(dump_tool, [example_json, "-o", emitted])
        check(r.returncode == 3 and "MT-E-IO-EXISTS" in r.stderr,
              f"CLI refuses overwrite: {r.returncode} {r.stderr[:120]}")
        # --no-anchors matches reference plain output for bando
        bando_plain_out = tmp / "bando_plain.yaml"
        r = run_tool(dump_tool, [sources[2][1], "-o", bando_plain_out,
                                 "--no-anchors", "--force"])
        check(r.returncode == 0 and bando_plain_out.is_file(),
              f"CLI bando plain exit 0: {r.stderr[:120]}")
        if bando_plain_out.is_file():
            check(bando_plain_out.read_bytes() == bando_plain,
                  "CLI --no-anchors reproduces reference bando bytes")
        # mtool emit-yaml delegation
        mtool_out = tmp / "mtool_example.yaml"
        r = run_tool(mtool_tool, ["emit-yaml", example_json, "-o", mtool_out,
                                  "--force"])
        check(r.returncode == 0 and mtool_out.is_file()
              and mtool_out.read_bytes() == anchor_texts["example_level"].encode("utf-8"),
              f"mtool emit-yaml output: {r.returncode} {r.stderr[:200]}")
        r = run_tool(mtool_tool, ["emit-yaml", "--help"])
        check(r.returncode == 0 and "--min-anchor-bytes" in r.stdout
              and "--format" in r.stdout,
              "mtool emit-yaml help exposes options")
        # CLI --format yaml input + output equivalence
        r = run_tool(dump_tool, [emitted, "-o", tmp / "roundtrip.yaml", "--force"])
        check(r.returncode == 0, f"CLI YAML input exit 0: {r.stderr[:200]}")
        if (tmp / "roundtrip.yaml").is_file():
            check((tmp / "roundtrip.yaml").read_bytes()
                  == anchor_texts["example_level"].encode("utf-8"),
                  "YAML -> YAML emission stable")

        # ---- determinism across PYTHONHASHSEED / repeated runs ----
        out_a = tmp / "seed1.yaml"
        out_b = tmp / "seed42.yaml"
        ra = run_tool(dump_tool, [sources[2][1], "-o", out_a, "--force"],
                      env_extra={"PYTHONHASHSEED": "1"})
        rb = run_tool(dump_tool, [sources[2][1], "-o", out_b, "--force"],
                      env_extra={"PYTHONHASHSEED": "42"})
        check(ra.returncode == 0 and rb.returncode == 0,
              f"CLI seeds exit 0: {ra.stderr[:100]} {rb.stderr[:100]}")
        if out_a.is_file() and out_b.is_file():
            check(out_a.read_bytes() == out_b.read_bytes(),
                  "bando anchor YAML identical across PYTHONHASHSEED values")
            check(out_a.read_bytes() == anchor_texts["bando"].encode("utf-8"),
                  "CLI bando anchors match API")

        # ---- CLI errors ----
        r = run_tool(dump_tool, [tmp / "missing.json", "-o", tmp / "x.yaml"])
        check(r.returncode == 3 and "MT-E-IO-NOTFOUND" in r.stderr,
              f"missing input exit 3: {r.returncode} {r.stderr[:120]}")
        r = run_tool(dump_tool, [example_json, "--min-anchor-bytes", "0"])
        check(r.returncode == 1 and "MT-E-FORMAT" in r.stderr,
              f"bad threshold exit 1 MT-E-FORMAT: {r.returncode} {r.stderr[:120]}")
        bad_yaml = tmp / "bad.yaml"
        bad_yaml.write_text("a: 1\na: 2\n", encoding="utf-8")
        r = run_tool(dump_tool, [bad_yaml])
        check(r.returncode == 1 and "MT-E-FORMAT" in r.stderr
              and "line 2 col 1" in r.stderr,
              f"bad input YAML MT-E-FORMAT line:col: {r.stderr[:200]}")

        # ---- regression: emitted YAML compiles byte-identically to JSON ----
        json_mlvl = tmp / "example_json.mtlvl"
        yaml_mlvl = tmp / "example_yaml.mtlvl"
        rj = run_tool(build_tool, ["compile", example_json, "-o", json_mlvl, "--force"])
        ry = run_tool(build_tool, ["compile", emitted, "-o", yaml_mlvl, "--force"])
        check(rj.returncode == 0 and ry.returncode == 0,
              f"compile JSON/YAML emitted exit 0: {rj.stderr[:120]} {ry.stderr[:120]}")
        if json_mlvl.is_file() and yaml_mlvl.is_file():
            check(json_mlvl.read_bytes() == yaml_mlvl.read_bytes(),
                  "emitted YAML compile byte-identical to JSON")
            check(json_mlvl.read_bytes() == example_mlvl.read_bytes(),
                  "example_level compile unchanged vs committed .mtlvl")
        r = run_tool(build_tool, ["check-source", emitted, example_mlvl])
        check(r.returncode == 0 and "check-source: OK" in r.stdout,
              f"check-source emitted YAML OK: {r.stdout} {r.stderr[:120]}")

    print(f"checks={checks} fails={fails}")
    return 1 if fails else 0


if __name__ == "__main__":
    raise SystemExit(main())
