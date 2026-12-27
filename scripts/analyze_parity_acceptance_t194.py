#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""analyze_parity_acceptance_t194.py - T-194: разбор ручных и автотестовых
логов CR/BF сборки (новый 24-колоночный flight.csv) и сводка метрик
паритета CR<->BF.

Читает:
  <build-root>/cleanroom/output/logs/*/flight.csv  (ручные, autotest=false)
  <build-root>/betaflight/output/logs/*/flight.csv (ручные, autotest=false)
  <build-root>/autotest_logs_long/manifest.json + сессии автотестов

Пишет машиночитаемую сводку (JSON) и печатает краткие таблицы.
Только stdlib; production-код не затрагивает."""
from __future__ import annotations

import argparse
import json
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_BUILD = ROOT / "output" / "build" / "261227-090551-main" / "windows-x64"
DEFAULT_OUT = ROOT / "docs" / "acceptance" / "T-194-parity-metrics.json"
DPS = 57.29577951308232
GYRO_FSR_DPS = 2000.0
GYRO_OVERFLOW_TRIGGER_DPS = 0.98 * GYRO_FSR_DPS  # 1960 dps (T-190)

BASE_COLS = ["t_ms", "rc_a", "rc_e", "rc_t", "rc_r", "roll", "pitch", "yaw",
             "armed", "status", "m0", "m1", "m2", "m3",
             "dshot0", "dshot1", "dshot2", "dshot3"]
POWER_COLS = ["vbat", "ibat", "cell_v_min", "soc"]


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


def parse_status(v: str) -> int:
    try:
        return int(v, 16)
    except ValueError:
        return 0


def read_csv_session(d: Path):
    """Прочитать flight.csv: комментарии/заголовок/строки/события."""
    csv_path = d / "flight.csv"
    lines = csv_path.read_text(encoding="utf-8", errors="replace").splitlines()
    hi = None
    for i, l in enumerate(lines):
        if l.startswith("t_ms,"):
            hi = i
            break
    if hi is None:
        raise ValueError(f"no t_ms header in {csv_path}")
    header_comments = lines[:hi]
    header = lines[hi].split(",")
    idx = {name: i for i, name in enumerate(header)}
    missing = [c for c in BASE_COLS if c not in idx]
    if missing:
        raise ValueError(f"missing columns {missing} in {csv_path}")
    has_power = all(c in idx for c in POWER_COLS)

    events = []
    last_t = None
    rows = []
    bad_rows = 0
    i_rc_a, i_rc_e, i_rc_t, i_rc_r = (idx["rc_a"], idx["rc_e"], idx["rc_t"], idx["rc_r"])
    i_roll, i_pitch, i_yaw = idx["roll"], idx["pitch"], idx["yaw"]
    i_armed, i_status = idx["armed"], idx["status"]
    i_m = [idx[f"m{k}"] for k in range(4)]
    i_ds = [idx[f"dshot{k}"] for k in range(4)]
    i_power = [idx[c] for c in POWER_COLS] if has_power else None

    for l in lines[hi + 1:]:
        if not l:
            continue
        if l.startswith("#"):
            if l.startswith("# event="):
                events.append({"t_ms": last_t, "text": l.strip()})
            continue
        q = l.split(",")
        if len(q) != len(header):
            bad_rows += 1
            continue
        try:
            t = float(q[idx["t_ms"]])
            st = parse_status(q[i_status])
            row = {
                "t_ms": t,
                "rc_a": float(q[i_rc_a]),
                "rc_e": float(q[i_rc_e]),
                "rc_t": float(q[i_rc_t]),
                "rc_r": float(q[i_rc_r]),
                "roll": float(q[i_roll]) * DPS,
                "pitch": float(q[i_pitch]) * DPS,
                "yaw": float(q[i_yaw]) * DPS,
                "armed": float(q[i_armed]),
                "status": st,
                "m": [float(q[j]) for j in i_m],
                "dshot": [float(q[j]) for j in i_ds],
            }
            if i_power:
                row["vbat"] = float(q[i_power[0]])
                row["ibat"] = float(q[i_power[1]])
                row["cell_v_min"] = float(q[i_power[2]])
                row["soc"] = float(q[i_power[3]])
        except (ValueError, IndexError):
            bad_rows += 1
            continue
        last_t = row["t_ms"]
        rows.append(row)
    # события в конце файла могли идти после последней строки - обработаны выше
    return {
        "header": header,
        "header_comments": header_comments,
        "rows": rows,
        "events": events,
        "bad_rows": bad_rows,
        "has_power": has_power,
        "csv_path": str(csv_path),
    }


def parse_event_counts(events):
    counts = {"crash": 0, "respawn": 0, "restart": 0, "pause": 0, "start": 0, "end": 0}
    details = []
    first_crash = None
    for e in events:
        text = e["text"]
        m = re.search(r"event=(\w+)", text)
        kind = m.group(1) if m else "unknown"
        if kind in counts:
            counts[kind] += 1
        cm = re.search(r"count=(\d+)", text)
        cnt = int(cm.group(1)) if cm else None
        details.append({"t_ms": e["t_ms"], "kind": kind, "count": cnt, "text": text})
        if kind == "crash" and first_crash is None and e["t_ms"] is not None:
            first_crash = float(e["t_ms"])
    return counts, details, first_crash


def window_metrics(rows, first_crash_ms, full_rows_info):
    """Метрики для окна armed-строк; full_rows_info — все armed-строки
    для yaw release/onset (для пре-окна используем только его строки)."""
    if not rows:
        return {"rows": 0}
    out = {"rows": len(rows),
           "duration_ms": rows[-1]["t_ms"] - rows[0]["t_ms"] if len(rows) > 1 else 0.0}
    axes = (("roll", "rc_a"), ("pitch", "rc_e"), ("yaw", "rc_r"))
    for ax, rk in axes:
        g = [r[ax] for r in rows]
        xs = [(r[rk] - 1500.0) / 500.0 for r in rows]
        c, sl = corr_slope(xs, g)
        d1 = [abs(g[i + 1] - g[i]) for i in range(len(g) - 1)]
        zc = sum(1 for i in range(len(g) - 1) if (g[i] > 0) != (g[i + 1] > 0))
        out[ax] = {
            "rms_dps": math.sqrt(sum(v * v for v in g) / len(g)),
            "p95_abs_dps": pctl([abs(v) for v in g], 0.95),
            "max_abs_dps": max((abs(v) for v in g), default=0.0),
            "corr": c,
            "slope_dps_per_unit": sl,
            "zero_cross_per_s": zc / max(1e-3, (len(g) - 1) / 1000.0),
            "d1_rms_dps_per_ms": math.sqrt(sum(v * v for v in d1) / len(d1)) if d1 else 0.0,
        }
    rc = {k: [r[k] for r in rows] for k in ("rc_a", "rc_e", "rc_t", "rc_r")}
    out["rc_min"] = {k: min(v) for k, v in rc.items()}
    out["rc_max"] = {k: max(v) for k, v in rc.items()}
    out["active_100us"] = {k: sum(1 for v in rc[k] if abs(v - 1500.0) >= 100.0)
                           for k in ("rc_a", "rc_e", "rc_r")}
    out["full_stick"] = {k: sum(1 for v in rc[k] if v <= 1050.0 or v >= 1950.0)
                         for k in ("rc_a", "rc_e", "rc_r")}
    out["throttle_min"] = min(rc["rc_t"])
    out["throttle_max"] = max(rc["rc_t"])
    out["throttle_ge_1800"] = sum(1 for v in rc["rc_t"] if v >= 1800.0)
    out["throttle_le_1100"] = sum(1 for v in rc["rc_t"] if v <= 1100.0)

    sat = 0
    sat_hi = 0
    sat_lo = 0
    spreads = []
    motor_means = [0.0] * 4
    dshot_max = 0.0
    dshot_sum = 0.0
    dshot_n = 0
    for r in rows:
        ms = r["m"]
        mn, mx = min(ms), max(ms)
        if mn <= 0.02 or mx >= 0.98:
            sat += 1
        if mx >= 0.98:
            sat_hi += 1
        if mn <= 0.02:
            sat_lo += 1
        spreads.append(mx - mn)
        for k in range(4):
            motor_means[k] += ms[k]
            dshot_max = max(dshot_max, r["dshot"][k])
            dshot_sum += r["dshot"][k]
        dshot_n += 4
    out["motor_saturation_frac"] = sat / len(rows)
    out["motor_sat_hi_frac"] = sat_hi / len(rows)
    out["motor_sat_lo_frac"] = sat_lo / len(rows)
    out["motor_mean"] = sum(motor_means) / (4 * len(rows))
    out["motor_means"] = [v / len(rows) for v in motor_means]
    out["motor_spread_mean"] = sum(spreads) / len(spreads)
    out["dshot_max"] = dshot_max
    out["dshot_mean"] = dshot_sum / dshot_n if dshot_n else 0.0

    # статус/overflow
    st_counts = {}
    ov_rows = []
    for i, r in enumerate(rows):
        key = f"0x{r['status']:02x}"
        st_counts[key] = st_counts.get(key, 0) + 1
        if r["status"] & 0x80:
            ov_rows.append(i)
    out["status_top"] = sorted(st_counts.items(), key=lambda kv: -kv[1])[:8]
    out["overflow_samples"] = len(ov_rows)
    out["status_0x95_samples"] = st_counts.get("0x95", 0)
    runs = []
    if ov_rows:
        start = ov_rows[0]
        prev = ov_rows[0]
        for i in ov_rows[1:] + [None]:
            if i is not None and i == prev + 1:
                prev = i
                continue
            runs.append((start, prev))
            if i is not None:
                start = i
                prev = i
    run_info = []
    false_runs = 0
    for a, b in runs:
        dur = rows[b]["t_ms"] - rows[a]["t_ms"] + 1.0
        lo = max(0, a - 2)
        peak_at_trigger = max((max(abs(rows[k][ax]) for ax in ("roll", "pitch", "yaw"))
                               for k in range(lo, a + 1)), default=0.0)
        # проверяем, что перед фронтом latch был всплеск >= 0.98*FSR
        pre_lo = max(0, a - 20)
        pre_peak = max((max(abs(rows[k][ax]) for ax in ("roll", "pitch", "yaw"))
                        for k in range(pre_lo, a + 1)), default=0.0)
        if pre_peak < GYRO_OVERFLOW_TRIGGER_DPS * 0.95:
            false_runs += 1
        run_info.append({"t_ms": rows[a]["t_ms"], "len_ms": dur,
                         "peak_at_trigger_dps": peak_at_trigger,
                         "pre20ms_peak_dps": pre_peak})
    out["overflow_runs"] = run_info
    out["overflow_max_run_ms"] = max((r["len_ms"] for r in run_info), default=0.0)
    out["overflow_runs_low_peak"] = false_runs
    out["overflow_first_ms"] = rows[ov_rows[0]]["t_ms"] if ov_rows else None

    # питание
    if all("vbat" in r for r in rows):
        vb = [r["vbat"] for r in rows]
        ib = [r["ibat"] for r in rows]
        cv = [r["cell_v_min"] for r in rows]
        soc = [r["soc"] for r in rows]
        out["power"] = {
            "vbat_start": vb[0], "vbat_min": min(vb), "vbat_end": vb[-1],
            "vbat_sag": max(vb) - min(vb),
            "ibat_max": max(ib), "ibat_end": ib[-1], "ibat_mean": sum(ib) / len(ib),
            "cell_v_min": min(cv), "cell_v_end": cv[-1],
            "soc_min": min(soc), "soc_end": soc[-1],
            "below_3_5": sum(1 for v in cv if v < 3.5),
            "below_3_3": sum(1 for v in cv if v < 3.3),
            "below_3_0": sum(1 for v in cv if v < 3.0),
        }
    return out


def yaw_release_metrics(rows):
    """Реакция yaw на отпускание стика (как analyze_racing_logs.py) и на
    отклонение стика (onset). rows — armed-строки."""
    out = {}
    prev_dev = None
    rel_idx = []
    onset_idx = []
    for i, r in enumerate(rows):
        dev = abs(r["rc_r"] - 1500.0)
        if prev_dev is not None:
            if prev_dev >= 150.0 and dev < 50.0:
                rel_idx.append(i)
            if prev_dev < 50.0 and dev >= 150.0:
                onset_idx.append(i)
        prev_dev = dev
    releases = []
    for idx in rel_idx:
        seg = [r["yaw"] for r in rows[idx:idx + 2500]]
        if len(seg) < 50:
            continue
        peak = max(abs(v) for v in seg)
        settle = None
        run = 0
        for k, v in enumerate(seg):
            if abs(v) < 20.0:
                run += 1
                if run >= 100:
                    settle = float(k - 99)
                    break
            else:
                run = 0
        zc = sum(1 for k in range(len(seg) - 1) if (seg[k] > 0) != (seg[k + 1] > 0))
        tail_rms = math.sqrt(sum(v * v for v in seg) / len(seg))
        seg500 = seg[:500]
        tail500 = math.sqrt(sum(v * v for v in seg500) / len(seg500)) if seg500 else 0.0
        releases.append({"t_ms": rows[idx]["t_ms"], "peak_dps": peak,
                         "settle_ms": settle if settle is not None else 2500.0,
                         "settle_capped": settle is None,
                         "zero_cross": zc, "tail_rms_dps": tail_rms,
                         "tail_rms_500ms_dps": tail500})
    if releases:
        out["yaw_releases"] = {
            "n": len(releases),
            "peak_median_dps": pctl([x["peak_dps"] for x in releases], 0.5),
            "tail_rms_median_dps": pctl([x["tail_rms_dps"] for x in releases], 0.5),
            "tail_rms_500ms_median_dps": pctl([x["tail_rms_500ms_dps"] for x in releases], 0.5),
            "settle_median_ms": pctl([x["settle_ms"] for x in releases], 0.5),
            "settle_p95_ms": pctl([x["settle_ms"] for x in releases], 0.95),
            "settle_over_1s": sum(1 for x in releases if x["settle_ms"] > 1000.0),
            "settle_capped": sum(1 for x in releases if x["settle_capped"]),
            "zero_cross_median": pctl([x["zero_cross"] for x in releases], 0.5),
        }
    else:
        out["yaw_releases"] = {"n": 0}

    onsets = []
    for idx in onset_idx:
        seg = [r["yaw"] for r in rows[idx:idx + 1000]]
        if len(seg) < 50:
            continue
        peak = max(abs(v) for v in seg)
        lag20 = None
        for k, v in enumerate(seg):
            if abs(v) >= 20.0:
                lag20 = float(k)
                break
        lag50 = None
        if peak > 0:
            for k, v in enumerate(seg):
                if abs(v) >= 0.5 * peak:
                    lag50 = float(k)
                    break
        onsets.append({"t_ms": rows[idx]["t_ms"], "peak_dps": peak,
                       "lag20_ms": lag20, "lag50_ms": lag50})
    if onsets:
        out["yaw_onsets"] = {
            "n": len(onsets),
            "peak_median_dps": pctl([x["peak_dps"] for x in onsets], 0.5),
            "lag20_median_ms": pctl([x["lag20_ms"] for x in onsets
                                     if x["lag20_ms"] is not None], 0.5)
            if any(x["lag20_ms"] is not None for x in onsets) else None,
            "lag50_median_ms": pctl([x["lag50_ms"] for x in onsets
                                     if x["lag50_ms"] is not None], 0.5)
            if any(x["lag50_ms"] is not None for x in onsets) else None,
        }
    else:
        out["yaw_onsets"] = {"n": 0}
    return out


def backend_from_path(d: Path) -> str:
    for part in d.resolve().parts:
        if part in ("cleanroom", "betaflight"):
            return part
    return ""


def fmt_num(v, digits=1):
    return "None" if v is None else f"{v:.{digits}f}"


def build_crash_intervals(event_details, rows):
    """Интервалы [crash, respawn). Если respawn есть без предшествующего
    crash-события (T-192: события первых <3 с не буферизуются), считаем
    crash-интервалом [respawn-350 мс, respawn) по штатной задержке respawn."""
    last_t = rows[-1]["t_ms"] if rows else 0.0
    crash_ts = [e["t_ms"] for e in event_details
                if e["kind"] == "crash" and e["t_ms"] is not None]
    respawn_ts = [e["t_ms"] for e in event_details
                  if e["kind"] == "respawn" and e["t_ms"] is not None]
    intervals = []
    used_resp = set()
    for c in crash_ts:
        tr = next((r for r in respawn_ts if r > c and r not in used_resp), None)
        if tr is not None:
            used_resp.add(tr)
            intervals.append((c, tr))
        else:
            intervals.append((c, last_t + 1.0))
    for r in respawn_ts:
        if r in used_resp:
            continue
        intervals.append((max(0.0, r - 350.0), r))
    intervals.sort()
    return intervals


def in_intervals(t, intervals):
    return any(a <= t < b for a, b in intervals)


def split_segments(rows, intervals):
    segs = []
    cur = []
    for r in rows:
        if in_intervals(r["t_ms"], intervals):
            if cur:
                segs.append(cur)
                cur = []
        else:
            cur.append(r)
    if cur:
        segs.append(cur)
    return segs


def analyze_session(d: Path, expected_commit: str, expected_autotest: bool):
    meta = json.loads((d / "meta.json").read_text(encoding="utf-8"))
    scripts_dir = backend_from_path(d)  # cleanroom | betaflight
    csv_data = read_csv_session(d)
    rows = csv_data["rows"]
    counts, event_details, first_crash = parse_event_counts(csv_data["events"])
    armed = [r for r in rows if r["armed"] == 1.0]
    pre = [r for r in armed if first_crash is None or r["t_ms"] < first_crash]
    crash_intervals = build_crash_intervals(event_details, rows)
    clean = [r for r in armed if not in_intervals(r["t_ms"], crash_intervals)]
    full_metrics = window_metrics(armed, first_crash, None)
    pre_metrics = window_metrics(pre, first_crash, None)
    clean_metrics = window_metrics(clean, first_crash, None)
    full_metrics.update(yaw_release_metrics(armed))
    pre_metrics.update(yaw_release_metrics(pre))
    clean_metrics.update(yaw_release_metrics(clean))
    seg_rows = split_segments(armed, crash_intervals)
    segments = []
    for seg in seg_rows:
        if len(seg) < 50:
            continue
        sm = window_metrics(seg, None, None)
        segments.append({
            "t_start_ms": seg[0]["t_ms"], "t_end_ms": seg[-1]["t_ms"],
            "rows": len(seg),
            "sat_frac": sm.get("motor_saturation_frac"),
            "overflow_samples": sm.get("overflow_samples"),
            "rms_dps": {ax: sm[ax]["rms_dps"] for ax in ("roll", "pitch", "yaw")},
            "corr": {ax: sm[ax]["corr"] for ax in ("roll", "pitch", "yaw")},
            "slope": {ax: sm[ax]["slope_dps_per_unit"] for ax in ("roll", "pitch", "yaw")},
        })

    bbl_files = sorted(p.name for p in d.glob("*.bbl"))
    csv_files = sorted(p.name for p in d.glob("*.csv"))
    header_autotest = any("# autotest=1" in l for l in csv_data["header_comments"])
    preset_name = Path(str(meta.get("preset", ""))).name
    validation = {
        "git_commit": meta.get("git_commit"),
        "commit_ok": meta.get("git_commit") == expected_commit,
        "backend": meta.get("backend"),
        "backend_dir_match": meta.get("backend") == scripts_dir,
        "autotest_meta": meta.get("autotest"),
        "autotest_ok": bool(meta.get("autotest")) == expected_autotest,
        "autotest_header": header_autotest,
        "autotest_header_ok": header_autotest == expected_autotest,
        "closed": meta.get("closed"),
        "closed_ok": meta.get("closed") is True,
        "rows_total": meta.get("rows_total"),
        "rows_csv": len(rows),
        "rows_match": int(meta.get("rows_total", -1)) == len(rows),
        "bad_rows": csv_data["bad_rows"],
        "preset": preset_name,
        "level": Path(str(meta.get("level", ""))).name,
        "end_reason": meta.get("end_reason"),
        "events": {k: counts[k] for k in ("crash", "respawn", "restart", "pause")},
        "bbl": bbl_files,
        "bbl_ok": (len(bbl_files) > 0) if scripts_dir == "betaflight" else (len(bbl_files) == 0),
        "csv": csv_files,
        "header_columns": len(csv_data["header"]),
        "has_power_columns": csv_data["has_power"],
        "duration_ms": meta.get("duration_ms"),
    }
    validation["all_ok"] = all([
        validation["commit_ok"], validation["backend_dir_match"],
        validation["autotest_ok"], validation["autotest_header_ok"],
        validation["closed_ok"], validation["rows_match"],
        validation["bad_rows"] == 0, validation["bbl_ok"],
        validation["has_power_columns"],
    ])
    return {
        "session": d.name,
        "dir": str(d),
        "preset": preset_name,
        "validation": validation,
        "event_details": event_details,
        "first_crash_ms": first_crash,
        "crash_intervals": crash_intervals,
        "full": full_metrics,
        "pre_first_crash": pre_metrics,
        "clean": clean_metrics,
        "flight_segments": segments,
    }


def collect_manual(build_root: Path, expected_commit: str):
    res = []
    for backend in ("cleanroom", "betaflight"):
        ld = build_root / backend / "output" / "logs"
        if not ld.exists():
            continue
        for p in sorted(ld.iterdir()):
            if not p.is_dir() or not (p / "meta.json").exists():
                continue
            meta = json.loads((p / "meta.json").read_text(encoding="utf-8"))
            if meta.get("autotest"):
                continue
            res.append(analyze_session(p, expected_commit, False))
    return res


def collect_autotest(build_root: Path, expected_commit: str):
    out_dir = build_root / "autotest_logs_long"
    manifest = json.loads((out_dir / "manifest.json").read_text(encoding="utf-8"))
    sessions = []
    manifest_checks = []
    for run in manifest.get("runs", []):
        run_ok = run.get("ok")
        for s in run.get("sessions", []):
            d = Path(s["dir"])
            sess = analyze_session(d, expected_commit, True)
            sess["test_name"] = run["name"]
            sess["scenario"] = run.get("scenario")
            sess["frames"] = run.get("frames")
            sess["manifest_run_ok"] = run_ok
            sessions.append(sess)
        manifest_checks.append({
            "name": run["name"], "backend": run["backend"],
            "ok": run_ok, "returncode": run.get("returncode"),
            "sessions": len(run.get("sessions", [])),
            "checks_ok": all(c.get("ok") for c in run.get("checks", [])),
        })
    return {
        "manifest_path": str(out_dir / "manifest.json"),
        "manifest_all_ok": manifest.get("all_ok"),
        "manifest_checks": manifest_checks,
        "sessions": sessions,
    }


def compare_pair(a, b):
    """CR(a) vs BF(b): дельты ключевых метрик pre/full."""
    def pick(sess, scope):
        m = sess[scope]
        out = {
            "rows": m.get("rows"),
            "duration_ms": m.get("duration_ms"),
            "sat_frac": m.get("motor_saturation_frac"),
            "motor_mean": m.get("motor_mean"),
            "motor_spread_mean": m.get("motor_spread_mean"),
            "dshot_max": m.get("dshot_max"),
            "overflow_samples": m.get("overflow_samples"),
            "overflow_max_run_ms": m.get("overflow_max_run_ms"),
            "overflow_runs_low_peak": m.get("overflow_runs_low_peak"),
            "yaw_releases": m.get("yaw_releases", {}),
        }
        for ax in ("roll", "pitch", "yaw"):
            axm = m.get(ax, {})
            out[ax] = {
                "rms_dps": axm.get("rms_dps"),
                "p95_abs_dps": axm.get("p95_abs_dps"),
                "max_abs_dps": axm.get("max_abs_dps"),
                "corr": axm.get("corr"),
                "slope": axm.get("slope_dps_per_unit"),
            }
        if "power" in m:
            out["power"] = m["power"]
        return out
    out = {}
    for scope in ("pre_first_crash", "clean", "full"):
        ca, cb = pick(a, scope), pick(b, scope)
        d = {}
        for ax in ("roll", "pitch", "yaw"):
            da, db = ca[ax], cb[ax]
            d[ax] = {}
            for k in ("rms_dps", "p95_abs_dps", "max_abs_dps", "corr", "slope"):
                va, vb = da.get(k), db.get(k)
                d[ax][k + "_diff"] = (va - vb) if isinstance(va, (int, float)) and isinstance(vb, (int, float)) else None
        d["sat_frac_diff"] = (ca["sat_frac"] - cb["sat_frac"]) if ca["sat_frac"] is not None and cb["sat_frac"] is not None else None
        if ca.get("power") and cb.get("power"):
            pa, pb = ca["power"], cb["power"]
            d["power"] = {
                "vbat_min_diff": pa["vbat_min"] - pb["vbat_min"],
                "vbat_end_diff": pa["vbat_end"] - pb["vbat_end"],
                "cell_v_min_diff": pa["cell_v_min"] - pb["cell_v_min"],
                "soc_end_diff": pa["soc_end"] - pb["soc_end"],
                "ibat_max_diff": pa["ibat_max"] - pb["ibat_max"],
                "ibat_end_diff": pa["ibat_end"] - pb["ibat_end"],
            }
        out[scope] = {"CR": ca, "BF": cb, "diff_CR_minus_BF": d}
    return out


def check_input_parity(sess_a, sess_b):
    """Проверка одинаковости входов (rc) для парных автотестов.
    t_ms отсчитывается от ARM, а момент ARM у CR/BF отличается на несколько мс,
    поэтому дополнительно ищем целочисленный сдвиг строк (мс), при котором RC
    совпадает (допуск квантования CRSF BF <= 1 мкс)."""
    ra = read_csv_session(Path(sess_a["dir"]))["rows"]
    rb = read_csv_session(Path(sess_b["dir"]))["rows"]
    keys = ("rc_a", "rc_e", "rc_t", "rc_r")

    def diff_at(off):
        i0 = max(0, -off)
        i1 = min(len(ra), len(rb) - off)
        if i1 - i0 < 100:
            return None, None
        mx = 0.0
        sm = 0.0
        n = 0
        for i in range(i0, i1):
            j = i + off
            d = max(abs(ra[i][k] - rb[j][k]) for k in keys)
            if d > mx:
                mx = d
            sm += d
            n += 1
        return mx, sm / n

    best_off, best_mx, best_mean = 0, None, None
    for off in range(-20, 21):
        mx, mean = diff_at(off)
        if mx is None:
            continue
        if best_mx is None or mx < best_mx:
            best_off, best_mx, best_mean = off, mx, mean
    raw_mx, raw_mean = diff_at(0)
    return {"rows_a": len(ra), "rows_b": len(rb),
            "raw_max_rc_diff": raw_mx, "raw_mean_rc_diff": raw_mean,
            "best_shift_ms": best_off,
            "best_shift_max_rc_diff": best_mx,
            "best_shift_mean_rc_diff": best_mean,
            "identical_rc_unshifted": raw_mx == 0.0,
            "identical_rc_shifted_le_1us": best_mx is not None and best_mx <= 1.0}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-root", default=str(DEFAULT_BUILD))
    ap.add_argument("--out", default=str(DEFAULT_OUT))
    ap.add_argument("--expected-commit", default="6a7e71971ed4")
    args = ap.parse_args()
    build_root = Path(args.build_root).resolve()

    manual = collect_manual(build_root, args.expected_commit)
    autotest = collect_autotest(build_root, args.expected_commit)

    # парные сравнения автотестов
    pairs = {}
    for name in sorted(set(s["test_name"] for s in autotest["sessions"])):
        ss = [s for s in autotest["sessions"] if s["test_name"] == name]
        cr = next((s for s in ss if s["validation"]["backend"] == "cleanroom"), None)
        bf = next((s for s in ss if s["validation"]["backend"] == "betaflight"), None)
        if cr and bf:
            pairs[name] = {
                "comparison": compare_pair(cr, bf),
                "input_parity": check_input_parity(cr, bf),
            }

    # группировка ручных по пресету
    manual_groups = {}
    for s in manual:
        manual_groups.setdefault(s["preset"], {"cleanroom": [], "betaflight": []})
        be = s["validation"]["backend"]
        if be in manual_groups[s["preset"]]:
            manual_groups[s["preset"]][be].append(s)

    summary = {
        "meta": {
            "task": "T-194",
            "build_root": str(build_root),
            "expected_commit": args.expected_commit,
            "manual_sessions_total": len(manual),
            "manual_all_valid": all(s["validation"]["all_ok"] for s in manual),
            "autotest_manifest_all_ok": autotest["manifest_all_ok"],
            "autotest_sessions_total": len(autotest["sessions"]),
            "autotest_all_valid": all(s["validation"]["all_ok"] for s in autotest["sessions"]),
        },
        "manual": manual,
        "manual_by_preset": {
            preset: {be: [s["session"] for s in lst] for be, lst in grp.items()}
            for preset, grp in manual_groups.items()
        },
        "autotest": autotest,
        "autotest_pairs": pairs,
    }
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(summary, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"wrote {out_path}")

    print("\n== VALIDATION ==")
    print(f"manual: {len(manual)} sessions, all_valid={summary['meta']['manual_all_valid']}")
    for s in manual:
        v = s["validation"]
        print(f"  {v['backend']:10s} {s['session']} preset={s['preset']} "
              f"rows={v['rows_csv']} events={v['events']} closed={v['closed']} "
              f"autotest={v['autotest_meta']}#{v['autotest_header']} commit_ok={v['commit_ok']} "
              f"bbl={len(v['bbl'])} ok={v['all_ok']}")
    print(f"autotest: manifest_all_ok={autotest['manifest_all_ok']} "
          f"sessions={len(autotest['sessions'])} all_valid={summary['meta']['autotest_all_valid']}")
    for c in autotest["manifest_checks"]:
        print(f"  manifest {c['name']}/{c['backend']} ok={c['ok']} checks_ok={c['checks_ok']}")
    print("\n== AUTOTEST PAIRS ==")
    for name, p in pairs.items():
        ip = p["input_parity"]
        print(f"\n{name}: rows CR/BF={ip['rows_a']}/{ip['rows_b']} "
              f"raw_max_rc_diff={fmt_num(ip['raw_max_rc_diff'], 1)} "
              f"best_shift_ms={ip['best_shift_ms']} "
              f"shift_max_rc_diff={fmt_num(ip['best_shift_max_rc_diff'], 1)} "
              f"shifted<=1us={ip['identical_rc_shifted_le_1us']}")
        for scope in ("pre_first_crash", "clean", "full"):
            cr, bf, d = (p["comparison"][scope][k] for k in ("CR", "BF", "diff_CR_minus_BF"))
            print(f"  [{scope}] rows CR/BF={cr['rows']}/{bf['rows']} "
                  f"sat CR/BF={cr['sat_frac']:.3f}/{bf['sat_frac']:.3f}")
            for ax in ("roll", "pitch", "yaw"):
                print(f"    {ax}: rms {cr[ax]['rms_dps']:.1f}/{bf[ax]['rms_dps']:.1f} "
                      f"p95 {cr[ax]['p95_abs_dps']:.1f}/{bf[ax]['p95_abs_dps']:.1f} "
                      f"corr {fmt_num(cr[ax]['corr'], 3)}/{fmt_num(bf[ax]['corr'], 3)} "
                      f"slope {fmt_num(cr[ax]['slope'], 0)}/{fmt_num(bf[ax]['slope'], 0)}")
            print(f"    overflow CR/BF={cr['overflow_samples']}/{bf['overflow_samples']} "
                  f"max_run={cr['overflow_max_run_ms']:.0f}/{bf['overflow_max_run_ms']:.0f}ms "
                  f"low_peak={cr['overflow_runs_low_peak']}/{bf['overflow_runs_low_peak']}")
            if cr.get("yaw_releases") and cr["yaw_releases"].get("n", 0) or bf.get("yaw_releases", {}).get("n", 0):
                print(f"    yaw_rel CR={cr['yaw_releases']} BF={bf['yaw_releases']}")
            if cr.get("power") and bf.get("power"):
                print(f"    vbat_min {cr['power']['vbat_min']:.2f}/{bf['power']['vbat_min']:.2f} "
                      f"cell_min {cr['power']['cell_v_min']:.3f}/{bf['power']['cell_v_min']:.3f} "
                      f"ibat_max {cr['power']['ibat_max']:.1f}/{bf['power']['ibat_max']:.1f} "
                      f"low<3.5 {cr['power']['below_3_5']}/{bf['power']['below_3_5']}")
    print("\n== MANUAL GROUPS ==")
    for preset, grp in manual_groups.items():
        print(f"\n{preset}: CR={len(grp['cleanroom'])} BF={len(grp['betaflight'])}")
        for be in ("cleanroom", "betaflight"):
            for s in grp[be]:
                v, f, pre = s["validation"], s["full"], s["pre_first_crash"]
                print(f"  {be:10s} {s['session']} rows={v['rows_csv']} crash={v['events']['crash']} "
                      f"sat={f.get('motor_saturation_frac', 0):.3f} "
                      f"rms={f['roll']['rms_dps']:.0f}/{f['pitch']['rms_dps']:.0f}/{f['yaw']['rms_dps']:.0f} "
                      f"corr(pre)={fmt_num(pre['roll']['corr'], 2)}/{fmt_num(pre['pitch']['corr'], 2)}/{fmt_num(pre['yaw']['corr'], 2)} "
                      f"ov={f['overflow_samples']} low3.5={f.get('power', {}).get('below_3_5')} "
                      f"yaw_rel={f.get('yaw_releases', {}).get('n')}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
