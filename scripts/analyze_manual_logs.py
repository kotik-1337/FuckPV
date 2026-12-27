#!/usr/bin/env python3
"""analyze_manual_logs.py — разбор ручных логов BF/CR в output/fucking_logs."""
from __future__ import annotations

import csv
import json
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / "output" / "fucking_logs"
OUT = BASE / "manual_logs_analysis.json"
COLS = ["t_ms", "wall_time", "wall_ms", "rc_a", "rc_e", "rc_t", "rc_r",
        "roll", "pitch", "yaw", "armed", "status",
        "m0", "m1", "m2", "m3", "dshot0", "dshot1", "dshot2", "dshot3"]
DPS = 57.29577951308232


def pctl(vals, p):
    if not vals:
        return 0.0
    s = sorted(vals)
    return s[min(len(s) - 1, max(0, int(round((len(s) - 1) * p))))]


def corr_slope(xs, ys):
    n = len(xs)
    if n < 3:
        return None, None
    mx = sum(xs) / n
    my = sum(ys) / n
    sx = sum((x - mx) ** 2 for x in xs)
    sy = sum((y - my) ** 2 for y in ys)
    if sx == 0 or sy == 0:
        return None, None
    cov = sum((x - mx) * (y - my) for x, y in zip(xs, ys))
    return cov / math.sqrt(sx * sy), cov / sx


def parse_meta_dir(d: Path):
    m = json.loads((d / "meta.json").read_text(encoding="utf-8"))
    return m


