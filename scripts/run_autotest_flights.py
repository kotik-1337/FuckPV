#!/usr/bin/env python3
"""run_autotest_flights.py — автономные полётные прогоны BF/CR без участия пользователя.

Запускает НЕ headless (обычное окно/GL) сценарии полёта из `mt_app.exe`,
одинаковые для сборок `output/fucking_logs/betaflight` и
`output/fucking_logs/cleanroom`, сохраняет CSV/Blackbox-логи в
`output/fucking_logs/autotest_logs/<test>/<backend>/` с пометкой `autotest`.
"""
from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_BUILD_ROOT = ROOT / "output" / "fucking_logs"
DEFAULT_OUT = DEFAULT_BUILD_ROOT / "autotest_logs_long"

# Длинные одинаковые сценарии для BF и CR: все оси, виражи, подъёмы/спуски,
# роллы, флипы (бочки/сальто), развороты и комбинированные манёвры.
# Реальные окно/GL, не headless.
TESTS = [
    {
        "name": "axes_5racing_bando",
        "scenario": "autotest-axes",
        "frames": 1900,
        "preset": "presets/drone_5_racing.json",
        "level": "levels/bando/bando.mtlvl",
        "throttle_us": 1242,
    },
    {
        "name": "acro_5racing_bando",
        "scenario": "autotest-acro",
        "frames": 3000,
        "preset": "presets/drone_5_racing.json",
        "level": "levels/bando/bando.mtlvl",
        "throttle_us": 1242,
    },
    {
        "name": "axes_7racing_bando",
        "scenario": "autotest-axes",
        "frames": 1900,
        "preset": "presets/drone_7_racing.json",
        "level": "levels/bando/bando.mtlvl",
        "throttle_us": 1380,
    },
    {
        "name": "acro_7racing_bando",
        "scenario": "autotest-acro",
        "frames": 3000,
        "preset": "presets/drone_7_racing.json",
        "level": "levels/bando/bando.mtlvl",
        "throttle_us": 1380,
    },
]

BACKENDS = ["betaflight", "cleanroom"]


