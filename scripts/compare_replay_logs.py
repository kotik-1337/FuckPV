#!/usr/bin/env python3
"""compare_replay_logs.py — T-208/T-212: сравнение пар BF↔CR replay-логов.

Считает по каждой паре (BF flight.csv ↔ CR replay flight.csv):
  - crash/respawn: счётчики и времена первого события;
  - статус FC по контракту T-208/T-212: normalize(x)=x&0x81 (ARMED|GYRO_OVERFLOW),
    overflow определяется битом 0x80 (новые BF-логи могут иметь 0x00/0x80/0x01/...,
    disarmed+overflow 0x80/0x90; literal 0x95 не обязателен), capability-биты
    BLACKBOX(0x04)/FULL(0x08)/MSP(0x10) игнорируются, но реальный overflow
    не маскируется;
  - overflow-серии в 1-кГц логе: samples/runs и low_peak_runs (серия без пика
    выше 0.98*FSR=1960 dps в своих сэмплах и в предыдущем сэмпле);
  - sat fraction (доля сэмплов с |gyro| >= 0.98*FSR);
  - траектория: diff RMS вектора гироскопа CR−BF (dps) за сессию и до
    первого крэша (любого из пары), корреляции осей до первого крэша.
T-212: multi-segment сессии (flight.csv, flight_2.csv, ...) сравниваются
по-сегментно (t_ms не смешиваются между сегментами); в compare.json пишется
`segments` с полными per-segment метриками, верхний уровень — агрегат по
сегментам (для 1 сегмента совпадает с прежним форматом). Только stdlib Python;
исходные логи только читаются.
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path

FLIGHT_STATUS_ARMED = 0x01
FLIGHT_STATUS_BLACKBOX_ACTIVE = 0x04
FLIGHT_STATUS_BLACKBOX_FULL = 0x08
FLIGHT_STATUS_MSP_CONNECTED = 0x10
FLIGHT_STATUS_GYRO_OVERFLOW = 0x80
STATUS_NORMALIZED_MASK = FLIGHT_STATUS_ARMED | FLIGHT_STATUS_GYRO_OVERFLOW
STATUS_CAPABILITY_MASK = (FLIGHT_STATUS_BLACKBOX_ACTIVE |
                          FLIGHT_STATUS_BLACKBOX_FULL |
                          FLIGHT_STATUS_MSP_CONNECTED)
ALLOWED_NORMALIZED_KEYS = ("0x00", "0x01", "0x80", "0x81")
FSR_RAD_S = 2000.0 * math.pi / 180.0  # 2000 dps FSR
OVERFLOW_TRIGGER_RAD_S = 0.98 * FSR_RAD_S
RAD_TO_DPS = 180.0 / math.pi
MAX_SEGMENTS = 64


def normalize_status(status: int) -> int:
    return status & STATUS_NORMALIZED_MASK


def status_has_overflow(status: int) -> bool:
    return (status & FLIGHT_STATUS_GYRO_OVERFLOW) != 0


def status_equivalent(a: int, b: int) -> bool:
    return normalize_status(a) == normalize_status(b)


def list_segment_csvs(session_dir: Path) -> list[Path]:
    """T-212: последовательные сегменты flight.csv, flight_2.csv, ..."""
    out: list[Path] = []
    p = session_dir / "flight.csv"
    if p.is_file():
        out.append(p)
    idx = 2
    while idx <= MAX_SEGMENTS:
        q = session_dir / f"flight_{idx}.csv"
        if q.is_file():
            out.append(q)
            idx += 1
        else:
            break
    return out


def read_log(path: Path) -> dict:
    """Читает CSV-лог: события с t_ms и строки с нужными колонками."""
    header: list[str] = []
    events: list[dict] = []
    rows: list[dict] = []
    pending_events: list[str] = []
    last_t = 0
    with path.open("r", encoding="utf-8", errors="replace") as f:
        for line in f:
            s = line.strip()
            if not s:
                continue
            if s.startswith("#"):
                body = s[1:].strip()
                if body.startswith("event="):
                    ev = body[6:]
                    pending_events.append(ev)
                continue
            if not header:
                header = [c.strip() for c in s.split(",")]
                continue
            parts = s.split(",")
            if len(parts) != len(header):
                continue
            row = dict(zip(header, parts))
            try:
                t_ms = int(float(row["t_ms"]))
            except (KeyError, ValueError):
                continue
            for ev in pending_events:
                events.append({"t_ms": t_ms, "event": ev})
            pending_events.clear()
            last_t = t_ms
            rec = {"t_ms": t_ms}
            for key in ("roll", "pitch", "yaw", "armed", "status",
                        "vbat", "ibat", "soc", "m0", "m1", "m2", "m3"):
                if key in row:
                    try:
                        rec[key] = float(row[key]) if key not in ("status",) else int(row[key], 0)
                    except ValueError:
                        pass
            rows.append(rec)
        for ev in pending_events:
            events.append({"t_ms": last_t, "event": ev})
    return {"header": header, "events": events, "rows": rows}


def analyze(path: Path) -> dict:
    log = read_log(path)
    rows = log["rows"]
    events = log["events"]
    crashes = [e for e in events if e["event"] == "crash" or e["event"].startswith("crash ")]
    respawns = [e for e in events if e["event"] == "respawn" or e["event"].startswith("respawn ")]

    raw_hist: dict[str, int] = {}
    norm_hist: dict[str, int] = {}
    overflow_samples = 0
    overflow_runs = 0
    low_peak_runs = 0
    in_run = False
    run_peak = 0.0
    prev_peak = 0.0
    sat_samples = 0
    gyro_peak = 0.0
    armed_mismatch = 0

    for r in rows:
        st = r.get("status")
        if st is not None:
            raw_hist[f"0x{st:08x}"] = raw_hist.get(f"0x{st:08x}", 0) + 1
            nk = f"0x{normalize_status(st):02x}"
            norm_hist[nk] = norm_hist.get(nk, 0) + 1
            if "armed" in r:
                armed_bit = 1 if (st & FLIGHT_STATUS_ARMED) else 0
                if armed_bit != (1 if r["armed"] >= 0.5 else 0):
                    armed_mismatch += 1
        g = [abs(float(r.get(k, 0.0))) for k in ("roll", "pitch", "yaw")]
        peak = max(g)
        gyro_peak = max(gyro_peak, peak)
        if peak >= OVERFLOW_TRIGGER_RAD_S:
            sat_samples += 1
        if st is not None and status_has_overflow(st):
            overflow_samples += 1
            if not in_run:
                overflow_runs += 1
                in_run = True
                run_peak = max(peak, prev_peak)
            else:
                run_peak = max(run_peak, peak)
        else:
            if in_run:
                if run_peak <= OVERFLOW_TRIGGER_RAD_S:
                    low_peak_runs += 1
                in_run = False
            prev_peak = peak
    if in_run and run_peak <= OVERFLOW_TRIGGER_RAD_S:
        low_peak_runs += 1

    return {
        "path": str(path),
        "rows": len(rows),
        "events": events,
        "crash_count": len(crashes),
        "respawn_count": len(respawns),
        "first_crash_ms": crashes[0]["t_ms"] if crashes else None,
        "first_respawn_ms": respawns[0]["t_ms"] if respawns else None,
        "raw_status_hist": raw_hist,
        "normalized_status_hist": norm_hist,
        "overflow_samples": overflow_samples,
        "overflow_runs": overflow_runs,
        "low_peak_runs": low_peak_runs,
        "sat_samples": sat_samples,
        "sat_fraction": (sat_samples / len(rows)) if rows else 0.0,
        "gyro_peak_dps": gyro_peak * RAD_TO_DPS,
        "armed_bit_mismatch_rows": armed_mismatch,
        "capability_bits_present": any(
            (int(k, 0) & STATUS_CAPABILITY_MASK) != 0 for k in raw_hist),
        "rows_data": rows,
    }


def _pearson(xs: list[float], ys: list[float]) -> float | None:
    n = min(len(xs), len(ys))
    if n < 2:
        return None
    mx = sum(xs[:n]) / n
    my = sum(ys[:n]) / n
    sxx = sum((x - mx) ** 2 for x in xs[:n])
    syy = sum((y - my) ** 2 for y in ys[:n])
    sxy = sum((xs[i] - mx) * (ys[i] - my) for i in range(n))
    if sxx <= 0.0 or syy <= 0.0:
        return None
    return sxy / math.sqrt(sxx * syy)


def _empty_stats() -> dict:
    return {"n": 0, "se": 0.0, "sq_bf": [0.0, 0.0, 0.0],
            "sq_cr": [0.0, 0.0, 0.0], "dot": [0.0, 0.0, 0.0]}


def _stats_add(acc: dict, st: dict) -> None:
    acc["n"] += st["n"]
    acc["se"] += st["se"]
    for k in range(3):
        acc["sq_bf"][k] += st["sq_bf"][k]
        acc["sq_cr"][k] += st["sq_cr"][k]
        acc["dot"][k] += st["dot"][k]


def _traj_stats(bf_rows: list[dict], cr_rows: list[dict], limit: int | None) -> dict:
    n = min(len(bf_rows), len(cr_rows))
    if limit is not None:
        n = min(n, max(0, limit))
    st = _empty_stats()
    st["n"] = n
    if n == 0:
        return st
    se = 0.0
    sq_bf = st["sq_bf"]
    sq_cr = st["sq_cr"]
    dot = st["dot"]
    for i in range(n):
        for k, axis in enumerate(("roll", "pitch", "yaw")):
            a = float(bf_rows[i].get(axis, 0.0))
            b = float(cr_rows[i].get(axis, 0.0))
            d = b - a
            se += d * d
            sq_bf[k] += a * a
            sq_cr[k] += b * b
            dot[k] += a * b
    st["se"] = se
    return st


def _traj_format(st: dict) -> dict:
    n = st["n"]
    if n == 0:
        return {"rows": 0, "diff_rms_dps": None, "corr": [None, None, None]}
    diff_rms = math.sqrt(st["se"] / (3.0 * n)) * RAD_TO_DPS
    corr = []
    for k in range(3):
        den = math.sqrt(st["sq_bf"][k] * st["sq_cr"][k])
        corr.append(st["dot"][k] / den if den > 0.0 else None)
    return {"rows": n, "diff_rms_dps": diff_rms, "corr": corr}


def _trajectory(bf_rows: list[dict], cr_rows: list[dict], limit: int | None) -> dict:
    return _traj_format(_traj_stats(bf_rows, cr_rows, limit))


def _compare_paths(bf_path: Path, cr_path: Path):
    bf = analyze(bf_path)
    cr = analyze(cr_path)
    bf_rows = bf.pop("rows_data")
    cr_rows = cr.pop("rows_data")
    min_crash_candidates = [t for t in (bf["first_crash_ms"], cr["first_crash_ms"])
                            if t is not None]
    first_crash = min(min_crash_candidates) if min_crash_candidates else None
    first_idx = min(len(bf_rows), len(cr_rows))
    if first_crash is not None:
        # t_ms — строка лога с шагом 1 мс (sample_rate_hz=1000); окно строго
        # до строки крэша (строка t=first_crash исключается).
        first_idx = min(first_idx, first_crash)
    full_stats = _traj_stats(bf_rows, cr_rows, None)
    pre_stats = _traj_stats(bf_rows, cr_rows, first_idx)
    status_contract_ok = (
        bf["armed_bit_mismatch_rows"] == 0 and cr["armed_bit_mismatch_rows"] == 0 and
        all(k in ALLOWED_NORMALIZED_KEYS for k in bf["normalized_status_hist"]) and
        all(k in ALLOWED_NORMALIZED_KEYS for k in cr["normalized_status_hist"])
    )
    result = {
        "bf": {k: v for k, v in bf.items() if k != "rows_data"},
        "cr": {k: v for k, v in cr.items() if k != "rows_data"},
        "first_crash_any_ms": first_crash,
        "trajectory": {"full": _traj_format(full_stats),
                       "before_first_crash": _traj_format(pre_stats)},
        "status_contract_ok": status_contract_ok,
    }
    return result, full_stats, pre_stats


def compare_pair(bf_path: Path, cr_path: Path) -> dict:
    result, _, _ = _compare_paths(bf_path, cr_path)
    entry = {"segment": 1, "bf_csv": str(bf_path), "cr_csv": str(cr_path)}
    entry.update(result)
    out = dict(result)
    out["segments"] = [entry]
    return out


def _aggregate_analyze(items: list[dict], seg_indexed: bool = True) -> dict:
    if not items:
        return {}
    out = {
        "path": items[0].get("path", ""),
        "rows": sum(it["rows"] for it in items),
        "events": [],
        "crash_count": sum(it["crash_count"] for it in items),
        "respawn_count": sum(it["respawn_count"] for it in items),
        "first_crash_ms": None,
        "first_respawn_ms": None,
        "raw_status_hist": {},
        "normalized_status_hist": {},
        "overflow_samples": sum(it["overflow_samples"] for it in items),
        "overflow_runs": sum(it["overflow_runs"] for it in items),
        "low_peak_runs": sum(it["low_peak_runs"] for it in items),
        "sat_samples": sum(it["sat_samples"] for it in items),
        "sat_fraction": 0.0,
        "gyro_peak_dps": max(it["gyro_peak_dps"] for it in items),
        "armed_bit_mismatch_rows": sum(it["armed_bit_mismatch_rows"] for it in items),
        "capability_bits_present": any(it["capability_bits_present"] for it in items),
    }
    crash_ts = [it["first_crash_ms"] for it in items if it["first_crash_ms"] is not None]
    resp_ts = [it["first_respawn_ms"] for it in items if it["first_respawn_ms"] is not None]
    out["first_crash_ms"] = min(crash_ts) if crash_ts else None
    out["first_respawn_ms"] = min(resp_ts) if resp_ts else None
    for idx, it in enumerate(items, 1):
        for k, v in it["raw_status_hist"].items():
            out["raw_status_hist"][k] = out["raw_status_hist"].get(k, 0) + v
        for k, v in it["normalized_status_hist"].items():
            out["normalized_status_hist"][k] = out["normalized_status_hist"].get(k, 0) + v
        for ev in it["events"]:
            if seg_indexed:
                out["events"].append({"segment": idx, **ev})
            else:
                out["events"].append(ev)
    out["sat_fraction"] = (out["sat_samples"] / out["rows"]) if out["rows"] else 0.0
    return out


def compare_session_pair(bf_segs: list[Path], cr_segs: list[Path]) -> dict:
    """T-212: per-segment сравнение сессии; верхний уровень — агрегат."""
    segment_results: list[dict] = []
    agg_full = _empty_stats()
    agg_pre = _empty_stats()
    first_crashes = []
    for idx, (bf_path, cr_path) in enumerate(zip(bf_segs, cr_segs), 1):
        result, full_stats, pre_stats = _compare_paths(bf_path, cr_path)
        _stats_add(agg_full, full_stats)
        _stats_add(agg_pre, pre_stats)
        if result["first_crash_any_ms"] is not None:
            first_crashes.append(result["first_crash_any_ms"])
        entry = {"segment": idx, "bf_csv": str(bf_path), "cr_csv": str(cr_path)}
        entry.update(result)
        segment_results.append(entry)
    bf_agg = _aggregate_analyze([s["bf"] for s in segment_results])
    cr_agg = _aggregate_analyze([s["cr"] for s in segment_results])
    return {
        "bf": bf_agg,
        "cr": cr_agg,
        "first_crash_any_ms": min(first_crashes) if first_crashes else None,
        "trajectory": {"full": _traj_format(agg_full),
                       "before_first_crash": _traj_format(agg_pre)},
        "status_contract_ok": all(s["status_contract_ok"] for s in segment_results),
        "segments": segment_results,
    }


def find_cr_session(cr_run_dir: Path) -> Path | None:
    if (cr_run_dir / "flight.csv").is_file():
        return cr_run_dir
    for p in sorted(cr_run_dir.rglob("flight.csv")):
        return p.parent
    return None


def compare_dirs(source_dir: Path, cr_dir: Path) -> dict:
    manifest = {}
    mp = cr_dir / "manifest.json"
    if mp.is_file():
        try:
            manifest = json.loads(mp.read_text(encoding="utf-8"))
        except Exception:
            manifest = {}
    by_session = {}
    for run in manifest.get("runs", []):
        key = run.get("source_session") or Path(run.get("source_dir", "")).name
        out_dir = run.get("cr_output_dir")
        if key and out_dir:
            sess = Path(out_dir)
            if sess.is_dir() and list_segment_csvs(sess):
                by_session[key] = sess
    pairs = []
    for bf_dir in sorted(p for p in source_dir.iterdir() if p.is_dir()):
        bf_segs = list_segment_csvs(bf_dir)
        if not bf_segs:
            continue
        cr_sess = by_session.get(bf_dir.name)
        if cr_sess is None:
            cr_sess = find_cr_session(cr_dir / bf_dir.name)
        if cr_sess is None:
            pairs.append({"session": bf_dir.name, "error": "no CR replay log"})
            continue
        cr_segs = list_segment_csvs(cr_sess)
        if len(cr_segs) != len(bf_segs):
            pairs.append({
                "session": bf_dir.name,
                "error": f"segment count mismatch: bf={len(bf_segs)} cr={len(cr_segs)}",
                "bf_segments_count": len(bf_segs),
                "cr_segments_count": len(cr_segs),
            })
            continue
        if len(bf_segs) == 1:
            res = compare_pair(bf_segs[0], cr_segs[0])
        else:
            res = compare_session_pair(bf_segs, cr_segs)
        res["session"] = bf_dir.name
        res["source_segments_count"] = len(bf_segs)
        res["cr_segments_count"] = len(cr_segs)
        pairs.append(res)
    return {"source_dir": str(source_dir), "cr_dir": str(cr_dir), "pairs": pairs}


def _fmt_rms(v) -> str:
    return "n/a" if v is None else f"{v:.2f}dps"


def main() -> int:
    ap = argparse.ArgumentParser(description="Compare BF flight logs with CR replay logs")
    ap.add_argument("--source-dir", required=True)
    ap.add_argument("--cr-dir", required=True)
    ap.add_argument("--out", default="", help="optional JSON output path")
    args = ap.parse_args()
    result = compare_dirs(Path(args.source_dir).resolve(), Path(args.cr_dir).resolve())
    for p in result["pairs"]:
        if "error" in p:
            print(f"{p['session']}: ERROR {p['error']}")
            continue
        bf, cr = p["bf"], p["cr"]
        pre = p["trajectory"]["before_first_crash"]
        full = p["trajectory"]["full"]
        segs = p.get("segments", [])
        print(f"{p['session']}: crash {bf['crash_count']}->{cr['crash_count']} "
              f"respawn {bf['respawn_count']}->{cr['respawn_count']} "
              f"crash_ms {bf['first_crash_ms']}->{cr['first_crash_ms']} "
              f"ovf {bf['overflow_samples']}->{cr['overflow_samples']} "
              f"runs {bf['overflow_runs']}->{cr['overflow_runs']} "
              f"low_peak {bf['low_peak_runs']}->{cr['low_peak_runs']} "
              f"peak {bf['gyro_peak_dps']:.1f}->{cr['gyro_peak_dps']:.1f}dps "
              f"status_ok={p['status_contract_ok']} "
              f"pre_rms={_fmt_rms(pre['diff_rms_dps'])} "
              f"full_rms={_fmt_rms(full['diff_rms_dps'])} segments={len(segs)}")
        if len(segs) > 1:
            for s in segs:
                sb, sc = s["bf"], s["cr"]
                spre = s["trajectory"]["before_first_crash"]
                sfull = s["trajectory"]["full"]
                print(f"  seg {s['segment']}: rows {sb['rows']}->{sc['rows']} "
                      f"crash {sb['crash_count']}->{sc['crash_count']} "
                      f"respawn {sb['respawn_count']}->{sc['respawn_count']} "
                      f"ovf {sb['overflow_samples']}->{sc['overflow_samples']} "
                      f"runs {sb['overflow_runs']}->{sc['overflow_runs']} "
                      f"low_peak {sb['low_peak_runs']}->{sc['low_peak_runs']} "
                      f"peak {sb['gyro_peak_dps']:.1f}->{sc['gyro_peak_dps']:.1f}dps "
                      f"status_ok={s['status_contract_ok']} "
                      f"pre_rms={_fmt_rms(spre['diff_rms_dps'])} "
                      f"full_rms={_fmt_rms(sfull['diff_rms_dps'])}")
    if args.out:
        Path(args.out).write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n",
                                  encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
