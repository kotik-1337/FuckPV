#!/usr/bin/env python3
"""analyze_autotest_logs.py — разбор и сравнение длинных автотестовых логов BF/CR."""
from __future__ import annotations

import csv
import json
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / "output" / "fucking_logs" / "autotest_logs_long"
OUT = BASE / "analysis.json"
COLS = ["t_ms", "wall_time", "wall_ms", "rc_a", "rc_e", "rc_t", "rc_r",
        "roll", "pitch", "yaw", "armed", "status",
        "m0", "m1", "m2", "m3", "dshot0", "dshot1", "dshot2", "dshot3"]


def parse_summary(text: str) -> dict:
    def f(k, cast=float):
        m = re.search(rf"\b{re.escape(k)}=([^\s]+)", text)
        if not m:
            return None
        try:
            return cast(m.group(1))
        except ValueError:
            return m.group(1)
    keys = ["respawns", "crashes", "nan", "flight_starts", "flog_started", "flog_saved",
            "sim_time_s", "fc_armed", "ui_screen", "fps", "frame_ms", "preset", "scenario"]
    return {k: f(k, int if k in ("respawns", "crashes", "nan", "flight_starts",
                                 "flog_started", "flog_saved", "fc_armed") else float
                if k in ("sim_time_s", "fps", "frame_ms") else str) for k in keys}


def parse_csv(path: Path):
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    idx = 0
    while idx < len(lines) and lines[idx].startswith("#"):
        idx += 1
    header = lines[idx].split(",")
    rows = []
    for row in csv.DictReader(lines[idx + 1:], fieldnames=header):
        if not row.get("t_ms") or row["t_ms"].startswith("#"):
            continue
        vals = {}
        for c in COLS:
            v = row.get(c)
            if v is None or v == "":
                vals = None
                break
            vals[c] = v if c in ("wall_time", "status") else float(v)
        if vals is not None:
            rows.append(vals)
    return rows, lines[:idx]


def pct(vals, p):
    if not vals:
        return 0.0
    s = sorted(vals)
    k = min(len(s) - 1, max(0, int(round((len(s) - 1) * p))))
    return s[k]


def corr(xs, ys):
    n = len(xs)
    if n < 3:
        return None
    mx = sum(xs) / n
    my = sum(ys) / n
    num = sum((x - mx) * (y - my) for x, y in zip(xs, ys))
    dx = math.sqrt(sum((x - mx) ** 2 for x in xs))
    dy = math.sqrt(sum((y - my) ** 2 for y in ys))
    if dx == 0 or dy == 0:
        return None
    return num / (dx * dy)


def slope(xs, ys):
    n = len(xs)
    if n < 3:
        return None
    mx = sum(xs) / n
    my = sum(ys) / n
    den = sum((x - mx) ** 2 for x in xs)
    if den == 0:
        return None
    return sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / den