def now_utc() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def run_one(build_root: Path, out_root: Path, backend: str, test: dict) -> dict:
    bdir = (build_root / backend).resolve()
    exe = bdir / "mt_app.exe"
    preset = (bdir / test["preset"]).resolve()
    level = (bdir / test["level"]).resolve()
    log_root = (out_root / test["name"] / backend).resolve()
    if log_root.exists():
        shutil.rmtree(log_root)
    log_root.mkdir(parents=True, exist_ok=True)
    cmd = [
        str(exe),
        "--start-flight",
        "--autotest",
        "--input", "synthetic",
        "--no-save",
        "--vsync", "0",
        "--width", "640",
        "--height", "360",
        "--scenario", test["scenario"],
        "--frames", str(test["frames"]),
        "--throttle-us", str(test.get("throttle_us", 1242)),
        "--preset", str(preset),
        "--level", str(level),
        f"--flight-log={log_root}",
    ]
    started = now_utc()
    try:
        r = subprocess.run(
            cmd,
            cwd=str(bdir),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=90,
        )
        rc, out, err = r.returncode, r.stdout, r.stderr
    except subprocess.TimeoutExpired as exc:
        rc = 124
        out = exc.stdout or ""
        err = (exc.stderr or "") + "\nTIMEOUT"
    finished = now_utc()
    stdout_path = log_root / "run.stdout.log"
    stderr_path = log_root / "run.stderr.log"
    stdout_path.write_text(out, encoding="utf-8")
    stderr_path.write_text(err, encoding="utf-8")

    metas = []
    for meta_path in sorted(log_root.glob("*/meta.json")):
        try:
            meta = json.loads(meta_path.read_text(encoding="utf-8"))
        except Exception as exc:
            meta = {"error": str(exc)}
        metas.append({
            "dir": str(meta_path.parent),
            "meta": meta,
            "csv": sorted(str(p.name) for p in meta_path.parent.glob("*.csv")),
            "bbl": sorted(str(p.name) for p in meta_path.parent.glob("*.bbl")),
        })

    ok = rc == 0
    checks = []
    checks.append((rc == 0, f"exit code {rc}"))
    checks.append(("ui_screen=flight" in out, "summary ui_screen=flight"))
    checks.append(("FLIGHT_LOG_SESSION" in out, "flight log session created"))
    checks.append((len(metas) > 0, "meta.json sessions present"))
    for m in metas:
        meta = m["meta"]
        checks.append((meta.get("autotest") is True, f"{m['dir']}: autotest=true"))
        checks.append((meta.get("backend") == backend, f"{m['dir']}: backend={backend}"))
        checks.append((meta.get("closed") is True, f"{m['dir']}: closed=true"))
        checks.append((int(meta.get("rows_total", 0)) > 100, f"{m['dir']}: rows_total"))
        csv_files = [p for p in Path(m["dir"]).glob("*.csv")]
        checks.append((len(csv_files) > 0, f"{m['dir']}: CSV exists"))
        for csv_file in csv_files:
            head = csv_file.read_text(encoding="utf-8", errors="replace")[:2000]
            checks.append(("# autotest=1" in head, f"{csv_file.name}: autotest header"))
        if backend == "betaflight":
            checks.append((len(m["bbl"]) > 0, f"{m['dir']}: .bbl exists"))
        else:
            checks.append((len(m["bbl"]) == 0, f"{m['dir']}: no .bbl in cleanroom"))
    expected_sessions = 1
    checks.append((len(metas) == expected_sessions,
                   f"sessions={len(metas)} (want {expected_sessions})"))
    for cond, desc in checks:
        if not cond:
            ok = False
            print(f"FAIL {test['name']}/{backend}: {desc}", file=sys.stderr)

    return {
        "autotest": True,
        "name": test["name"],
        "scenario": test["scenario"],
        "frames": test["frames"],
        "preset": test["preset"],
        "level": test["level"],
        "backend": backend,
        "exe": str(exe),
        "cmd": cmd,
        "started_utc": started,
        "finished_utc": finished,
        "returncode": rc,
        "ok": ok,
        "log_root": str(log_root),
        "stdout_log": str(stdout_path),
        "stderr_log": str(stderr_path),
        "sessions": metas,
        "checks": [{"ok": bool(c), "desc": d} for c, d in checks],
    }


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-root", default=str(DEFAULT_BUILD_ROOT))
    ap.add_argument("--out", default=str(DEFAULT_OUT))
    ap.add_argument("--backend", choices=BACKENDS + ["both"], default="both")
    ap.add_argument("--only", default="", help="фильтр имени теста (подстрока)")
    args = ap.parse_args()

    build_root = Path(args.build_root).resolve()
    out_root = Path(args.out).resolve()
    out_root.mkdir(parents=True, exist_ok=True)
    backends = BACKENDS if args.backend == "both" else [args.backend]
    tests = [t for t in TESTS if not args.only or args.only in t["name"]]
    if not tests:
        print("no tests matched", file=sys.stderr)
        return 2

    runs = []
    for test in tests:
        for backend in backends:
            print(f"RUN {test['name']} [{backend}] ...", flush=True)
            res = run_one(build_root, out_root, backend, test)
            print(f"  {'OK' if res['ok'] else 'FAIL'} rc={res['returncode']} "
                  f"sessions={len(res['sessions'])} log_root={res['log_root']}", flush=True)
            runs.append(res)

    manifest = {
        "autotest": True,
        "generated_by": "scripts/run_autotest_flights.py",
        "generated_utc": now_utc(),
        "mode": "windowed GL (not headless), synthetic input, --autotest",
        "airmode_note": (
            "BF build now runs with FEATURE_AIRMODE disabled by default "
            "(parity with cleanroom); logs are marked autotest. All logs prior "
            "to this autotest run are considered invalid."
        ),
        "invalid_before": "2026-12-25T23:22:00+07:00",
        "build_root": str(build_root),
        "out_root": str(out_root),
        "runs": runs,
        "all_ok": all(r["ok"] for r in runs),
    }
    manifest_path = out_root / "manifest.json"
    manifest_path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n",
                             encoding="utf-8")
    print(f"MANIFEST {manifest_path} all_ok={manifest['all_ok']}")
    return 0 if manifest["all_ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
