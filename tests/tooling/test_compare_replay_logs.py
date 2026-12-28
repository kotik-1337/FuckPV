#!/usr/bin/env python3
"""test_compare_replay_logs.py — T-208: self-test compare_replay_logs.py.

Проверяет на синтетических BF/CR логах:
  - normalize(x)=x&0x81: BF base 0x15 ~ CR base 0x01; BF 0x95 ~ CR 0x81;
  - overflow определяется битом 0x80 и НЕ маскируется (0x95 != 0x15, 0x81 != 0x01);
  - capability-биты BLACKBOX/MSP игнорируются при сравнении;
  - счётчики crash/respawn, overflow samples/runs, low_peak_runs, sat fraction;
  - diff RMS траектории до первого крэша и за сессию;
  - compare_dirs находит CR-сессии через manifest.json.
Только stdlib Python.
"""
from __future__ import annotations

import argparse
import importlib.util
import json
import math
import shutil
import sys
import tempfile
from pathlib import Path

COLS = ["t_ms", "wall_time", "wall_ms", "rc_a", "rc_e", "rc_t", "rc_r",
        "roll", "pitch", "yaw", "armed", "status",
        "m0", "m1", "m2", "m3", "dshot0", "dshot1", "dshot2", "dshot3",
        "vbat", "ibat", "cell_v_min", "soc"]


class Checker:
    def __init__(self):
        self.checks = 0
        self.fails = 0

    def check(self, cond, msg):
        self.checks += 1
        if not cond:
            print(f"FAIL: {msg}", file=sys.stderr)
            self.fails += 1


def load_module(path: Path):
    spec = importlib.util.spec_from_file_location("compare_replay_logs", path)
    mod = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(mod)
    return mod


