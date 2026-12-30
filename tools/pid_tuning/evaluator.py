# SPDX-License-Identifier: MIT
"""Deterministic offline response model for candidate evaluation (T-223).

The model is a documented, versioned simplification of a Betaflight 4.5.1
rate loop driven by the physical plant derived from the descriptor (inertia,
angular authority alpha_max, current limit, pack resistance, sample rate).  It
exists so that the offline pipeline can rank/evaluate candidate profiles
deterministically on the same recorded setpoint/throttle protocol without
changing any runtime code or needing a live BF instance.

For candidate acceptance in T-224/T-225 real fresh BF logs / SITL remain the
source of truth; the pipeline records ``evaluation_source`` and flags model/log
mismatch explicitly.  Plug-in evaluators can be added to ``EVALUATORS``.

Every math operation is deterministic (no time/random/env; PRNG is splitmix64).
"""
from __future__ import annotations

import math

from . import EVALUATOR_VERSION
from .metrics import DeterministicRng, analyze_session, combine_metrics, metric_summary

# BF 4.5.1 motor mix (contract motor order FR, RL, FL, RR).
ROLL_MIX = [1.0, -1.0, -1.0, 1.0]
PITCH_MIX = [1.0, -1.0, 1.0, -1.0]
YAW_MIX = [1.0, 1.0, -1.0, -1.0]


def sim_rate_hz(descriptor: dict, cfg: dict) -> float:
    ev = cfg["evaluator"]
    fs = descriptor.get("sample_rate_hz") or 1000.0
    try:
        fs = float(fs)
    except (TypeError, ValueError):
        fs = 1000.0
    if fs <= 0:
        fs = 1000.0
    return min(fs, float(ev["sim_dt_max_hz"]))


def _resample_nearest(t_src: list[float], y_src: list[float], n: int, dt: float) -> list[float]:
    if not y_src:
        return [0.0] * n
    out = []
    j = 0
    m = len(y_src)
    for i in range(n):
        x = i * dt
        while j + 1 < m and t_src[j + 1] <= x:
            j += 1
        out.append(y_src[j])
    return out