def stats_for_run(run):
    out_text = Path(run["stdout_log"]).read_text(encoding="utf-8", errors="replace")
    summary = parse_summary(out_text)
    sessions = []
    for s in run["sessions"]:
        csv_path = Path(s["dir"]) / "flight.csv"
        rows, header_comments = parse_csv(csv_path)
        armed = [r for r in rows if r["armed"] == 1.0]
        rc = {k: [r[k] for r in rows] for k in ("rc_a", "rc_e", "rc_t", "rc_r")}
        axis = {k: [r[k] * 57.29577951308232 for r in rows] for k in ("roll", "pitch", "yaw")}
        full_stick = {}
        for k in ("rc_a", "rc_e", "rc_r"):
            full_stick[k] = sum(1 for v in rc[k] if v <= 1050 or v >= 1950)
        active = {k: sum(1 for v in rc[k] if abs(v - 1500.0) >= 100.0) for k in ("rc_a", "rc_e", "rc_r")}
        thr_high = sum(1 for v in rc["rc_t"] if v >= 1800.0)
        thr_low = sum(1 for v in rc["rc_t"] if v <= 1100.0)
        sat = 0
        for r in armed:
            ms = [r[f"m{i}"] for i in range(4)]
            if min(ms) <= 0.02 or max(ms) >= 0.98:
                sat += 1
        motor_means = {f"m{i}": (sum(r[f"m{i}"] for r in armed) / len(armed) if armed else 0.0)
                       for i in range(4)}
        gyro_rms = {k: math.sqrt(sum(v * v for v in vals) / len(vals)) if vals else 0.0
                    for k, vals in axis.items()}
        gyro_p95 = {k: pct([abs(v) for v in vals], 0.95) for k, vals in axis.items()}
        gyro_max = {k: max((abs(v) for v in vals), default=0.0) for k, vals in axis.items()}
        # корреляция/наклон стик (±500 мкс -> ±1) к гироскопу, на вооружённых строках
        rc_axis = {"roll": "rc_a", "pitch": "rc_e", "yaw": "rc_r"}
        slope_vals = {}
        corr_vals = {}
        for ax, rk in rc_axis.items():
            xs = [(r[rk] - 1500.0) / 500.0 for r in armed]
            ys = [r[ax] * 57.29577951308232 for r in armed]
            corr_vals[ax] = corr(xs, ys)
            slope_vals[ax] = slope(xs, ys)
        status_counts = {}
        for r in rows:
            st = r["status"]
            status_counts[st] = status_counts.get(st, 0) + 1
        sessions.append({
            "dir": s["dir"],
            "rows": len(rows),
            "duration_ms": rows[-1]["t_ms"] if rows else None,
            "armed_rows": len(armed),
            "rc_min": {k: min(v) for k, v in rc.items()},
            "rc_max": {k: max(v) for k, v in rc.items()},
            "full_stick_samples": full_stick,
            "axis_active_100us_samples": active,
            "throttle_ge_1800": thr_high,
            "throttle_le_1100": thr_low,
            "motor_saturation_frac": (sat / len(armed)) if armed else 0.0,
            "motor_means": motor_means,
            "gyro_rms_dps": gyro_rms,
            "gyro_p95_abs_dps": gyro_p95,
            "gyro_max_abs_dps": gyro_max,
            "stick_gyro_corr": corr_vals,
            "stick_gyro_slope_dps_per_unit": slope_vals,
            "status_top": sorted(status_counts.items(), key=lambda kv: -kv[1])[:6],
            "autotest_header": any("# autotest=1" in l for l in header_comments),
            "bbl": s.get("bbl", []),
            "meta": s.get("meta", {}),
        })
    return {"name": run["name"], "backend": run["backend"], "ok": run["ok"],
            "summary": summary, "sessions": sessions}


def main():
    manifest = json.loads((BASE / "manifest.json").read_text(encoding="utf-8"))
    result = {"manifest_all_ok": manifest.get("all_ok"), "runs": []}
    for run in manifest["runs"]:
        result["runs"].append(stats_for_run(run))
    OUT.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"wrote {OUT}")
    for rr in result["runs"]:
        s = rr["sessions"][0]
        sm = rr["summary"]
        print(f"{rr['name']}/{rr['backend']}: dur={s['duration_ms']}ms rows={s['rows']} "
              f"respawns={sm['respawns']} crashes={sm['crashes']} nan={sm['nan']} "
              f"sat={s['motor_saturation_frac']:.3f} "
              f"gyroRMS(r/p/y)={s['gyro_rms_dps']['roll']:.1f}/{s['gyro_rms_dps']['pitch']:.1f}/{s['gyro_rms_dps']['yaw']:.1f} "
              f"full={s['full_stick_samples']} act={s['axis_active_100us_samples']} "
              f"thr1800={s['throttle_ge_1800']} corr={ {k: round(v,2) if v is not None else None for k,v in s['stick_gyro_corr'].items()} }")
    return 0


if __name__ == "__main__":
    sys.exit(main())