def write_log(path: Path, rows: list[tuple], events: dict[int, list[str]] | None = None):
    """rows: (t_ms, gx, gy, gz, armed, status)."""
    events = events or {}
    lines = [
        "# format_version=1",
        "# kind=flight_log_csv",
        "# sample_rate_hz=1000",
        "# columns=" + ",".join(COLS),
        "# event=start segment=1",
        ",".join(COLS),
    ]
    for (t, gx, gy, gz, armed, status) in rows:
        for ev in events.get(t, []):
            lines.append(f"# event={ev}")
        lines.append(
            f"{t},2026-01-01T00:00:00.000Z,{t},1500,1500,1000,1500,"
            f"{gx:.5f},{gy:.5f},{gz:.5f},{armed},0x{status:08x},"
            "0.070,0.070,0.070,0.070,143,143,143,143,25.00,1.00,4.167,1.000")
    lines.append("# event=end reason=disarm rows=0")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--script", required=True)
    args = ap.parse_args()
    mod = load_module(Path(args.script).resolve())
    chk = Checker()

    # 1) Контракт normalize/overflow.
    chk.check(mod.normalize_status(0x15) == 0x01, "normalize BF base 0x15 -> 0x01")
    chk.check(mod.normalize_status(0x01) == 0x01, "normalize CR base 0x01 -> 0x01")
    chk.check(mod.normalize_status(0x95) == 0x81, "normalize BF 0x95 -> 0x81")
    chk.check(mod.normalize_status(0x81) == 0x81, "normalize CR 0x81 -> 0x81")
    chk.check(mod.normalize_status(0x10) == 0x00, "normalize MSP-only -> 0x00")
    chk.check(mod.normalize_status(0x00) == 0x00, "normalize 0x00 -> 0x00")
    chk.check(mod.normalize_status(0x90) == 0x80,
              "normalize new BF disarmed overflow 0x90 -> 0x80")
    chk.check(mod.normalize_status(0x80) == 0x80,
              "normalize new CR disarmed overflow 0x80 -> 0x80")
    chk.check(mod.status_has_overflow(0x95) and mod.status_has_overflow(0x81),
              "overflow bit 0x80 in 0x95/0x81")
    chk.check(mod.status_has_overflow(0x90) and mod.status_has_overflow(0x80),
              "overflow bit 0x80 in new 0x90/0x80")
    chk.check(not mod.status_has_overflow(0x15) and not mod.status_has_overflow(0x01),
              "no overflow bit in 0x15/0x01")
    chk.check(not mod.status_has_overflow(0x10) and not mod.status_has_overflow(0x00),
              "no overflow bit in 0x10/0x00")
    chk.check(mod.status_equivalent(0x95, 0x81), "0x95 equivalent to 0x81")
    chk.check(mod.status_equivalent(0x15, 0x01), "0x15 equivalent to 0x01")
    chk.check(mod.status_equivalent(0x90, 0x80), "0x90 equivalent to 0x80")
    chk.check(mod.status_equivalent(0x10, 0x00), "0x10 equivalent to 0x00")
    chk.check(not mod.status_equivalent(0x95, 0x15),
              "overflow 0x95 not equivalent to 0x15 (masking guard)")
    chk.check(not mod.status_equivalent(0x81, 0x01),
              "overflow 0x81 not equivalent to 0x01 (masking guard)")
    chk.check(not mod.status_equivalent(0x90, 0x10),
              "new overflow 0x90 not equivalent to disarmed 0x10 (masking guard)")
    chk.check(not mod.status_equivalent(0x80, 0x00),
              "new overflow 0x80 not equivalent to disarmed 0x00 (masking guard)")
    chk.check(mod.status_equivalent(0x04, 0x10),
              "capability bits ignored (0x04 vs 0x10 both normalize to 0)")

    work = Path(tempfile.mkdtemp(prefix="replay_cmp_"))
    try:
        # 2) Синтетическая пара: BF 0x15/0x95, CR 0x01/0x81, крэш/респавн и overflow.
        src_dir = work / "bf" / "20260101-000001"
        cr_dir = work / "cr" / "20260101-000001" / "ts"
        src_dir.mkdir(parents=True)
        cr_dir.mkdir(parents=True)

        # 20 строк: крэш на t=5; 3 сэмпла overflow (t=6..8) с пиком 40 rad/s,
        # плюс серия low-peak overflow (t=12..13) без пика > 0.98*FSR.
        fsr_trigger = 0.98 * 2000.0 * math.pi / 180.0
        bf_rows = []
        cr_rows = []
        for t in range(20):
            if 6 <= t <= 8 or 12 <= t <= 13:
                st_bf, st_cr = 0x95, 0x81
            else:
                st_bf, st_cr = 0x15, 0x01
            # траектория: до t=5 совпадает, после — расходится
            gx = 0.5 if t < 5 else (1.0 + 0.1 * t if t < 12 else 3.0)
            gy = 0.2
            gz = -0.3
            if 6 <= t <= 8:
                gy = 40.0  # выше триггера 0.98*FSR
            elif 12 <= t <= 13:
                gy = 5.0   # ниже триггера -> low_peak run
            bf_rows.append((t, gx, gy, gz, 1, st_bf))
            cr_rows.append((t, gx * 1.001, gy, gz, 1, st_cr))
        events = {5: ["crash count=1", "respawn count=1"]}
        write_log(src_dir / "flight.csv", bf_rows, events)
        write_log(cr_dir / "flight.csv", cr_rows, events)
        meta = {"session_local": "20260101-000001", "duration_ms": 19, "end_reason": "disarm"}
        (src_dir / "meta.json").write_text(json.dumps(meta), encoding="utf-8")
        (cr_dir / "meta.json").write_text(json.dumps(meta), encoding="utf-8")

        a_bf = mod.analyze(src_dir / "flight.csv")
        a_cr = mod.analyze(cr_dir / "flight.csv")
        chk.check(a_bf["crash_count"] == 1 and a_cr["crash_count"] == 1,
                  f"crash counts {a_bf['crash_count']}/{a_cr['crash_count']}")
        chk.check(a_bf["first_crash_ms"] == 5 and a_cr["first_crash_ms"] == 5,
                  "first crash t_ms=5")
        chk.check(a_bf["overflow_samples"] == 5 and a_cr["overflow_samples"] == 5,
                  f"overflow samples {a_bf['overflow_samples']}/{a_cr['overflow_samples']}")
        chk.check(a_bf["overflow_runs"] == 2 and a_cr["overflow_runs"] == 2,
                  f"overflow runs {a_bf['overflow_runs']}/{a_cr['overflow_runs']}")
        chk.check(a_bf["low_peak_runs"] == 1 and a_cr["low_peak_runs"] == 1,
                  f"low_peak_runs {a_bf['low_peak_runs']}/{a_cr['low_peak_runs']}")
        chk.check(a_bf["armed_bit_mismatch_rows"] == 0 and
                  a_cr["armed_bit_mismatch_rows"] == 0, "armed bit matches armed column")
        chk.check(a_bf["capability_bits_present"] and not a_cr["capability_bits_present"],
                  "BF capability bits present, CR absent")
        chk.check(a_bf["normalized_status_hist"].keys() == a_cr["normalized_status_hist"].keys(),
                  f"normalized hist keys {a_bf['normalized_status_hist']} / "
                  f"{a_cr['normalized_status_hist']}")
        chk.check(a_bf["sat_fraction"] > 0.0 and a_cr["sat_fraction"] > 0.0,
                  "sat fraction computed")

        pair = mod.compare_pair(src_dir / "flight.csv", cr_dir / "flight.csv")
        chk.check(pair["status_contract_ok"], "pair status contract ok")
        chk.check(len(pair.get("segments", [])) == 1 and
                  pair["segments"][0]["bf"]["rows"] == pair["bf"]["rows"],
                  "single compare_pair exposes 1 segment with same metrics")
        pre = pair["trajectory"]["before_first_crash"]
        full = pair["trajectory"]["full"]
        chk.check(pre["diff_rms_dps"] is not None and pre["rows"] == 5,
                  f"pre-crash trajectory rows={pre['rows']} want 5")
        chk.check(full["diff_rms_dps"] is not None and
                  full["diff_rms_dps"] >= pre["diff_rms_dps"],
                  f"full rms {full['diff_rms_dps']} >= pre {pre['diff_rms_dps']}")

        # 3) compare_dirs через manifest.json.
        cr_root = work / "cr"
        manifest = {
            "all_ok": True,
            "runs": [{
                "source_session": "20260101-000001",
                "source_dir": str(work / "bf" / "20260101-000001"),
                "cr_output_dir": str(cr_dir),
            }],
        }
        (cr_root / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
        res = mod.compare_dirs(work / "bf", cr_root)
        chk.check(len(res["pairs"]) == 1 and "error" not in res["pairs"][0],
                  f"compare_dirs pairs={len(res['pairs'])}")
        if res["pairs"] and "error" not in res["pairs"][0]:
            p0 = res["pairs"][0]
            chk.check(p0["cr"]["overflow_samples"] == 5 and
                      p0["bf"]["overflow_samples"] == 5,
                      "compare_dirs overflow samples")

        # 4) Маскирование overflow не проходит: CR 0x01 при BF 0x95 -> !equivalent.
        chk.check(not mod.status_equivalent(0x95, 0x01),
                  "compare guard: overflow vs base differs")

        # 5) T-212: новая семантика — промежуточный armed=0 и disarmed+overflow
        # 0x80/0x90 без legacy 0x15/0x95; контракт статуса зелёный.
        src2 = work / "bf" / "20260101-000002"
        cr2 = work / "cr" / "20260101-000002" / "ts"
        src2.mkdir(parents=True)
        cr2.mkdir(parents=True)
        bf_rows2 = []
        cr_rows2 = []
        for t in range(10):
            if t == 2:
                armed, st_bf, st_cr = 0, 0x00, 0x00
            elif t == 3:
                armed, st_bf, st_cr = 0, 0x80, 0x80
            elif t == 4:
                armed, st_bf, st_cr = 0, 0x10, 0x00
            elif t == 5:
                armed, st_bf, st_cr = 0, 0x90, 0x80
            else:
                armed, st_bf, st_cr = 1, 0x01, 0x01
            bf_rows2.append((t, 0.1, 0.2, -0.3, armed, st_bf))
            cr_rows2.append((t, 0.1, 0.2, -0.3, armed, st_cr))
        events2 = {2: ["crash count=1"], 4: ["respawn count=1"], 6: ["rearm"]}
        write_log(src2 / "flight.csv", bf_rows2, events2)
        write_log(cr2 / "flight.csv", cr_rows2, events2)
        meta2 = {"session_local": "20260101-000002", "duration_ms": 9, "end_reason": "disarm"}
        (src2 / "meta.json").write_text(json.dumps(meta2), encoding="utf-8")
        (cr2 / "meta.json").write_text(json.dumps(meta2), encoding="utf-8")
        pair2 = mod.compare_pair(src2 / "flight.csv", cr2 / "flight.csv")
        chk.check(pair2["status_contract_ok"],
                  "new-semantics pair status contract ok (0x80/0x00 allowed)")
        chk.check(pair2["bf"]["normalized_status_hist"] == pair2["cr"]["normalized_status_hist"],
                  f"new-semantics normalized hist "
                  f"{pair2['bf']['normalized_status_hist']} / "
                  f"{pair2['cr']['normalized_status_hist']}")
        chk.check(pair2["bf"]["overflow_samples"] == 2 and
                  pair2["cr"]["overflow_samples"] == 2,
                  f"new-semantics overflow by bit 0x80 "
                  f"{pair2['bf']['overflow_samples']}/{pair2['cr']['overflow_samples']}")
        chk.check(pair2["bf"]["armed_bit_mismatch_rows"] == 0 and
                  pair2["cr"]["armed_bit_mismatch_rows"] == 0,
                  "new-semantics armed bit matches armed column")
        chk.check(pair2["bf"]["first_crash_ms"] == 2 and
                  pair2["cr"]["first_crash_ms"] == 2,
                  "new-semantics crash/respawn events parsed")

        # 6) T-212: multi-segment (2 сегмента) — per-segment сравнение, t_ms не
        # смешиваются; метрики статуса/crash/overflow сохранены и агрегированы.
        src3 = work / "bf" / "20260101-000003"
        cr3 = work / "cr" / "20260101-000003" / "ts"
        src3.mkdir(parents=True)
        cr3.mkdir(parents=True)
        seg1_bf, seg1_cr, seg2_bf, seg2_cr = [], [], [], []
        for t in range(10):
            if 3 <= t <= 4:
                st_bf, st_cr = 0x95, 0x81
            else:
                st_bf, st_cr = 0x15, 0x01
            gx = 40.0 if 3 <= t <= 4 else 0.5
            seg1_bf.append((t, gx, 0.2, -0.3, 1, st_bf))
            seg1_cr.append((t, gx * 1.001, 0.2, -0.3, 1, st_cr))
        for t in range(6):
            st_bf = 0x95 if t == 3 else 0x15
            st_cr = 0x81 if t == 3 else 0x01
            seg2_bf.append((t, 5.0, 0.2, -0.3, 1, st_bf))
            seg2_cr.append((t, 5.0 * 1.001, 0.2, -0.3, 1, st_cr))
        events1 = {2: ["crash count=1"], 5: ["respawn count=1"]}
        events2 = {1: ["crash count=1"], 2: ["respawn count=1"]}
        write_log(src3 / "flight.csv", seg1_bf, events1)
        write_log(cr3 / "flight.csv", seg1_cr, events1)
        write_log(src3 / "flight_2.csv", seg2_bf, events2)
        write_log(cr3 / "flight_2.csv", seg2_cr, events2)
        meta3 = {"session_local": "20260101-000003", "duration_ms": 5,
                 "end_reason": "disarm", "segments": 2, "rows_total": 16}
        (src3 / "meta.json").write_text(json.dumps(meta3), encoding="utf-8")
        (cr3 / "meta.json").write_text(json.dumps(meta3), encoding="utf-8")

        # Несовпадение числа сегментов (старый compare молча сравнивал только
        # первый сегмент и не замечал потерю второго).
        src4 = work / "bf" / "20260101-000004"
        cr4 = work / "cr" / "20260101-000004" / "ts"
        src4.mkdir(parents=True)
        cr4.mkdir(parents=True)
        write_log(src4 / "flight.csv", seg1_bf, events1)
        write_log(src4 / "flight_2.csv", seg2_bf, events2)
        write_log(cr4 / "flight.csv", seg1_cr, events1)

        manifest["runs"] += [
            {"source_session": "20260101-000003",
             "source_dir": str(work / "bf" / "20260101-000003"),
             "cr_output_dir": str(cr3.parent)},
            {"source_session": "20260101-000004",
             "source_dir": str(work / "bf" / "20260101-000004"),
             "cr_output_dir": str(cr4.parent)},
        ]
        (cr_root / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
        res3 = mod.compare_dirs(work / "bf", cr_root)
        p3 = next((p for p in res3["pairs"] if p["session"] == "20260101-000003"), None)
        chk.check(p3 is not None and "error" not in p3,
                  f"multi compare_dirs pair found/ok: {p3.get('error') if p3 else None}")
        if p3 and "error" not in p3:
            segs = p3.get("segments", [])
            chk.check(len(segs) == 2, f"multi segments len={len(segs)} want 2")
            if len(segs) == 2:
                s1, s2 = segs[0], segs[1]
                chk.check(s1["segment"] == 1 and s2["segment"] == 2,
                          "multi segment indices 1/2")
                chk.check(s1["bf"]["rows"] == 10 and s1["cr"]["rows"] == 10,
                          f"seg1 rows {s1['bf']['rows']}/{s1['cr']['rows']}")
                chk.check(s2["bf"]["rows"] == 6 and s2["cr"]["rows"] == 6,
                          f"seg2 rows {s2['bf']['rows']}/{s2['cr']['rows']}")
                chk.check(s1["bf"]["crash_count"] == 1 and s2["bf"]["crash_count"] == 1,
                          "per-segment crash counts")
                chk.check(s1["trajectory"]["before_first_crash"]["rows"] == 2 and
                          s2["trajectory"]["before_first_crash"]["rows"] == 1,
                          f"per-segment pre rows "
                          f"{s1['trajectory']['before_first_crash']['rows']}/"
                          f"{s2['trajectory']['before_first_crash']['rows']}")
                chk.check(s1["trajectory"]["full"]["rows"] == 10 and
                          s2["trajectory"]["full"]["rows"] == 6,
                          "per-segment full rows (t_ms not mixed)")
                chk.check(s1["bf"]["overflow_samples"] == 2 and
                          s2["bf"]["overflow_samples"] == 1,
                          "per-segment overflow samples")
                chk.check(s1["bf"]["overflow_runs"] == 1 and
                          s2["bf"]["overflow_runs"] == 1,
                          "per-segment overflow runs")
                chk.check(s1["bf"]["low_peak_runs"] == 0 and
                          s2["bf"]["low_peak_runs"] == 1,
                          "per-segment low_peak runs")
                chk.check(s1["status_contract_ok"] and s2["status_contract_ok"],
                          "per-segment status contract ok")
            chk.check(p3["bf"]["rows"] == 16 and p3["cr"]["rows"] == 16,
                      f"aggregate rows={p3['bf']['rows']}/{p3['cr']['rows']}")
            chk.check(p3["bf"]["crash_count"] == 2 and p3["cr"]["crash_count"] == 2,
                      "aggregate crash count=2")
            chk.check(p3["bf"]["respawn_count"] == 2 and p3["cr"]["respawn_count"] == 2,
                      "aggregate respawn count=2")
            chk.check(p3["bf"]["overflow_samples"] == 3 and
                      p3["cr"]["overflow_samples"] == 3,
                      "aggregate overflow samples=3")
            chk.check(p3["bf"]["overflow_runs"] == 2 and p3["cr"]["overflow_runs"] == 2,
                      "aggregate overflow runs=2")
            chk.check(p3["bf"]["low_peak_runs"] == 1 and p3["cr"]["low_peak_runs"] == 1,
                      "aggregate low_peak runs=1")
            chk.check(p3["trajectory"]["full"]["rows"] == 16 and
                      p3["trajectory"]["before_first_crash"]["rows"] == 3,
                      f"aggregate trajectory rows full="
                      f"{p3['trajectory']['full']['rows']} pre="
                      f"{p3['trajectory']['before_first_crash']['rows']}")
            chk.check(p3["status_contract_ok"], "aggregate status contract ok")
        p4 = next((p for p in res3["pairs"] if p["session"] == "20260101-000004"), None)
        chk.check(p4 is not None and "error" in p4 and
                  "segment count mismatch" in p4.get("error", ""),
                  f"segment count mismatch detected: {p4}")
    finally:
        shutil.rmtree(work, ignore_errors=True)

    if chk.fails:
        print(f"test_compare_replay_logs: FAIL ({chk.fails}/{chk.checks})", file=sys.stderr)
        return 1
    print(f"test_compare_replay_logs: PASS ({chk.checks} checks)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
