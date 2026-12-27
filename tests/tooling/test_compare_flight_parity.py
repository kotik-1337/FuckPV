#!/usr/bin/env python3
"""test_compare_flight_parity.py — T-193: self-test логики компаратора CR<->BF.

Проверяет без peer-бинарей (детерминированно):
  - прежние Level A проверки step/doublet/sine/center не ослаблены;
  - новые сценарии T-193 в compare_flight_parity.py: double-step (kind 6),
    low-throttle/airmode-off (kind 7), GYRO_OVERFLOW/0x95 (kind 8),
    Racing-метрики (motor_cmd/dshot/spread/vbat/ibat/saturation/overflow);
  - отсутствие peer-бинаря даёт SKIP (код 77).
"""
from __future__ import annotations

import argparse
import importlib.util
import subprocess
import sys
from pathlib import Path


class Checker:
    def __init__(self) -> None:
        self.checks = 0
        self.fails = 0

    def check(self, cond: bool, msg: str) -> None:
        self.checks += 1
        if not cond:
            print(f"FAIL: {msg}")
            self.fails += 1


def load_module(path: Path):
    spec = importlib.util.spec_from_file_location("compare_flight_parity", path)
    mod = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(mod)
    return mod


def base_case(cid: str, kind: int, **kw):
    c = {
        "id": cid,
        "kind": kind,
        "axis": 0,
        "sat": 0,
        "off": 0,
        "fast": 1,
        "class_id": 5,
        "preset_id": 0,
        "finite": 1,
        "sign_ok": 1,
        "want": 0.6632,
        "want2": 0.0,
        "mean": 0.6632,
        "mean2": 0.0,
        "rms": 0.0,
        "peak": 0.7,
        "overshoot_pct": 17.0,
        "rise_ms": 30.0,
        "lag_ms": 0.0,
        "post_max": 0.08,
        "settle_ms": 110.0,
        "cross_max": 0.0,
        "angle_deg": 37.0,
        "pos_dh_m": 1.0,
        "pos_dv_m": -0.2,
        "roll_deg": 0.0,
        "pitch_deg": 0.0,
        "value": 0.0,
        "hover_us": 1234.0,
        "overflow_hits": 0,
        "overflow_clear_ms": 0.0,
        "overflow_spread": 0.0,
        "normal_spread": 0.0,
        "armed_ticks": 0,
        "motor_n": 0,
        "motor_mean": 0.0,
        "motor_min": 0.0,
        "motor_max": 0.0,
        "motor_spread": 0.0,
        "motor0": 0.0,
        "motor1": 0.0,
        "motor2": 0.0,
        "motor3": 0.0,
        "dshot_max": 0.0,
        "motor_sat_ticks": 0,
        "motor_idle_ticks": 0,
        "vbat_min": 0.0,
        "vbat_end": 0.0,
        "ibat_max": 0.0,
        "ibat_end": 0.0,
    }
    c.update(kw)
    return c


