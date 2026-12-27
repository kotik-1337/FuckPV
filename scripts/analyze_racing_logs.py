#!/usr/bin/env python3
"""analyze_racing_logs.py — разбор ручных логов 5/7 Racing (2026-12-26)."""
from __future__ import annotations

import json
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / "output" / "fucking_logs"
OUT = BASE / "racing_logs_analysis.json"
DPS = 57.29577951308232
COLS = ["t_ms", "rc_a", "rc_e", "rc_t", "rc_r", "roll", "pitch", "yaw", "armed", "status",
        "m0", "m1", "m2", "m3"]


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


def read_events(lines, hi):
    events = []
    last_t = None
    for i, l in enumerate(lines):
        if l.startswith("# event="):
            events.append({"t_ms": last_t, "text": l.strip()})
        elif hi is not None and i > hi and l and not l.startswith("#"):
            p = l.split(",", 1)
            if p[0]:
                last_t = p[0]
    return events


def analyze(d: Path):
    m = json.loads((d / "meta.json").read_text(encoding="utf-8"))
    lines = (d / "flight.csv").read_text(encoding="utf-8", errors="replace").splitlines()
    hi = next(i for i, l in enumerate(lines) if l.startswith("t_ms,"))
    hdr = lines[hi].split(",")
    events = read_events(lines, hi)
    first_crash = None
    for e in events:
        if "event=crash" in e["text"] and e["t_ms"] is not None:
            first_crash = float(e["t_ms"])
            break

    rows = []
    for l in lines[hi + 1:]:
        if not l or l.startswith("#"):
            continue
        q = l.split(",")
        if len(q) != len(hdr):
            continue
        try:
            r = {k: (q[hdr.index(k)] if k == "status" else float(q[hdr.index(k)]))
                 for k in COLS}
        except Exception:
            continue
        rows.append(r)

    armed = [r for r in rows if r["armed"] == 1.0]
    pre = [r for r in armed if first_crash is None or r["t_ms"] < first_crash]

    def metrics(rs):
        if not rs:
            return {}
        out = {"rows": len(rs)}
        for ax, rk in (("roll", "rc_a"), ("pitch", "rc_e"), ("yaw", "rc_r")):
            g = [r[ax] * DPS for r in rs]
            xs = [(r[rk] - 1500.0) / 500.0 for r in rs]
            c, sl = corr_slope(xs, g)
            d = [abs(g[i + 1] - g[i]) for i in range(len(g) - 1)]
            dd = [abs(g[i + 2] - 2 * g[i + 1] + g[i]) for i in range(len(g) - 2)]
            zc = sum(1 for i in range(len(g) - 1) if (g[i] > 0) != (g[i + 1] > 0))
            out[ax] = {
                "rms_dps": math.sqrt(sum(v * v for v in g) / len(g)),
                "p95_abs_dps": pctl([abs(v) for v in g], 0.95),
                "max_abs_dps": max((abs(v) for v in g), default=0.0),
                "corr": c, "slope_dps_per_unit": sl,
                "d1_rms_dps_per_ms": math.sqrt(sum(v * v for v in d) / len(d)) if d else 0.0,
                "d2_rms_dps_per_ms2": math.sqrt(sum(v * v for v in dd) / len(dd)) if dd else 0.0,
                "zero_cross_per_s": zc / max(1e-3, (len(g) - 1) / 1000.0),
            }
        rc = {k: [r[k] for r in rs] for k in ("rc_a", "rc_e", "rc_t", "rc_r")}
        out["rc_min"] = {k: min(v) for k, v in rc.items()}
        out["rc_max"] = {k: max(v) for k, v in rc.items()}
        out["active_100us"] = {k: sum(1 for v in rc[k] if abs(v - 1500.0) >= 100.0)
                               for k in ("rc_a", "rc_e", "rc_r")}
        out["full_stick"] = {k: sum(1 for v in rc[k] if v <= 1050.0 or v >= 1950.0)
                             for k in ("rc_a", "rc_e", "rc_r")}
        out["throttle_ge_1800"] = sum(1 for v in rc["rc_t"] if v >= 1800.0)
        out["throttle_min"] = min(rc["rc_t"])
        out["throttle_max"] = max(rc["rc_t"])
        sat = sum(1 for r in rs if min(r[f"m{i}"] for i in range(4)) <= 0.02 or
                  max(r[f"m{i}"] for i in range(4)) >= 0.98)
        out["motor_saturation_frac"] = sat / len(rs)
        st = {}
        for r in rs:
            st[r["status"]] = st.get(r["status"], 0) + 1
        out["status_top"] = sorted(st.items(), key=lambda kv: -kv[1])[:6]
        # yaw release events: stick goes from |dev|>=150 to |dev|<50; look 2.5 s ahead
        releases = []
        i = 0
        n = len(rows)
        while i < len(rows):
            r = rows[i]
            if r["armed"] == 1.0 and abs(rows[i - 1]["rc_r"] - 1500.0) >= 150.0 if i > 0 else False:
                pass
            i += 1
        # stream-based release detection
        prev_dev = None
        rel_idx = []
        for idx, r in enumerate(rows):
            if r["armed"] != 1.0:
                prev_dev = None
                continue
            dev = abs(r["rc_r"] - 1500.0)
            if prev_dev is not None and prev_dev >= 150.0 and dev < 50.0:
                rel_idx.append(idx)
            prev_dev = dev
        for idx in rel_idx:
            seg = [r["yaw"] * DPS for r in rows[idx:idx + 2500] if r["armed"] == 1.0]
            if len(seg) < 50:
                continue
            peak = max(abs(v) for v in seg)
            # time after release until |yaw rate| stays < 20 dps for 100 ms
            settle = None
            run = 0
            for k, v in enumerate(seg):
                if abs(v) < 20.0:
                    run += 1
                    if run >= 100:
                        settle = k - 99
                        break
                else:
                    run = 0
            # zero crossings after release
            zc = sum(1 for k in range(len(seg) - 1) if (seg[k] > 0) != (seg[k + 1] > 0))
            releases.append({"t_ms": rows[idx]["t_ms"], "peak_dps": peak,
                             "settle_ms": settle, "zero_cross": zc,
                             "tail_rms_dps": math.sqrt(sum(v * v for v in seg) / len(seg))})
        out["yaw_releases"] = releases
        if releases:
            out["yaw_release_summary"] = {
                "n": len(releases),
                "peak_median": pctl([x["peak_dps"] for x in releases], 0.5),
                "tail_rms_median": pctl([x["tail_rms_dps"] for x in releases], 0.5),
                "settle_median_ms": pctl([x["settle_ms"] if x["settle_ms"] is not None else 2500 for x in releases], 0.5),
                "settle_over_1s": sum(1 for x in releases if x["settle_ms"] is None or x["settle_ms"] > 1000),
            }
        return out

    return {
        "session": d.name, "backend": m.get("backend"),
        "preset": Path(m.get("preset", "")).name,
        "preset_path": m.get("preset"),
        "duration_ms": m.get("duration_ms"),
        "rows_total": m.get("rows_total"),
        "end_reason": m.get("end_reason"),
        "closed": m.get("closed"),
        "autotest": m.get("autotest"),
        "git_commit": m.get("git_commit"),
        "files": {f.name: f.stat().st_size for f in d.iterdir() if f.is_file()},
        "events": events,
        "first_crash_ms": first_crash,
        "full": metrics(armed),
        "pre_first_crash": metrics(pre),
    }


