#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""pid_tune.py — T-223 universal offline PID tuning CLI (algorithm v2, T-251).

Commands:
  analyze                 descriptor + BF 4.5.1 sessions + profile → metrics,
                          constraints, coordinate-descent search, holdout,
                          generalization, verdict + JSON/Markdown reports
  ab                      deterministic A/B comparison of two profiles
  metrics                 metrics-only diagnostics (no search)
  descriptor-from-preset  convert presets/drone_*.json → drone_descriptor_v1

Python stdlib only.  No drone-class branching: class/name are report labels.
Exit codes: 0 ok (including non-PASS verdict reports), 1 input/IO error,
2 argument/usage error, 3 descriptor/format error.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from pid_tuning import config as cfgmod  # noqa: E402
from pid_tuning import descriptor as descm  # noqa: E402
from pid_tuning import logio, metrics as met, pipeline, plant as plantmod  # noqa: E402


def _load_input(args) -> tuple[dict, list[dict], dict, str | None, str | None, str | None]:
    descriptor = None
    desc_src = None
    sessions_dir = None
    profile_path = None
    if getattr(args, "input", None):
        base = Path(args.input)
        if not base.is_dir():
            raise logio.SessionError(f"input dir not found: {base}")
        dpath = base / "descriptor.json"
        if dpath.exists():
            descriptor = descm.load_descriptor(dpath)
            desc_src = str(dpath)
        sessions_dir = base / "sessions" if (base / "sessions").is_dir() else base
        if (base / "profile.json").exists():
            profile_path = base / "profile.json"
    if getattr(args, "descriptor", None):
        descriptor = descm.load_descriptor(args.descriptor)
        desc_src = str(args.descriptor)
    if getattr(args, "sessions", None):
        sessions_dir = args.sessions
    if getattr(args, "profile", None):
        profile_path = args.profile
    if descriptor is None:
        raise logio.SessionError("descriptor not found (use --descriptor or --input <dir>)")
    if sessions_dir is None:
        raise logio.SessionError("sessions not found (use --sessions or --input <dir>)")
    sessions = logio.load_sessions_dir(sessions_dir)
    profile = logio.load_profile(profile_path)
    return descriptor, sessions, profile, desc_src, str(sessions_dir), str(profile_path) if profile_path else None


def _config_from_args(args) -> dict:
    overrides = {}
    if getattr(args, "seed", None) is not None:
        overrides["seed"] = int(args.seed)
    if getattr(args, "search", None) == "none":
        overrides["search"] = {"max_evals": 0, "enabled_families": []}
    if getattr(args, "max_evals", None) is not None:
        overrides.setdefault("search", {})["max_evals"] = int(args.max_evals)
    if getattr(args, "config_json", None):
        extra = json.loads(Path(args.config_json).read_text(encoding="utf-8"))
        overrides = _deep_merge_dict(overrides, extra)
    return cfgmod.default_config(overrides)


def _deep_merge_dict(a: dict, b: dict) -> dict:
    out = dict(a)
    for k, v in b.items():
        if isinstance(v, dict) and isinstance(out.get(k), dict):
            out[k] = _deep_merge_dict(out[k], v)
        else:
            out[k] = v
    return out


def _check_version(args) -> int | None:
    v = getattr(args, "algorithm_version", "v2")
    if v not in ("v2", "pid_algorithm_v2"):
        print(f"pid_tune: unsupported --algorithm-version {v!r} (only v2/pid_algorithm_v2)",
              file=sys.stderr)
        return 2
    return None


def cmd_analyze(args) -> int:
    rc = _check_version(args)
    if rc is not None:
        return rc
    try:
        descriptor, sessions, profile, desc_src, sess_src, prof_src = _load_input(args)
        cfg = _config_from_args(args)
        report = pipeline.run_analysis(
            descriptor, sessions, profile, cfg,
            descriptor_source=desc_src, session_source=sess_src, profile_source=prof_src)
        written = pipeline.write_outputs(report, args.out, args.md)
        print(f"verdict: {report['verdict']}")
        if report.get("verdict_reasons"):
            print("reasons: " + ", ".join(report["verdict_reasons"]))
        print(f"descriptor: {report['descriptor'].get('id')} "
              f"level={report['descriptor'].get('completeness', {}).get('level')}")
        if report.get("search"):
            print(f"search: evals={report['search'].get('evaluations')} "
                  f"J {report['search'].get('j_baseline_val', {}).get('value')} -> "
                  f"{report['search'].get('j_candidate_val', {}).get('value')}")
        for p in written:
            print(f"written: {p}")
        return 0
    except descm.DescriptorError as exc:
        print(f"pid_tune: descriptor error: {exc}", file=sys.stderr)
        return 3
    except (logio.SessionError, OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"pid_tune: error: {exc}", file=sys.stderr)
        return 1


