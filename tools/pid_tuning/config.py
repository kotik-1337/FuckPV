# SPDX-License-Identifier: MIT
"""Versioned algorithm configuration for the universal PID tuning pipeline.

Every constant here is an algorithm/detector/model parameter that is identical
for all drones (independent of the descriptor ``class`` label).  Drone-specific
numbers come only from the descriptor, the profile and the drone's own logs.
Thresholds that used to be class tables in research v1 are intentionally absent.
Content is deterministic (no runtime, no randomness, no file/env access).
"""
from __future__ import annotations

import copy

from . import DETECTOR_VERSION, EVALUATOR_VERSION, PLANT_MODEL_VERSION

# Generic Betaflight 4.5.1 PG defaults used only when profile.json is absent.
# These are BF defaults, not class tables; profile_source records their origin.
BF_451_DEFAULT_PROFILE = {
    "profile_version": "bf_4.5.1_defaults",
    "pid_p": [45.0, 45.0, 45.0],
    "pid_i": [80.0, 80.0, 80.0],
    "pid_d": [40.0, 40.0, 0.0],
    "pid_ff": [120.0, 120.0, 120.0],
    "d_min": [30.0, 30.0, 0.0],
    "ff_smooth_pct": 25.0,
    "ff_jitter_pct": 7.0,
    "ff_boost_pct": 15.0,
    "ff_max_rate_limit": 90.0,
    "tpa_rate_pct": 65.0,
    "tpa_breakpoint_us": 1350.0,
    "tpa_low_rate_pct": 20.0,
    "tpa_low_breakpoint_us": 1050.0,
    "tpa_mode": "D",
    "iterm_relax": "RP",
    "iterm_relax_type": "SETPOINT",
    "iterm_relax_cutoff_hz": 15.0,
    "anti_gravity_gain": 80.0,
    "anti_gravity_cutoff_hz": 5.0,
    "anti_gravity_p_gain": 100.0,
    "gyro_lpf1_min_hz": 250.0,
    "gyro_lpf1_max_hz": 500.0,
    "gyro_lpf1_dyn_expo": 5.0,
    "gyro_lpf2_static_hz": 500.0,
    "dterm_lpf1_min_hz": 75.0,
    "dterm_lpf1_max_hz": 150.0,
    "dterm_lpf1_dyn_expo": 5.0,
    "dterm_lpf2_static_hz": 150.0,
    "yaw_lpf_hz": 100.0,
    "d_min_gain": 37.0,
    "d_min_advance": 20.0,
    "iterm_limit": 400.0,
    "iterm_windup_pct": 85.0,
    "pid_sum_limit": 500.0,
    "pid_sum_limit_yaw": 400.0,
    "rate_limit_dps": 1998.0,
    "motor_idle": 0.070,
    "motor_range": 0.930,
}

# Search families.  Order is only a deterministic tie-break fallback; the
# actual order comes from measured deficits (see pipeline.order_families).
FAMILY_ORDER = [
    "filters",
    "P_D",
    "FF",
    "D_MIN_TPA",
    "I_relax",
    "AG_yaw",
    "limits",
]

