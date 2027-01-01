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


def sim_substeps(descriptor: dict, scenario: dict, cfg: dict) -> int:
    ev = cfg["evaluator"]
    dt = float(scenario.get("dt") or 0.001)
    if dt <= 0:
        return 1
    if not ev.get("use_tick_rate_substeps", True):
        return 1
    tick_hz = descriptor.get("tick_rate_hz") or 8000.0
    try:
        tick_hz = float(tick_hz)
    except (TypeError, ValueError):
        tick_hz = 8000.0
    if tick_hz <= 0:
        return 1
    sub = int(round(tick_hz * dt))
    return max(1, min(int(ev.get("max_substeps", 8)), sub))


def simulate_trace(profile: dict, descriptor: dict, plant: dict, scenario: dict,
                   cfg: dict) -> dict:
    """Simulate a BF-4.5.1-like session trace for profile theta on scenario.

    Output is sampled on the scenario grid (typically 1 kHz, like the real
    logs), while the rate loop and filters are integrated with substeps at the
    descriptor tick_rate_hz (8 kHz for BF 4.5.1) — a 1 kHz discrete loop is
    numerically unstable for the physical alpha_max of these quads and does not
    match the real 8 kHz FC loop.  Battery current is clamped by the physical
    burst current limit derived from the descriptor (the app current limiter).
    """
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
    sub = sim_substeps(descriptor, scenario, cfg)
    dt_s = dt / float(sub)
    alpha_scale = float(ev.get("plant_alpha_scale", 1.0) or 1.0)
    alpha_max = list(plant.get("alpha_max_rad_s2") or [500.0, 500.0, 200.0])
    alpha_max = [float(x) * alpha_scale for x in alpha_max[:3]]
    i_full = float(ev.get("current_i_full_a") or plant.get("i_full_model_a") or plant.get("i_limit_burst_a") or 50.0)
    i_limit_burst = float(plant.get("i_limit_burst_a") or 0.0)
    r_total = float((plant.get("battery") or {}).get("r_total_ohm") or 0.0)
    v_rest = float((plant.get("battery") or {}).get("v_rest_pack_v") or 0.0)
    p_scale = float(ev["pterm_scale"])
    i_scale = float(ev["iterm_scale"])
    d_gain = float(ev["dterm_gain"])
    ff_gain = float(ev["feedforward_gain"])
    tau = max(1e-4, float(ev["actuator_tau_s"]))
    damping = float(ev["rate_damping_s"])
    noise_amp = float(ev["noise_dps"]) * math.sqrt(float(sub))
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
    tpa_rate = float(profile.get("tpa_rate_pct", 0.0) or 0.0) * 0.01
    tpa_bp = float(profile.get("tpa_breakpoint_us", 1350.0) or 1350.0)
    tpa_low_rate = float(profile.get("tpa_low_rate_pct", 0.0) or 0.0)
    tpa_low_bp = float(profile.get("tpa_low_breakpoint_us", 1050.0) or 1050.0)
    tb = max(0.0, min(0.99, (tpa_bp - 1000.0) / 1000.0))
    tpa_mult = (tpa_rate / max(1e-6, 1.0 - tb)) if tpa_rate > 0.0 else 0.0
    tlb = max(0.01, min(1.0, (tpa_low_bp - 1000.0) / 1000.0))
    tlb = min(tlb, tb) if tb > 0 else tlb
    tpa_low_mult = tpa_low_rate / (100.0 * tlb) if tlb > 0 else 0.0
    ag_gain = float(profile.get("anti_gravity_gain", profile.get("anti_gravity", 0.0)) or 0.0)
    ag_p_gain_pct = float(profile.get("anti_gravity_p_gain", ag_gain) or 0.0)
    ag_cut = float(profile.get("anti_gravity_cutoff_hz", 5.0) or 0.0)
    ag_alpha = _pt1_alpha(ag_cut, dt)
    ag_p_gain = ag_p_gain_pct * 0.01 * 0.0034
    motor_idle = float(profile.get("motor_idle", 0.070) or 0.070)
    motor_range = float(profile.get("motor_range", 0.930) or 0.930)
    d_min_cfg = list(profile.get("d_min", [0.0, 0.0, 0.0]) or [0.0, 0.0, 0.0])
    d_min_pct = [1.0, 1.0, 1.0]
    for a in range(3):
        try:
            dv = float(d_min_cfg[a])
            pdv = float(pid_d[a])
        except (IndexError, TypeError, ValueError):
            continue
        if 0.0 < dv < pdv:
            d_min_pct[a] = max(0.0, min(1.0, dv / pdv))
    windup_pct = float(profile.get("iterm_windup_pct", 85.0) or 0.0)
    windup_inv = 1.0 / (1.0 - 0.01 * windup_pct) if windup_pct > 0.0 else 0.0
    relax_raw = str(profile.get("iterm_relax", "") or "").upper()
    relax_axes = [False, False, False]
    if "RPY" in relax_raw:
        relax_axes = [True, True, True]
    else:
        if "R" in relax_raw:
            relax_axes[0] = True
        if "P" in relax_raw:
            relax_axes[1] = True
        if "Y" in relax_raw:
            relax_axes[2] = True
    relax_type = str(profile.get("iterm_relax_type", "SETPOINT") or "SETPOINT").upper()
    relax_cut = float(profile.get("iterm_relax_cutoff_hz", 15.0) or 0.0)
    relax_alpha = _pt1_alpha(relax_cut, dt) if relax_cut > 0.0 else 0.0
    relax_rate = float(ev.get("iterm_relax_rate_dps", 150.0) or 150.0)
    ff_smooth_pct = float(profile.get("ff_smooth_pct", 0.0) or 0.0)
    ff_tau = 0.0
    if ff_smooth_pct > 0.0:
        ff_tau = float(ev.get("ff_smooth_tau_s", 0.004)) * min(2.0, ff_smooth_pct / 30.0)
    ff_alpha = (1.0 - math.exp(-dt / ff_tau)) if ff_tau > 0.0 else 1.0
    use_dyn_lpf = bool(ev.get("use_dyn_lpf", True))
    use_lpf2 = bool(ev.get("use_lpf2", True))
    gyro_min = float(profile.get("gyro_lpf1_min_hz", profile.get("gyro_lpf1_max_hz", 500.0)) or 500.0)
    gyro_max = float(profile.get("gyro_lpf1_max_hz", 500.0) or 500.0)
    gyro_expo = float(profile.get("gyro_lpf1_dyn_expo", 5.0) or 0.0)
    gyro_lpf2 = float(profile.get("gyro_lpf2_static_hz", 500.0) or 500.0)
    dterm_min = float(profile.get("dterm_lpf1_min_hz", profile.get("dterm_lpf1_max_hz", 150.0)) or 150.0)
    dterm_max = float(profile.get("dterm_lpf1_max_hz", 150.0) or 150.0)
    dterm_expo = float(profile.get("dterm_lpf1_dyn_expo", 5.0) or 0.0)
    dterm_lpf2 = float(profile.get("dterm_lpf2_static_hz", 150.0) or 150.0)
    if gyro_max <= 0:
        gyro_max = gyro_min
    if dterm_max <= 0:
        dterm_max = dterm_min
    cap_hz = 0.49 / dt_s
    gyro_lpf2_g = _pt1_alpha(min(gyro_lpf2, cap_hz), dt_s) if use_lpf2 else 1.0
    dterm_lpf2_g = _pt1_alpha(min(dterm_lpf2, cap_hz), dt_s) if use_lpf2 else 1.0
    clamp_current = bool(ev.get("current_limit_clamp", True)) and i_limit_burst > 0.0
    state = {
        "gyro": [0.0, 0.0, 0.0],       # true rate dps
        "gyro_f": [0.0, 0.0, 0.0],     # LPF1 filtered measured rate dps
        "gyro_f2": [0.0, 0.0, 0.0],    # LPF2 filtered measured rate dps
        "gyro_prev_f": [0.0, 0.0, 0.0],
        "i_term": [0.0, 0.0, 0.0],
        "d_f": [0.0, 0.0, 0.0],
        "d_f2": [0.0, 0.0, 0.0],
        "u_act": [0.0, 0.0, 0.0],
        "sp_prev": [scenario["sp"][a][0] for a in range(3)],
        "prev_thr_n": max(0.0, min(1.0, (float(scenario["throttle_us"][0]) - 1000.0) / 1000.0)),
        "ag_lpf": 0.0,
        "iterm_acc": 0.0,
        "mix_range": 0.0,
        "relax_lpf": [0.0, 0.0, 0.0],
        "gyro_prev_outer": [0.0, 0.0, 0.0],
        "ff_f": [0.0, 0.0, 0.0],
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
    sp_src = scenario["sp"]
    twopi = 2.0 * math.pi
    for i in range(n):
        thr_us = float(thr_list[i])
        thr_n = max(0.0, min(1.0, (thr_us - 1000.0) / 1000.0))
        if use_dyn_lpf:
            t_dyn = max(0.0, min(1.0, thr_n))
            curve = t_dyn * (1.0 - t_dyn) * (gyro_expo * 0.1) + t_dyn
            gyro_cut = min(cap_hz, gyro_min + (gyro_max - gyro_min) * curve)
            dterm_cut = min(cap_hz, dterm_min + (dterm_max - dterm_min) * curve)
        else:
            gyro_cut = min(cap_hz, gyro_max)
            dterm_cut = min(cap_hz, dterm_max)
        gyro_g = _pt1_alpha(gyro_cut, dt_s)
        dterm_g = _pt1_alpha(dterm_cut, dt_s)
        # TPA (BF 4.5.1 fc_update_tpa semantics, D only)
        if tpa_mult > 0.0:
            if thr_n >= tlb or tpa_low_rate <= 0.0:
                rate = tpa_mult * max(thr_n - tb, 0.0)
            else:
                rate = tpa_low_mult * (tlb - thr_n)
            tpa_factor = max(0.0, 1.0 - rate)
        else:
            tpa_factor = 1.0
        # Anti-gravity: throttle derivative filtered by cutoff; P boost and I accelerator
        deriv = abs(thr_n - state["prev_thr_n"]) / dt
        inv = 1.0 - thr_n
        deriv *= inv * inv
        if thr_n > state["prev_thr_n"]:
            deriv *= inv * 0.5
        state["prev_thr_n"] = thr_n
        state["ag_lpf"] += ag_alpha * (deriv - state["ag_lpf"])
        ag_throttle_d = state["ag_lpf"] * ag_gain
        state["iterm_acc"] = ag_throttle_d * 0.34
        # windup protection from previous tick's motor mix range (fc_parity semantics)
        dyn_ci = 1.0
        if windup_inv > 0.0:
            dyn_ci = max(0.0, min(1.0, (1.0 - state["mix_range"]) * windup_inv))
        sp_current = [float(sp_src[a][i]) for a in range(3)]
        # I-term relax (BF 4.5.1 semantics): attenuate I accumulation when the
        # filtered setpoint (or gyro) change rate is high.  Profile-driven mask
        # (RP / RPY / R / P / Y) and cutoff.
        relax_factors = [1.0, 1.0, 1.0]
        for a in range(3):
            if not relax_axes[a]:
                continue
            if relax_type == "GYRO":
                rate = (state["gyro_f2"][a] - state["gyro_prev_outer"][a]) / dt
            else:
                rate = (sp_current[a] - state["sp_prev"][a]) / dt
            if relax_alpha > 0.0:
                state["relax_lpf"][a] += relax_alpha * (rate - state["relax_lpf"][a])
                rv = state["relax_lpf"][a]
            else:
                rv = rate
            relax_factors[a] = 1.0 / (1.0 + (abs(rv) / max(1.0, relax_rate)) ** 2)
        # FF uses the per-millisecond setpoint change of the logged trace and
        # is held constant across substeps (avoids a 1/substep spike).
        f_terms = []
        for a in range(3):
            dsp = sp_current[a] - state["sp_prev"][a]
            f_raw = pid_ff[a] * ff_gain * (dsp / (dt * 1000.0))
            if ff_alpha < 1.0:
                state["ff_f"][a] += ff_alpha * (f_raw - state["ff_f"][a])
                f_raw = state["ff_f"][a]
            f_terms.append(f_raw)
        terms = [[0.0, 0.0, 0.0, 0.0] for _ in range(3)]
        u_vec = [0.0, 0.0, 0.0]
        motor_norm = [thr_n] * 4
        for _k in range(sub):
            # Windup range from the previous tick's un-clipped mixer demand
            mix_raw = [
                (u_vec[0] * sum_lim[0] / 1000.0) * ROLL_MIX[k]
                + (u_vec[1] * sum_lim[1] / 1000.0) * PITCH_MIX[k]
                + (u_vec[2] * sum_lim[2] / 1000.0) * YAW_MIX[k]
                for k in range(4)
            ]
            state["mix_range"] = max(mix_raw) - min(mix_raw) if mix_raw else 0.0
            for a in range(3):
                sp = sp_current[a]
                noise = (rngs[a].random() * 2.0 - 1.0) * noise_amp * math.sqrt(3.0)
                meas = state["gyro"][a] + noise
                state["gyro_f"][a] += gyro_g * (meas - state["gyro_f"][a])
                state["gyro_f2"][a] += gyro_lpf2_g * (state["gyro_f"][a] - state["gyro_f2"][a])
                g = state["gyro_f2"][a]
                err = sp - g
                p_term = pid_p[a] * p_scale * err
                if a < 2 and ag_p_gain > 0.0:
                    attenuator = max(abs(sp) / 50.0, 1.0)
                    p_term *= 1.0 + (ag_throttle_d / attenuator) * ag_p_gain
                ki_scale = i_scale * (2.5 if a == 2 else 1.0)
                acc = 0.0 if a == 2 else state["iterm_acc"]
                i_raw = (pid_i[a] * ki_scale + acc) * dyn_ci * relax_factors[a] * err * dt_s
                state["i_term"][a] = max(-iterm_limit, min(iterm_limit, state["i_term"][a] + i_raw))
                i_term = state["i_term"][a]
                dgyro_per_s = (g - state["gyro_prev_f"][a]) / dt_s
                d_raw = -pid_d[a] * d_gain * dgyro_per_s
                state["d_f"][a] += dterm_g * (d_raw - state["d_f"][a])
                state["d_f2"][a] += dterm_lpf2_g * (state["d_f"][a] - state["d_f2"][a])
                if d_min_pct[a] < 1.0:
                    # D_MIN: reduced D near zero derivative, full D during
                    # fast transients (first-order analog of BF d_min_gain)
                    d_act = min(1.0, abs(state["d_f2"][a]) / 25.0)
                    d_factor = d_min_pct[a] + (1.0 - d_min_pct[a]) * d_act
                else:
                    d_factor = 1.0
                d_term = state["d_f2"][a] * tpa_factor * d_factor
                f_term = f_terms[a]
                total = p_term + i_term + d_term + f_term
                total = max(-sum_lim[a], min(sum_lim[a], total))
                u_vec[a] = total / max(1.0, sum_lim[a])
                terms[a] = [p_term, i_term, d_term, f_term]
                state["gyro_prev_f"][a] = g
            # BF 4.5.1 mixer (fc_parity.c): scaled PID sums, airmode-off scaling,
            # range normalization, throttle shift and motor clamp.  Axis authority
            # is the projection of the actual motor commands onto the mixer basis
            # (correctly keeps control authority at 0/100% throttle via shifting).
            scaled = [u_vec[0] * sum_lim[0] / 1000.0,
                      u_vec[1] * sum_lim[1] / 1000.0,
                      u_vec[2] * sum_lim[2] / 1000.0]
            mix = [scaled[0] * ROLL_MIX[k] + scaled[1] * PITCH_MIX[k]
                   + scaled[2] * YAW_MIX[k] for k in range(4)]
            mn = min(mix)
            mx = max(mix)
            rng_m = mx - mn
            factor = 1.0
            if thr_n < 0.5:
                factor = 0.5 + thr_n
            if rng_m > 1.0:
                factor /= rng_m
            mix_s = [v * factor for v in mix]
            nmin = mn * factor
            nmax = mx * factor
            thr_eff = max(-nmin, min(1.0 - nmax, thr_n))
            motor_norm = [max(0.0, min(1.0, thr_eff + mix_s[k])) for k in range(4)]
            # projection of actual motor outputs back to axis commands
            proj = [sum(motor_norm[k] * ROLL_MIX[k] for k in range(4)) * 0.25,
                    sum(motor_norm[k] * PITCH_MIX[k] for k in range(4)) * 0.25,
                    sum(motor_norm[k] * YAW_MIX[k] for k in range(4)) * 0.25]
            for a in range(3):
                u_eff = proj[a] * 1000.0 / max(1.0, sum_lim[a])
                state["u_act"][a] += (u_eff - state["u_act"][a]) * min(1.0, dt_s / tau)
                alpha_dps_s2 = state["u_act"][a] * alpha_max[a] * 180.0 / math.pi
                state["gyro"][a] += (alpha_dps_s2 - damping * state["gyro"][a]) * dt_s
        for a in range(3):
            state["sp_prev"][a] = sp_current[a]
            state["gyro_prev_outer"][a] = state["gyro_f2"][a]
            out_sp[a].append(sp_current[a])
            out_pp[a].append(round(terms[a][0], 4))
            out_pi[a].append(round(terms[a][1], 4))
            out_pd[a].append(round(terms[a][2], 4))
            out_pf[a].append(round(terms[a][3], 4))
        motor_cmds = [max(motor_idle, min(motor_idle + motor_range,
                                           motor_idle + motor_range * v)) for v in motor_norm]
        out_gyro.append([round(state["gyro_f2"][a], 5) for a in range(3)])
        out_rc.append(list(scenario["rc"][i]))
        out_motors.append(motor_cmds)
        amp = abs(u_vec[0]) + abs(u_vec[1]) + abs(u_vec[2])
        mean_motor = sum(motor_norm) * 0.25
        ibat = max(0.0, i_full * (mean_motor ** 2) * (1.0 + 0.2 * amp))
        if clamp_current:
            ibat = min(ibat, i_limit_burst)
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


def evaluate_profile_multi(profile: dict, descriptor: dict, plant: dict,
                           scenarios, cfg: dict) -> dict:
    """Evaluate a profile across one or more deterministic scenario windows.

    Metrics are combined over all simulated windows (weighted by clean rows)
    exactly like multi-session log aggregation, so J and hard constraints are
    aggregated across windows.  Accepts a single scenario dict for backwards
    compatibility.
    """
    if isinstance(scenarios, dict):
        scenarios = [scenarios]
    scenarios = [s for s in (scenarios or []) if s]
    raw_metrics = []
    window_info = []
    for scen in scenarios:
        trace = simulate_trace(profile, descriptor, plant, scen, cfg)
        if not trace["t"]:
            continue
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
        if m.get("available"):
            raw_metrics.append(m)
        window_info.append({
            "window_start_s": scen.get("window_start_s"),
            "window_end_s": scen.get("window_end_s"),
            "available": bool(m.get("available")),
        })
    if not raw_metrics:
        return {"available": False, "metrics": None, "summary": metric_summary({}),
                "evaluation_source": "offline_model:" + EVALUATOR_VERSION,
                "windows": window_info}
    comb = combine_metrics(raw_metrics, cfg)
    return {
        "available": bool(comb.get("available")),
        "metrics": comb,
        "summary": metric_summary(comb),
        "evaluation_source": "offline_model:" + EVALUATOR_VERSION,
        "windows": window_info,
    }


EVALUATORS = {
    "builtin": evaluate_profile,
    "builtin_multi": evaluate_profile_multi,
}