def cmd_ab(args) -> int:
    rc = _check_version(args)
    if rc is not None:
        return rc
    try:
        descriptor, sessions, _, desc_src, _, _ = _load_input(args)
        profile_a = logio.load_profile(args.profile_a)
        profile_b = logio.load_profile(args.profile_b)
        cfg = _config_from_args(args)
        report = pipeline.run_ab(descriptor, sessions, profile_a, profile_b, cfg)
        if args.out:
            p = Path(args.out)
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(pipeline.canonical_json(report), encoding="utf-8")
            print(f"written: {p}")
        print(f"verdict: {report.get('verdict')}")
        if report.get("reasons"):
            print("reasons: " + ", ".join(report["reasons"]))
        return 0
    except descm.DescriptorError as exc:
        print(f"pid_tune: descriptor error: {exc}", file=sys.stderr)
        return 3
    except (logio.SessionError, OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"pid_tune: error: {exc}", file=sys.stderr)
        return 1


def cmd_metrics(args) -> int:
    rc = _check_version(args)
    if rc is not None:
        return rc
    try:
        descriptor, sessions, profile, desc_src, sess_src, prof_src = _load_input(args)
        cfg = _config_from_args(args)
        plant = plantmod.derive_plant(descriptor, cfg=cfg)
        per = []
        for s in sessions:
            m = met.analyze_session(s, descriptor, profile, cfg)
            per.append({"session_id": s["id"], "metrics": m})
        combined = met.combine_metrics([p["metrics"] for p in per], cfg)
        out = {
            "schema_version": "pid_metrics_v2",
            "descriptor": {"id": descriptor.get("id"),
                           "completeness": descm.completeness(descriptor)},
            "plant": plant,
            "sessions": per,
            "combined": combined,
            "summary": met.metric_summary(combined),
        }
        text = pipeline.canonical_json(out)
        if args.out:
            p = Path(args.out)
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(text, encoding="utf-8")
            print(f"written: {p}")
        else:
            sys.stdout.write(text)
        return 0
    except descm.DescriptorError as exc:
        print(f"pid_tune: descriptor error: {exc}", file=sys.stderr)
        return 3
    except (logio.SessionError, OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"pid_tune: error: {exc}", file=sys.stderr)
        return 1


def cmd_descriptor_from_preset(args) -> int:
    try:
        raw = json.loads(Path(args.preset).read_text(encoding="utf-8"))
        desc = descm.descriptor_from_preset(
            raw, preset_id=args.id or Path(args.preset).stem,
            sample_rate_hz=args.sample_rate_hz, tick_rate_hz=args.tick_rate_hz)
        text = json.dumps(desc, sort_keys=True, ensure_ascii=False, indent=2) + "\n"
        if args.out:
            p = Path(args.out)
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(text, encoding="utf-8")
            print(f"written: {p} (level={descm.completeness(desc)['level']})")
        else:
            sys.stdout.write(text)
        return 0
    except (OSError, json.JSONDecodeError, descm.DescriptorError) as exc:
        print(f"pid_tune: error: {exc}", file=sys.stderr)
        return 1


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="T-223 universal offline PID tuning (algorithm v2)")
    sub = ap.add_subparsers(dest="cmd", required=True)

    def add_common(p, *, with_profile=True):
        p.add_argument("--input", default=None,
                       help="drone dir with descriptor.json, sessions/, profile.json")
        p.add_argument("--descriptor", default=None)
        p.add_argument("--sessions", default=None)
        if with_profile:
            p.add_argument("--profile", default=None)
        p.add_argument("--algorithm-version", default="v2",
                       help="v2 / pid_algorithm_v2 (default)")
        p.add_argument("--seed", type=int, default=None)
        p.add_argument("--config-json", default=None)

    p = sub.add_parser("analyze", help="full pipeline + search + reports")
    add_common(p)
    p.add_argument("--out", default=None, help="JSON report path")
    p.add_argument("--md", default=None, help="Markdown report path")
    p.add_argument("--search", choices=["coordinate", "none"], default="coordinate")
    p.add_argument("--max-evals", type=int, default=None)
    p.set_defaults(func=cmd_analyze)

    p = sub.add_parser("ab", help="deterministic A/B comparison")
    add_common(p, with_profile=False)
    p.add_argument("--profile-a", required=True)
    p.add_argument("--profile-b", required=True)
    p.add_argument("--out", default=None)
    p.add_argument("--search", choices=["coordinate", "none"], default="none")
    p.add_argument("--max-evals", type=int, default=None)
    p.set_defaults(func=cmd_ab)

    p = sub.add_parser("metrics", help="metrics only (no search)")
    add_common(p)
    p.add_argument("--out", default=None)
    p.add_argument("--search", choices=["coordinate", "none"], default="none")
    p.add_argument("--max-evals", type=int, default=None)
    p.set_defaults(func=cmd_metrics)

    p = sub.add_parser("descriptor-from-preset",
                       help="convert pt_drone preset to drone_descriptor_v1")
    p.add_argument("--preset", required=True)
    p.add_argument("--out", default=None)
    p.add_argument("--id", default=None)
    p.add_argument("--sample-rate-hz", type=float, default=1000.0)
    p.add_argument("--tick-rate-hz", type=float, default=8000.0)
    p.set_defaults(func=cmd_descriptor_from_preset)

    args = ap.parse_args(argv)
    return int(args.func(args))


if __name__ == "__main__":
    sys.exit(main())