def run_compare(mod, ca, cb):
    r = mod.Report()
    mod.compare_case(ca, cb, r)
    return r


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--script", required=True)
    args = ap.parse_args()
    script = Path(args.script).resolve()
    mod = load_module(script)
    chk = Checker()

    # 1) Прежний step: PASS при малом расхождении, FAIL при превышении допуска.
    ca = base_case("step_roll_p_0.2", 0)
    cb = base_case("step_roll_p_0.2", 0, mean=0.6644)
    r = run_compare(mod, ca, cb)
    chk.check(len(r.a_fail) == 0 and r.passed > 0, "legacy step passes with small diff")
    cb_bad = base_case("step_roll_p_0.2", 0, mean=0.9)
    r = run_compare(mod, ca, cb_bad)
    chk.check(any("steady mean" in e for e in r.a_fail),
              "legacy step steady tolerance not weakened")

    # 2) double-step (kind 6): корректная пара проходит; нарушение уровня/монотонности ловится.
    d1 = base_case("dstep_roll_p", 6, mean=0.6633, mean2=2.1671, want=0.6632,
                   want2=2.1642, settle_ms=190.0, rms=0.002, angle_deg=78.0)
    d2 = base_case("dstep_roll_p", 6, mean=0.6645, mean2=2.1680, want=0.6632,
                   want2=2.1642, settle_ms=190.0, rms=0.002, angle_deg=78.0)
    r = run_compare(mod, d1, d2)
    chk.check(len(r.a_fail) == 0, "T-193 double-step paired pass")
    d_bad = dict(d2)
    d_bad["mean2"] = 1.2
    r = run_compare(mod, d1, d_bad)
    chk.check(any("steady level2" in e for e in r.a_fail),
              "T-193 double-step level2 diff caught")
    d_mono = dict(d2)
    d_mono["mean2"] = 0.4
    r = run_compare(mod, d1, d_mono)
    chk.check(any("monotonic levels" in e for e in r.a_fail),
              "T-193 double-step monotonicity caught")

    # 3) low-throttle/airmode-off (kind 7).
    l1 = base_case("lowthr_roll_full_1000", 7, axis=0, value=0.465, mean=0.465,
                   armed_ticks=64, motor_n=64, motor_mean=0.3025, motor_min=0.07,
                   motor_max=0.535, motor_spread=0.465, motor0=0.07, motor1=0.535,
                   motor2=0.535, motor3=0.07, dshot_max=1095.0)
    l2 = dict(l1)
    r = run_compare(mod, l1, l2)
    chk.check(len(r.a_fail) == 0, "T-193 low-throttle paired pass")
    l_bad = dict(l2)
    l_bad["motor1"] = 0.60
    r = run_compare(mod, l1, l_bad)
    chk.check(any("motor per-motor" in e for e in r.a_fail),
              "T-193 low-throttle per-motor diff caught")
    l_unarmed = dict(l2)
    l_unarmed["armed_ticks"] = 0
    r = run_compare(mod, l1, l_unarmed)
    chk.check(any("armed" in e for e in r.a_fail),
              "T-193 low-throttle armed check caught")

    # 4) overflow 0x95 (kind 8).
    o1 = base_case("overflow_spike_fsr", 8, value=50.0, mean=50.0,
                   overflow_hits=520, overflow_clear_ms=50.0,
                   overflow_spread=0.0, normal_spread=0.66, armed_ticks=0)
    o2 = base_case("overflow_spike_fsr", 8, value=50.125, mean=50.125,
                   overflow_hits=521, overflow_clear_ms=50.125,
                   overflow_spread=0.0, normal_spread=0.66, armed_ticks=0)
    r = run_compare(mod, o1, o2)
    chk.check(len(r.a_fail) == 0, "T-193 overflow paired pass")
    o_bad = dict(o2)
    o_bad["overflow_clear_ms"] = 65.0
    r = run_compare(mod, o1, o_bad)
    chk.check(any("latch clear time" in e for e in r.a_fail),
              "T-193 overflow latch window caught")
    o_norm = dict(o2)
    o_norm["normal_spread"] = 0.0
    r = run_compare(mod, o1, o_norm)
    chk.check(any("PID active after clear" in e for e in r.a_fail),
              "T-193 overflow PID-active-after-clear caught")

    # 4b) T-204 overflow boundary (kind 10): нет ложных срабатываний на границе
    # крэша/респавна, реальный спайк ловится.
    b1 = base_case("overflow_boundary_t204", 10, value=50.0, mean=50.0,
                   overflow_hits=520, overflow_false_hits=0,
                   overflow_clear_ms=50.0, overflow_spread=0.0,
                   normal_spread=0.66, armed_ticks=0)
    b2 = dict(b1, overflow_hits=521, overflow_clear_ms=50.125)
    r = run_compare(mod, b1, b2)
    chk.check(len(r.a_fail) == 0, "T-204 overflow boundary paired pass")
    b_false = dict(b2, overflow_false_hits=2)
    r = run_compare(mod, b1, b_false)
    chk.check(any("no false overflow" in e for e in r.a_fail),
              "T-204 false boundary overflow caught")

    # 5) Racing-метрики (preset_id!=0): моторы/питание/класс/overflow.
    r1 = base_case("r5_step_roll_0.2", 0, preset_id=1, class_id=5,
                   motor_n=8000, motor_mean=0.2217, motor_min=0.070, motor_max=0.36,
                   motor_spread=0.0068, motor0=0.22, motor1=0.22, motor2=0.22,
                   motor3=0.22, dshot_max=737.0, motor_sat_ticks=0,
                   motor_idle_ticks=0, vbat_min=23.1, vbat_end=23.0,
                   ibat_max=48.0, ibat_end=30.0)
    r2 = dict(r1)
    r2["motor_mean"] = 0.2230
    r2["vbat_min"] = 23.12
    r2["ibat_max"] = 49.0
    r = run_compare(mod, r1, r2)
    chk.check(len(r.a_fail) == 0, "T-193 racing paired pass")
    r_bad = dict(r2)
    r_bad["motor_mean"] = 0.30
    r = run_compare(mod, r1, r_bad)
    chk.check(any("motor mean" in e for e in r.a_fail),
              "T-193 racing motor mean caught")
    r_vbat = dict(r2)
    r_vbat["vbat_min"] = 22.5
    r = run_compare(mod, r1, r_vbat)
    chk.check(any("vbat min" in e for e in r.a_fail),
              "T-193 racing vbat caught")
    r_cls = dict(r2)
    r_cls["class_id"] = 7
    r = run_compare(mod, r1, r_cls)
    chk.check(any("same class/preset" in e for e in r.a_fail),
              "T-193 racing class mismatch caught")
    r_ovf = dict(r2)
    r_ovf["overflow_hits"] = 5
    r = run_compare(mod, r1, r_ovf)
    chk.check(any("overflow 0x95 parity" in e for e in r.a_fail),
              "T-193 racing overflow mismatch caught")

    # 6) Полные стики (sat=2): знак/ограниченность/устойчивость + mean diff.
    f1 = base_case("step_roll_p_1.0", 0, sat=2, want=11.6937, mean=11.7094,
                   rms=0.1185, settle_ms=229.0)
    f2 = base_case("step_roll_p_1.0", 0, sat=2, want=11.6937, mean=11.7084,
                   rms=0.1177, settle_ms=229.0)
    r = run_compare(mod, f1, f2)
    chk.check(len(r.a_fail) == 0, "T-193 full-stick paired pass")
    f_bad = dict(f2)
    f_bad["mean"] = 15.0
    r = run_compare(mod, f1, f_bad)
    chk.check(any("bounded" in e for e in r.a_fail),
              "T-193 full-stick bounded caught")

    # 7) Прекондишены Level A: airmode-off, tune=0, yaw limit 3.6.
    da = {"airmode": 0, "tune_zero": 1, "yaw_limit_rps": 3.6, "mode": "fast"}
    db = dict(da)
    rep = mod.Report()
    mod.check_preconditions(da, db, rep)
    chk.check(len(rep.a_fail) == 0, "preconditions pass")
    db_bad = dict(db, airmode=1, yaw_limit_rps=3.0)
    rep = mod.Report()
    mod.check_preconditions(da, db_bad, rep)
    chk.check(len(rep.a_fail) >= 2, "precondition violations caught")

    # 8) CLI: отсутствие peer-бинаря -> SKIP 77.
    proc = subprocess.run([sys.executable, str(script), "--a", "missing_a.exe",
                           "--b", "missing_b.exe"], stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True)
    chk.check(proc.returncode == 77, f"missing peer returns 77 (got {proc.returncode})")

    print(f"== compare_flight_parity selftest checks={chk.checks} fails={chk.fails} ==")
    if chk.fails == 0:
        print("ALL TESTS PASSED")
    return 0 if chk.fails == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