def main():
    res = []
    for backend in ("betaflight", "cleanroom"):
        d = BASE / backend / "output" / "logs"
        for p in sorted(d.iterdir()):
            if not p.is_dir() or not (p / "meta.json").exists():
                continue
            if not p.name.startswith("20261226-"):
                continue
            m = json.loads((p / "meta.json").read_text(encoding="utf-8"))
            if m.get("autotest"):
                continue
            if "racing" not in Path(m.get("preset", "")).name:
                continue
            print("analyzing", backend, p.name, flush=True)
            res.append(analyze(p))
    OUT.write_text(json.dumps({"runs": res}, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("wrote", OUT)
    for r in res:
        f = r["full"]
        print(f"\n{r['backend']} {r['session']} preset={r['preset']} dur={r['duration_ms']} end={r['end_reason']} first_crash={r['first_crash_ms']}")
        print(" events:", [(e['t_ms'], e['text']) for e in r['events']])
        for scope, m in (("full", r["full"]), ("pre", r["pre_first_crash"])):
            print(f"  {scope}: rows={m.get('rows')} sat={m.get('motor_saturation_frac',0):.3f}")
            for ax in ("roll","pitch","yaw"):
                a=m.get(ax,{})
                print(f"    {ax}: rms={a.get('rms_dps',0):.1f} p95={a.get('p95_abs_dps',0):.1f} max={a.get('max_abs_dps',0):.1f} corr={a.get('corr')} slope={a.get('slope_dps_per_unit')} d1={a.get('d1_rms_dps_per_ms',0):.1f} d2={a.get('d2_rms_dps_per_ms2',0):.1f} zc={a.get('zero_cross_per_s',0):.1f}")
            print("    active",m.get("active_100us"),"full",m.get("full_stick"),"thr",m.get("throttle_min"),m.get("throttle_max"),"thr1800",m.get("throttle_ge_1800"))
        print("  yaw_release:", r["full"].get("yaw_release_summary"))
        print("  status:", r["full"].get("status_top"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