def build_scenario_from_trace(trace: dict, cfg: dict, max_s: float | None = None) -> dict:
    """Build a deterministic simulation scenario from a session/clean trace."""
    ev = cfg["evaluator"]
    max_s = float(max_s if max_s is not None else ev["scenario_max_s"])
    t = trace["t"]
    if not t:
        return {"t": [], "sp": [[], [], []], "rc": [], "throttle_us": [], "n": 0, "dt": 1.0,
                "source": "empty"}
    # choose first contiguous valid region from t[0] up to max_s
    t0 = t[0]
    dt_med = 0.001
    if len(t) > 1:
        diffs = [t[i + 1] - t[i] for i in range(len(t) - 1) if t[i + 1] > t[i]]
        if diffs:
            diffs.sort()
            dt_med = diffs[len(diffs) // 2]
    fs = min(1.0 / dt_med if dt_med > 0 else 1000.0,
             float(ev["sim_dt_max_hz"]))
    fs = max(100.0, fs)
    dt = 1.0 / fs
    n = max(1, int(round(max_s * fs)))
    # truncate to actual trace duration
    duration = t[-1] - t0
    n = max(1, min(n, int(round(duration * fs)) + 1))
    grid = [i * dt for i in range(n)]
    t_rel = [x - t0 for x in t]
    sp = [[], [], []]
    for a in range(3):
        src = [row[a] if row[a] is not None and not math.isnan(row[a]) else 0.0
               for row in trace["sp"]]
        sp[a] = _resample_nearest(t_rel, src, n, dt)
    thr = _resample_nearest(t_rel, trace.get("throttle_us") or [1500.0] * len(t), n, dt)
    if trace.get("rc"):
        rc = []
        rc_src = trace["rc"]
        r0 = _resample_nearest(t_rel, [r[0] for r in rc_src], n, dt)
        r1 = _resample_nearest(t_rel, [r[1] for r in rc_src], n, dt)
        r3 = _resample_nearest(t_rel, [r[3] for r in rc_src], n, dt)
        for i in range(n):
            rc.append([r0[i], r1[i], thr[i], r3[i]])
    else:
        rc = [[1500.0, 1500.0, thr[i], 1500.0] for i in range(n)]
    return {"t": grid, "sp": sp, "rc": rc, "throttle_us": thr, "n": n, "dt": dt,
            "fs_hz": fs, "source": "trace"}


def synthetic_protocol(duration_s: float = 3.0, fs_hz: float = 1000.0) -> dict:
    """Deterministic BF 4.5.1 test protocol (report Appendix B-like, compact).

    hover 0.4 s → throttle ramp → roll/pitch/yaw steps at mid/high throttle
    with 200 ms plateaus and return → descent.  Identical for every drone.
    """
    dt = 1.0 / fs_hz
    n = int(round(duration_s * fs_hz))
    sp = [[0.0] * n for _ in range(3)]
    rc = []
    thr_us = []
    pulses = [
        # (axis, t_start_s, t_end_s, amplitude_dps)
        (0, 0.30, 0.50, 250.0),
        (1, 0.58, 0.78, 250.0),
        (0, 0.86, 0.98, -180.0),
        (2, 1.06, 1.26, 200.0),
        (1, 1.34, 1.48, -200.0),
        (0, 1.56, 1.76, 280.0),
        (1, 1.84, 2.00, -220.0),
    ]
    for i in range(n):
        t = i * dt
        if t < 0.20:
            thr = 1450.0
        elif t < 1.55:
            thr = 1450.0 + (t - 0.20) / 1.35 * 400.0
        elif t < 2.85:
            thr = 1910.0
        else:
            thr = max(1200.0, 1910.0 - (t - 2.85) / max(1e-9, duration_s - 2.85) * 400.0)
        thr = max(1000.0, min(2000.0, thr))
        thr_us.append(thr)
        for axis, ts, te, amp in pulses:
            if ts <= t < te:
                # smooth 20 ms ramp-in/out to keep FF realistic
                ramp = 0.02
                a = min(1.0, (t - ts) / ramp, (te - t) / ramp + 0.0)
                a = max(0.0, min(1.0, a))
                sp[axis][i] += amp * a
        # map setpoint to stick deflection for release-event detection
        def stick(axis_amp):
            if abs(axis_amp) < 1e-6:
                return 1500.0
            return 1500.0 + (1.0 if axis_amp > 0 else -1.0) * min(500.0, 150.0 + abs(axis_amp))
        rc.append([stick(sp[0][i]), stick(sp[1][i]), thr, stick(sp[2][i])])
    grid = [i * dt for i in range(n)]
    return {"t": grid, "sp": sp, "rc": rc, "throttle_us": thr_us, "n": n, "dt": dt,
            "fs_hz": fs_hz, "source": "synthetic_protocol"}


def _pt1_alpha(cutoff_hz: float, dt: float) -> float:
    if cutoff_hz is None or cutoff_hz <= 0:
        return 1.0
    return 1.0 - math.exp(-2.0 * math.pi * cutoff_hz * dt)


def simulate_trace(profile: dict, descriptor: dict, plant: dict, scenario: dict,
                   cfg: dict) -> dict:
    """Simulate a BF-4.5.1-like session trace for profile theta on scenario."""
    ev = cfg["evaluator"]
    n = int(scenario["n"])
    dt = float(scenario["dt"])
    if n <= 0 or plant.get("valid") is False:
        return {
            "id": "sim", "t": [], "gyro_dps": [], "setpoint_dps": [], "rc": [],
            "motors": [], "vbat_v": [], "ibat_a": [], "status": [], "armed": [],
            "pid_p": [], "pid_i": [], "pid_d": [], "pid_f": [], "events": [],
            "has_setpoint": True, "has_vbat": True, "has_ibat": True,
            "has_status": True, "has_pid_terms": True,
        }
    alpha_max = plant.get("alpha_max_rad_s2") or [500.0, 500.0, 200.0]
    i_full = float(plant.get("i_full_model_a") or plant.get("i_limit_burst_a") or 50.0)
    r_total = float((plant.get("battery") or {}).get("r_total_ohm") or 0.0)
    v_rest = float((plant.get("battery") or {}).get("v_rest_pack_v") or 0.0)
    p_scale = float(ev["pterm_scale"])
    i_scale = float(ev["iterm_scale"])
    d_gain = float(ev["dterm_gain"])
    ff_gain = float(ev["feedforward_gain"])
    tau = max(1e-4, float(ev["actuator_tau_s"]))
    damping = float(ev["rate_damping_s"])
    noise_amp = float(ev["noise_dps"])
    seed = int(ev["noise_seed"]) + int(cfg["seed"])
    rngs = [DeterministicRng(seed + 1000 * (a + 1)) for a in range(3)]
    pid_p = list(profile["pid_p"])
    pid_i = list(profile["pid_i"])
    pid_d = list(profile["pid_d"])
    pid_ff = list(profile["pid_ff"])
    iterm_limit = float(profile.get("iterm_limit", 400.0) or 400.0)
    sum_lim = [float(profile.get("pid_sum_limit", 500.0) or 500.0),
               float(profile.get("pid_sum_limit", 500.0) or 500.0),
               float(profile.get("pid_sum_limit_yaw", 400.0) or 400.0)]
    tpa_rate = float(profile.get("tpa_rate_pct", 0.0) or 0.0) / 100.0
    tpa_bp = float(profile.get("tpa_breakpoint_us", 1350.0) or 1350.0)
    gyro_cut = float(profile.get("gyro_lpf1_max_hz", 500.0) or 500.0)
    dterm_cut = float(profile.get("dterm_lpf1_max_hz", 150.0) or 150.0)
    gyro_cut = min(gyro_cut, 0.49 / dt)
    dterm_cut = min(dterm_cut, 0.49 / dt)
    gyro_g = _pt1_alpha(gyro_cut, dt)
    dterm_g = _pt1_alpha(dterm_cut, dt)
    state = {
        "gyro": [0.0, 0.0, 0.0],       # true rate dps
        "gyro_f": [0.0, 0.0, 0.0],     # filtered measured rate dps
        "gyro_prev_f": [0.0, 0.0, 0.0],
        "i_term": [0.0, 0.0, 0.0],
        "d_f": [0.0, 0.0, 0.0],
        "u_act": [0.0, 0.0, 0.0],
        "sp_prev": [scenario["sp"][a][0] for a in range(3)],
    }
    out_t = list(scenario["t"])
    out_sp = [[], [], []]
    out_gyro = []
    out_rc = []
    out_motors = []
    out_vbat = []
    out_ibat = []
    out_pp = [[], [], []]
    out_pi = [[], [], []]
    out_pd = [[], [], []]
    out_pf = [[], [], []]
    thr_list = scenario["throttle_us"]
    for i in range(n):
        thr_us = float(thr_list[i])
        thr_n = max(0.0, min(1.0, (thr_us - 1000.0) / 1000.0))
        headroom = max(0.0, 2.0 * min(thr_n, 1.0 - thr_n))
        tpa_factor = 1.0
        if tpa_rate > 0.0 and thr_us > tpa_bp:
            tpa_factor = max(0.0, 1.0 - tpa_rate * min(1.0, (thr_us - tpa_bp) / max(1.0, 2000.0 - tpa_bp)))
        u_vec = [0.0, 0.0, 0.0]
        terms = []
        for a in range(3):
            sp = float(scenario["sp"][a][i])
            out_sp[a].append(sp)
            noise = (rngs[a].random() * 2.0 - 1.0) * noise_amp * math.sqrt(3.0)
            meas = state["gyro"][a] + noise
            state["gyro_f"][a] += gyro_g * (meas - state["gyro_f"][a])
            g = state["gyro_f"][a]
            err = sp - g
            p_term = pid_p[a] * p_scale * err
            # I term with windup fraction
            i_raw = pid_i[a] * i_scale * err * dt
            i_lim = iterm_limit * max(0.0, 1.0 - 0.0)
            state["i_term"][a] = max(-iterm_limit, min(iterm_limit, state["i_term"][a] + i_raw))
            i_term = state["i_term"][a]
            dgyro_per_s = (g - state["gyro_prev_f"][a]) / dt
            # documented versioned model gains (see config.evaluator)
            d_raw = -pid_d[a] * d_gain * dgyro_per_s
            state["d_f"][a] += dterm_g * (d_raw - state["d_f"][a])
            d_term = state["d_f"][a] * tpa_factor
            dsp = (sp - state["sp_prev"][a])
            dsp_per_ms = dsp / (dt * 1000.0)
            f_term = pid_ff[a] * ff_gain * dsp_per_ms
            total = p_term + i_term + d_term + f_term
            total = max(-sum_lim[a], min(sum_lim[a], total))
            u_vec[a] = total / max(1.0, sum_lim[a])
            terms.append((p_term, i_term, d_term, f_term))
            state["sp_prev"][a] = sp
        # mix to motors for saturation + current
        mix_vals = []
        for k in range(4):
            raw = thr_n + 0.5 * (u_vec[0] * ROLL_MIX[k] + u_vec[1] * PITCH_MIX[k]
                                 + 0.5 * u_vec[2] * YAW_MIX[k])
            mix_vals.append(max(0.0, min(1.0, raw)))
        # per-axis effective command limited by available differential authority
        for a in range(3):
            u_req = max(-1.0, min(1.0, u_vec[a]))
            u_eff = max(-headroom, min(headroom, u_req))
            state["u_act"][a] += (u_eff - state["u_act"][a]) * min(1.0, dt / tau)
            alpha_dps_s2 = state["u_act"][a] * alpha_max[a] * 180.0 / math.pi
            state["gyro"][a] += (alpha_dps_s2 - damping * state["gyro"][a]) * dt
            state["gyro_prev_f"][a] = state["gyro_f"][a]
            out_pp[a].append(round(terms[a][0], 4))
            out_pi[a].append(round(terms[a][1], 4))
            out_pd[a].append(round(terms[a][2], 4))
            out_pf[a].append(round(terms[a][3], 4))
        out_gyro.append([round(state["gyro_f"][a], 5) for a in range(3)])
        out_rc.append(list(scenario["rc"][i]))
        out_motors.append(mix_vals)
        amp = abs(u_vec[0]) + abs(u_vec[1]) + abs(u_vec[2])
        ibat = max(0.0, i_full * (thr_n ** 2) * (1.0 + 0.2 * amp))
        out_ibat.append(round(ibat, 5))
        out_vbat.append(round(max(0.0, v_rest - ibat * r_total), 5))
    n_rows = n
    return {
        "id": "sim",
        "t": out_t,
        "gyro_dps": out_gyro,
        "setpoint_dps": [[out_sp[0][i], out_sp[1][i], out_sp[2][i]] for i in range(n_rows)],
        "rc": out_rc,
        "motors": out_motors,
        "vbat_v": out_vbat,
        "ibat_a": out_ibat,
        "status": [0] * n_rows,
        "armed": [1] * n_rows,
        "pid_p": [[out_pp[0][i], out_pp[1][i], out_pp[2][i]] for i in range(n_rows)],
        "pid_i": [[out_pi[0][i], out_pi[1][i], out_pi[2][i]] for i in range(n_rows)],
        "pid_d": [[out_pd[0][i], out_pd[1][i], out_pd[2][i]] for i in range(n_rows)],
        "pid_f": [[out_pf[0][i], out_pf[1][i], out_pf[2][i]] for i in range(n_rows)],
        "events": [],
        "has_setpoint": True,
        "has_vbat": True,
        "has_ibat": True,
        "has_status": True,
        "has_pid_terms": True,
    }


def evaluate_profile(profile: dict, descriptor: dict, plant: dict, scenario: dict,
                     cfg: dict) -> dict:
    """Simulate candidate profile and return combined metrics + summary."""
    trace = simulate_trace(profile, descriptor, plant, scenario, cfg)
    if not trace["t"]:
        return {"available": False, "metrics": None, "summary": metric_summary({})}
    session = {
        "id": "eval_sim",
        "meta": {"backend": "betaflight"},
        "path": "sim",
        "manifest": {},
        "sources": {"bbl": False, "csv": False},
        **{k: trace[k] for k in (
            "t", "gyro_dps", "setpoint_dps", "rc", "motors", "vbat_v", "ibat_a",
            "cell_v_min_v", "soc", "status", "armed", "pid_p", "pid_i", "pid_d",
            "pid_f", "throttle_us", "has_setpoint", "has_vbat", "has_ibat",
            "has_status", "has_pid_terms", "events", "warnings") if k in trace},
    }
    session.setdefault("cell_v_min_v", [math.nan] * len(trace["t"]))
    session.setdefault("soc", [math.nan] * len(trace["t"]))
    session.setdefault("throttle_us", [r[2] for r in trace["rc"]])
    session.setdefault("has_soc", False)
    session.setdefault("warnings", [])
    m = analyze_session(session, descriptor, profile, cfg)
    comb = combine_metrics([m], cfg)
    return {
        "available": bool(m.get("available")),
        "metrics": comb,
        "summary": metric_summary(comb),
        "evaluation_source": "offline_model:" + EVALUATOR_VERSION,
    }


EVALUATORS = {
    "builtin": evaluate_profile,
}