# Parameters touched by coordinate descent.  Bounds are relative fractions of
# the drone's own baseline (and an absolute floor for zero baselines); they are
# algorithm parameters, identical for every drone.  BF CLI ranges are
# conservative documented 4.5.1 slider ranges (settings.c) checked as hard
# clamps on top of the relative bounds.
SEARCH_PARAMS = [
    {"name": "pid_p[0]", "family": "P_D", "rel_step": 0.05, "rel_bound": 0.15,
     "abs_step": 1.0, "abs_bound": 5.0, "bf_min": 0.0, "bf_max": 200.0},
    {"name": "pid_p[1]", "family": "P_D", "rel_step": 0.05, "rel_bound": 0.15,
     "abs_step": 1.0, "abs_bound": 5.0, "bf_min": 0.0, "bf_max": 200.0},
    {"name": "pid_p[2]", "family": "P_D", "rel_step": 0.05, "rel_bound": 0.15,
     "abs_step": 1.0, "abs_bound": 5.0, "bf_min": 0.0, "bf_max": 200.0},
    {"name": "pid_d[0]", "family": "P_D", "rel_step": 0.05, "rel_bound": 0.15,
     "abs_step": 1.0, "abs_bound": 5.0, "bf_min": 0.0, "bf_max": 200.0},
    {"name": "pid_d[1]", "family": "P_D", "rel_step": 0.05, "rel_bound": 0.15,
     "abs_step": 1.0, "abs_bound": 5.0, "bf_min": 0.0, "bf_max": 200.0},
    {"name": "pid_d[2]", "family": "P_D", "rel_step": 0.05, "rel_bound": 0.15,
     "abs_step": 1.0, "abs_bound": 5.0, "bf_min": 0.0, "bf_max": 200.0},
    {"name": "pid_ff[0]", "family": "FF", "rel_step": 0.05, "rel_bound": 0.15,
     "abs_step": 2.0, "abs_bound": 10.0, "bf_min": 0.0, "bf_max": 255.0},
    {"name": "pid_ff[1]", "family": "FF", "rel_step": 0.05, "rel_bound": 0.15,
     "abs_step": 2.0, "abs_bound": 10.0, "bf_min": 0.0, "bf_max": 255.0},
    {"name": "pid_ff[2]", "family": "FF", "rel_step": 0.05, "rel_bound": 0.15,
     "abs_step": 2.0, "abs_bound": 10.0, "bf_min": 0.0, "bf_max": 255.0},
    {"name": "d_min[0]", "family": "D_MIN_TPA", "rel_step": 0.05, "rel_bound": 0.15,
     "abs_step": 1.0, "abs_bound": 5.0, "bf_min": 0.0, "bf_max": 100.0},
    {"name": "d_min[1]", "family": "D_MIN_TPA", "rel_step": 0.05, "rel_bound": 0.15,
     "abs_step": 1.0, "abs_bound": 5.0, "bf_min": 0.0, "bf_max": 100.0},
    {"name": "tpa_rate_pct", "family": "D_MIN_TPA", "rel_step": 0.0, "rel_bound": 0.0,
     "abs_step": 1.0, "abs_bound": 4.0, "bf_min": 0.0, "bf_max": 100.0},
    {"name": "pid_i[0]", "family": "I_relax", "rel_step": 0.05, "rel_bound": 0.10,
     "abs_step": 1.0, "abs_bound": 5.0, "bf_min": 0.0, "bf_max": 200.0},
    {"name": "pid_i[1]", "family": "I_relax", "rel_step": 0.05, "rel_bound": 0.10,
     "abs_step": 1.0, "abs_bound": 5.0, "bf_min": 0.0, "bf_max": 200.0},
    {"name": "pid_i[2]", "family": "I_relax", "rel_step": 0.05, "rel_bound": 0.10,
     "abs_step": 1.0, "abs_bound": 5.0, "bf_min": 0.0, "bf_max": 200.0},
    {"name": "anti_gravity_gain", "family": "AG_yaw", "rel_step": 0.05, "rel_bound": 0.15,
     "abs_step": 2.0, "abs_bound": 10.0, "bf_min": 0.0, "bf_max": 250.0},
    {"name": "gyro_lpf1_max_hz", "family": "filters", "rel_step": 0.10, "rel_bound": 0.20,
     "abs_step": 10.0, "abs_bound": 40.0, "bf_min": 50.0, "bf_max": 1000.0},
    {"name": "dterm_lpf1_max_hz", "family": "filters", "rel_step": 0.10, "rel_bound": 0.20,
     "abs_step": 5.0, "abs_bound": 20.0, "bf_min": 30.0, "bf_max": 500.0},
]

# Parameter name -> BF CLI absolute clamps for keys not listed above.
PROFILE_PARAM_SPEC = {p["name"]: p for p in SEARCH_PARAMS}

# Families which may only run when the corresponding deficit triggers (filters
# are not touched without a confirmed spectral deficit; see report §5.5).
FAMILY_TRIGGER = {
    "filters": ("d_osc", 0.10),
}