def analyze_dir(d: Path):
    m = parse_meta_dir(d)
    csv_path = d / "flight.csv"
    lines = csv_path.read_text(encoding="utf-8", errors="replace").splitlines()
    events = []
    hi = None
    for i, l in enumerate(lines):
        if l.startswith("t_ms,"):
            hi = i
            break
    header = lines[hi].split(",") if hi is not None else COLS
    last_t = None
    for i, l in enumerate(lines):
        if l.startswith("# event="):
            events.append({"t_ms": last_t, "text": l.strip()})
        elif hi is not None and i > hi and l and not l.startswith("#"):
            p = l.split(",", 1)
            if p[0]:
                last_t = p[0]
    first_crash_ms = None
    for e in events:
        if "event=crash" in e["text"] and e["t_ms"] is not None:
            first_crash_ms = float(e["t_ms"])
            break

    def new_acc():
        return {
            "rows": 0, "armed": 0,
            "rc_min": {k: 10**9 for k in ("rc_a", "rc_e", "rc_t", "rc_r")},
            "rc_max": {k: -1 for k in ("rc_a", "rc_e", "rc_t", "rc_r")},
            "active": {"rc_a": 0, "rc_e": 0, "rc_r": 0},
            "full": {"rc_a": 0, "rc_e": 0, "rc_r": 0},
            "thr_high": 0, "thr_low": 0,
            "sat": 0,
            "gyro": {"roll": [], "pitch": [], "yaw": []},
            "xs": {"roll": [], "pitch": [], "yaw": []},
            "ys": {"roll": [], "pitch": [], "yaw": []},
            "status": {},
        }

    full = new_acc()
    pre = new_acc()
    armed_prev = False
    for l in lines[hi + 1:]:
        if not l or l.startswith("#"):
            continue
        q = l.split(",")
        if len(q) != len(header):
            continue
        row = dict(zip(header, q))
        try:
            t = float(row["t_ms"])
            vals = {k: (row[k] if k in ("wall_time", "status") else float(row[k])) for k in COLS}
        except Exception:
            continue
        in_pre = first_crash_ms is None or t < first_crash_ms
        for acc in (full, pre) if in_pre else (full,):
            acc["rows"] += 1
            for k in ("rc_a", "rc_e", "rc_t", "rc_r"):
                v = vals[k]
                if v < acc["rc_min"][k]:
                    acc["rc_min"][k] = v
                if v > acc["rc_max"][k]:
                    acc["rc_max"][k] = v
            for k in ("rc_a", "rc_e", "rc_r"):
                v = vals[k]
                if abs(v - 1500.0) >= 100.0:
                    acc["active"][k] += 1
                if v <= 1050.0 or v >= 1950.0:
                    acc["full"][k] += 1
            if vals["rc_t"] >= 1800.0:
                acc["thr_high"] += 1
            if vals["rc_t"] <= 1100.0:
                acc["thr_low"] += 1
            st = vals["status"]
            acc["status"][st] = acc["status"].get(st, 0) + 1
            if vals["armed"] == 1.0:
                acc["armed"] += 1
                ms = [vals[f"m{i}"] for i in range(4)]
                if min(ms) <= 0.02 or max(ms) >= 0.98:
                    acc["sat"] += 1
                for ax, rk in (("roll", "rc_a"), ("pitch", "rc_e"), ("yaw", "rc_r")):
                    gv = vals[ax] * DPS
                    acc["gyro"][ax].append(gv)
                    acc["xs"][ax].append((vals[rk] - 1500.0) / 500.0)
                    acc["ys"][ax].append(gv)

    def finish(acc):
        out = {"rows": acc["rows"], "armed_rows": acc["armed"],
               "rc_min": acc["rc_min"], "rc_max": acc["rc_max"],
               "axis_active_100us_samples": acc["active"],
               "full_stick_samples": acc["full"],
               "throttle_ge_1800": acc["thr_high"],
               "throttle_le_1100": acc["thr_low"],
               "motor_saturation_frac": (acc["sat"] / acc["armed"]) if acc["armed"] else 0.0,
               "gyro_rms_dps": {}, "gyro_p95_abs_dps": {}, "gyro_max_abs_dps": {},
               "stick_gyro_corr": {}, "stick_gyro_slope_dps_per_unit": {},
               "status_top": sorted(acc["status"].items(), key=lambda kv: -kv[1])[:8]}
        for ax in ("roll", "pitch", "yaw"):
            g = acc["gyro"][ax]
            out["gyro_rms_dps"][ax] = math.sqrt(sum(v * v for v in g) / len(g)) if g else 0.0
            out["gyro_p95_abs_dps"][ax] = pctl([abs(v) for v in g], 0.95)
            out["gyro_max_abs_dps"][ax] = max((abs(v) for v in g), default=0.0)
            c, sl = corr_slope(acc["xs"][ax], acc["ys"][ax])
            out["stick_gyro_corr"][ax] = c
            out["stick_gyro_slope_dps_per_unit"][ax] = sl
        return out

    return {
        "dir": str(d),
        "session": d.name,
        "backend": m.get("backend"),
        "preset": Path(m.get("preset", "")).name,
        "preset_path": m.get("preset"),
        "level": m.get("level"),
        "duration_ms": m.get("duration_ms"),
        "rows_total": m.get("rows_total"),
        "end_reason": m.get("end_reason"),
        "closed": m.get("closed"),
        "autotest": m.get("autotest"),
        "git_commit": m.get("git_commit"),
        "files": {f.name: f.stat().st_size for f in d.iterdir() if f.is_file()},
        "events": events,
        "first_crash_ms": first_crash_ms,
        "full": finish(full),
        "before_first_crash": finish(pre),
    }


def main():
    results = []
    for backend in ("betaflight", "cleanroom"):
        d = BASE / backend / "output" / "logs"
        if not d.exists():
            continue
        for p in sorted(d.iterdir()):
            if not p.is_dir() or not (p / "meta.json").exists():
                continue
            m = parse_meta_dir(p)
            if m.get("autotest"):
                continue
            if not p.name.startswith("20261226"):
                continue
            print("analyzing", backend, p.name, flush=True)
            results.append(analyze_dir(p))
    OUT.write_text(json.dumps({"runs": results}, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("wrote", OUT)
    for r in results:
        f = r["full"]
        ev = {k: sum(1 for e in r["events"] if f"event={k}" in e["text"]) for k in ("crash", "respawn", "restart")}
        print(f"{r['backend']:10s} {r['session']} preset={r['preset']} dur={r['duration_ms']} end={r['end_reason']} "
              f"events={ev} first_crash={r['first_crash_ms']} sat={f['motor_saturation_frac']:.3f} "
              f"gyroRMS={ {k: round(v,1) for k,v in f['gyro_rms_dps'].items()} } "
              f"corr={ {k: round(v,2) if v is not None else None for k,v in f['stick_gyro_corr'].items()} } "
              f"full={f['full_stick_samples']} active={f['axis_active_100us_samples']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