DEFAULT_CONFIG = {
    "seed": 20261231,
    "detector": {
        "gyro_abs_max_dps": 800.0,
        "gyro_abs_max_frac_of_max_rate": 0.8,
        "min_segment_ms": 500.0,
        "edge_trim_ms": 100.0,
        "crash_pre_ms": 50.0,
        "crash_post_ms": 150.0,
        "overflow_status_bit": 0x80,
        "overflow_rate_max": 0.005,
        "sign_corr_min_abs": 0.15,
        "step_plateau_ms": 60.0,
        "step_min_dps": 40.0,
        "step_plateau_rel_tol": 0.10,
        "step_plateau_abs_tol_dps": 15.0,
        "step_settle_tol": 0.15,
        "step_settle_fine_tol": 0.05,
        "release_deflection_us": 150.0,
        "release_pre_ms": 300.0,
        "release_post_ms": 350.0,
        "throttle_min_us": 1000.0,
        "throttle_max_us": 2000.0,
        "throttle_high_frac": 0.90,
        "throttle_bands": [[0.0, 0.25], [0.25, 0.60], [0.60, 1.0001]],
        "motor_top_thr": 0.98,
        "motor_bottom_thr": 0.02,
        "iterm_near_frac": 0.975,
        "pid_sum_near_frac": 1.0,
        "pid_sum_settle_dps": 50.0,
        "psd_window_s": 1.0,
        "psd_overlap": 0.5,
        "psd_peak_ratio": 10.0,
        "psd_peak_min_hz": 15.0,
        "psd_peak_prominence_ratio": 3.0,
        "noise_floor_nyq_lo": 0.04,
        "noise_floor_nyq_hi": 1.0,
        "psd_bands_nyq": [[0.002, 0.02], [0.02, 0.04], [0.04, 0.08],
                          [0.08, 0.16], [0.16, 0.30], [0.30, 0.60],
                          [0.60, 1.0001]],
        "bootstrap_samples": 1000,
        "ci_level": 0.95,
        "min_events": 5,
        "anomaly_d_baseline_ratio": 4.0,
        "anomaly_d_pid_sum_frac": 0.8,
        "anomaly_gyro_max_frac": 0.8,
        "anomaly_throttle_low_frac": 0.10,
        "version": DETECTOR_VERSION,
    },
    "constraints": {
        "overflow_new_max": 0,
        "overflow_rate_growth_max": 0.001,
        "iterm_near_limit_max_frac": 0.005,
        "pid_sum_near_limit_max_frac": 0.001,
        "current_peak_factor": 1.02,
        "sag_factor": 1.10,
        "top_sat_growth_max": 0.0,
        "bottom_sat_growth_max": 0.01,
        "tracking_corr_drop_max": 0.01,
        "hf_rms_growth_db": 3.0,
        "noise_rms_growth_db": 0.5,
        "rebound_growth_max": 0.05,
        "step_os_growth_max": 0.05,
        "settle_growth_max": 0.05,
        "low_sample_min_events": 5,
        "min_sessions": 3,
        "soc_low_flag": 0.15,
        "conflict_current_factor": 1.30,
        "conflict_sag_factor": 1.30,
        "conflict_thrust_factor": 1.50,
        "descriptor_tol_relative": 0.20,
    },
    "weights": {
        "step_os": 1.0,
        "rebound": 1.0,
        "settle": 0.5,
        "tracking": 0.5,
        "noise": 0.7,
        "sat": 1.5,
        "iterm": 1.0,
        "pidsum": 0.7,
        "current": 1.2,
        "sag": 0.5,
        "lambda": 0.1,
    },
    "x_min": {
        "step_os_pct": 0.5,
        "rebound_ratio_pct": 0.5,
        "settle_ms": 1.0,
        "tracking_rms_dps": 0.5,
        "noise_hf_rms_dps": 0.2,
        "top_sat_high_frac": 0.005,
        "iterm_near_frac": 0.0005,
        "pidsum_near_frac": 0.0001,
        "current_peak_ratio": 0.05,
        "sag_v": 0.05,
    },
    "pass": {
        "delta_improve": 0.02,
        "holdout_j_factor": 1.0,
    },
    "search": {
        "max_evals": 40,
        "step_scale_conservative": 0.5,
        "max_step_scale": 1.0,
        "coarse_at_bound": True,
        "enabled_families": list(FAMILY_ORDER),
        "allow_limit_changes": False,
    },
    "evaluator": {
        "version": EVALUATOR_VERSION,
        "scenario_max_s": 6.0,
        "actuator_tau_s": 0.020,
        "rate_damping_s": 0.90,
        "plant_alpha_scale": 0.55,
        "motor_lag_s": 0.0,
        "noise_dps": 0.07,
        "current_i_full_a": 0.0,
        "iterm_relax_rate_dps": 150.0,
        "ff_smooth_tau_s": 0.004,
        "scenario_windows": 3,
        "noise_seed": 20261231,
        # BF 4.5.1 term scales (not class constants) + versioned model gains
        # for the offline rate-loop surrogate (see docs/handoff/pid_tuning.md).
        "pterm_scale": 0.032029,
        "iterm_scale": 0.244381,
        "dterm_gain": 0.00040,
        "feedforward_gain": 0.049,
        "use_dyn_lpf": True,
        "use_lpf2": True,
        "gyro_lpf2_hz": 500.0,
        "dterm_lpf2_hz": 150.0,
        "sim_dt_max_hz": 2000.0,
        "use_tick_rate_substeps": True,
        "max_substeps": 8,
        "current_limit_clamp": True,
        "windup_frac": 0.85,
    },
}


def default_config(overrides: dict | None = None) -> dict:
    """Return a deep copy of DEFAULT_CONFIG with recursive overrides applied."""
    cfg = copy.deepcopy(DEFAULT_CONFIG)
    if overrides:
        _deep_merge(cfg, overrides)
    return cfg


def _deep_merge(base: dict, extra: dict) -> None:
    for k, v in extra.items():
        if isinstance(v, dict) and isinstance(base.get(k), dict):
            _deep_merge(base[k], v)
        else:
            base[k] = copy.deepcopy(v)


def default_profile() -> dict:
    return copy.deepcopy(BF_451_DEFAULT_PROFILE)
