# SPDX-License-Identifier: MIT
"""SITL evaluator for candidate drone_control v1 profiles (T-008).

Deterministic, stdlib-only stage of the universal PID tuning pipeline.  It
converts a flat offline profile to the ``drone_control`` v1 format, runs the
real multiplayer/BF SITL autotest scenarios on an isolated copy/data-dir,
parses the produced BBL/CSV logs via ``logio``/``metrics`` and compares the
candidate against the baseline on identical scenarios using the same J and
H1-H12 hard constraints as the offline pipeline.  No thresholds are changed
and no descriptor class/name branching is used.

The 406 MB build copy and raw SITL logs stay outside git; callers pass
``build_dir``/``work_dir``.  A ``runner`` hook allows unit tests without GUI.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
import os
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

SITL_EVAL_VERSION = "pid_sitl_eval_v1.0"
CONTROL_SCHEMA = "urn:fuckpv:schema:drone_control:v1"

# flat offline profile key -> drone_control v1 path
_PID_MAP = {
    "pid_p": "p", "pid_i": "i", "pid_d": "d", "pid_ff": "f", "d_min": "d_min",
}
_PA_SCALARS = {
    "d_min_gain": "d_min_gain",
    "d_min_advance": "d_min_advance",
    "iterm_relax_cutoff_hz": "iterm_relax_cutoff_hz",
    "tpa_rate_pct": "tpa_rate_pct",
    "tpa_breakpoint_us": "tpa_breakpoint_us",
    "tpa_low_rate_pct": "tpa_low_rate_pct",
    "tpa_low_breakpoint_us": "tpa_low_breakpoint_us",
    "anti_gravity_gain": "anti_gravity_gain",
    "anti_gravity_cutoff_hz": "anti_gravity_cutoff_hz",
    "anti_gravity_p_gain": "anti_gravity_p_gain",
    "feedforward_smooth_pct": "feedforward_smooth_pct",
    "feedforward_jitter": "feedforward_jitter",
    "feedforward_boost": "feedforward_boost",
    "feedforward_max_rate_pct": "feedforward_max_rate_pct",
    "pid_sum_limit": "pid_sum_limit",
    "pid_sum_limit_yaw": "pid_sum_limit_yaw",
    "iterm_limit": "iterm_limit",
    "iterm_windup_pct": "iterm_windup_pct",
    "yaw_lpf_hz": "yaw_lpf_hz",
}
_PA_FLAT = {
    "ff_smooth_pct": "feedforward_smooth_pct",
    "ff_jitter_pct": "feedforward_jitter",
    "ff_boost_pct": "feedforward_boost",
    "ff_max_rate_limit": "feedforward_max_rate_pct",
}
_FILTER_MAP = {
    "gyro_lpf1_min_hz": "gyro_lpf_min_hz",
    "gyro_lpf1_max_hz": "gyro_lpf_max_hz",
    "gyro_lpf1_dyn_expo": "gyro_lpf_expo",
    "gyro_lpf2_static_hz": "gyro_lpf2_hz",
    "dterm_lpf1_min_hz": "dterm_lpf_min_hz",
    "dterm_lpf1_max_hz": "dterm_lpf_max_hz",
    "dterm_lpf1_dyn_expo": "dterm_lpf_expo",
    "dterm_lpf2_static_hz": "dterm_lpf2_hz",
}
_STR_PA = {
    "iterm_relax": "iterm_relax", "iterm_relax_type": "iterm_relax_type",
    "tpa_mode": "tpa_mode",
}


def _iround(v) -> int:
    return int(round(float(v)))


def validate_control(profile: dict) -> None:
    """Raise ValueError when a drone_control v1 profile is invalid."""
    if not isinstance(profile, dict):
        raise ValueError("profile must be a dict")
    if str(profile.get("format_version")) != "1":
        raise ValueError("format_version must be 1")
    pid = profile.get("pid")
    if not isinstance(pid, dict):
        raise ValueError("missing pid")
    for key in ("p", "i", "d", "f", "d_min"):
        arr = pid.get(key)
        if not isinstance(arr, list) or len(arr) != 3:
            raise ValueError(f"pid.{key} must be a 3-element array")
        for x in arr:
            if isinstance(x, bool) or not isinstance(x, int):
                raise ValueError(f"pid.{key} must be integers")
    for i in range(3):
        if pid["d_min"][i] < 0 or pid["d_min"][i] > pid["d"][i]:
            raise ValueError("d_min must be <= pid D (BF resets d_min>D to 0)")
    flt = profile.get("filters")
    if not isinstance(flt, dict):
        raise ValueError("missing filters")
    adv = profile.get("pid_advanced")
    if not isinstance(adv, dict):
        raise ValueError("missing pid_advanced")
    motor = profile.get("motor")
    if not isinstance(motor, dict):
        raise ValueError("missing motor")


def profile_to_control(profile: dict, drone_id: str, base_control: dict) -> dict:
    """Convert flat offline profile (or control profile) to drone_control v1.

    Integers are rounded; ``d_min[i]`` is clamped to ``pid_d[i]`` after
    rounding so BF/application validation never rejects the candidate.
    """
    out = copy.deepcopy(base_control)
    out["$schema"] = CONTROL_SCHEMA
    out["format_version"] = 1
    out["drone_id"] = str(profile.get("drone_id") or drone_id)
    if profile.get("name"):
        out["name"] = profile["name"]
    elif not out.get("name"):
        out["name"] = drone_id
    out["source"] = str(profile.get("source") or "sitl_eval")
    out["profile_version"] = 1
    pid = out.setdefault("pid", {})
    if isinstance(profile.get("pid"), dict):
        for key in ("p", "i", "d", "f", "d_min"):
            if key in profile["pid"]:
                pid[key] = list(profile["pid"][key])
    for src, dst in _PID_MAP.items():
        if src in profile:
            pid[dst] = list(profile[src])
    for key in ("p", "i", "d", "f", "d_min"):
        arr = list(pid.get(key, []))
        if len(arr) != 3:
            raise ValueError(f"pid.{key} must have 3 values")
        pid[key] = [_iround(x) for x in arr]
    # guarantee BF/application validation: d_min <= D after rounding
    pid["d_min"] = [max(0, min(pid["d_min"][i], pid["d"][i])) for i in range(3)]

    adv = out.setdefault("pid_advanced", {})
    if isinstance(profile.get("pid_advanced"), dict):
        for k, v in profile["pid_advanced"].items():
            adv[k] = v
    # normalize integer scalar fields in pid_advanced (flat input overrides)
    for src, dst in _PA_SCALARS.items():
        if src in profile:
            adv[dst] = _iround(profile[src])
        elif dst in adv and not isinstance(adv[dst], bool):
            try:
                adv[dst] = _iround(adv[dst])
            except (TypeError, ValueError):
                pass
    for src, dst in _PA_FLAT.items():
        if src in profile:
            adv[dst] = _iround(profile[src])
    for src, dst in _STR_PA.items():
        if src in profile:
            adv[dst] = str(profile[src])
    if "anti_gravity_gain" in profile:
        adv["anti_gravity"] = bool(float(profile["anti_gravity_gain"] or 0) > 0)
    elif "anti_gravity" in profile:
        adv["anti_gravity"] = bool(profile["anti_gravity"])

    flt = out.setdefault("filters", {})
    flt["dyn_lpf"] = bool(profile.get("dyn_lpf", flt.get("dyn_lpf", True)))
    if isinstance(profile.get("filters"), dict):
        for k in ("gyro_lpf_min_hz", "gyro_lpf_max_hz", "gyro_lpf_expo",
                  "gyro_lpf2_hz", "dterm_lpf_min_hz", "dterm_lpf_max_hz",
                  "dterm_lpf_expo", "dterm_lpf2_hz"):
            if k in profile["filters"]:
                flt[k] = _iround(profile["filters"][k])
    for src, dst in _FILTER_MAP.items():
        if src in profile:
            flt[dst] = _iround(profile[src])
    if "use_d_min" in profile:
        flt["use_d_min"] = bool(profile["use_d_min"])
    else:
        flt["use_d_min"] = any(x > 0 for x in pid["d_min"])

    motor = out.setdefault("motor", {})
    if isinstance(profile.get("motor"), dict):
        for k in ("minthrottle_us", "maxthrottle_us", "mincommand_us"):
            if k in profile["motor"]:
                motor[k] = _iround(profile["motor"][k])
    if "motor_idle" in profile or "motor_range" in profile:
        idle = float(profile.get("motor_idle", base_control.get("motor", {}).get("minthrottle_us", 1070) / 1000.0 - 1.0))
        rng = float(profile.get("motor_range", 0.93))
        motor["minthrottle_us"] = _iround(1000.0 + 1000.0 * idle)
        motor["maxthrottle_us"] = _iround(1000.0 + 1000.0 * (idle + rng))
        motor["mincommand_us"] = 1000
    validate_control(out)
    return out


def expected_bbl_profile(control: dict) -> dict:
    """Expected values in the BBL header derived from a control profile."""
    pid = control["pid"]
    adv = control["pid_advanced"]
    flt = control["filters"]
    out = {
        "pid_p": [float(x) for x in pid["p"]],
        "pid_i": [float(x) for x in pid["i"]],
        "pid_d": [float(x) for x in pid["d"]],
        "pid_ff": [float(x) for x in pid["f"]],
        "d_min": [float(x) for x in pid["d_min"]],
    }
    pairs = (
        ("tpa_rate_pct", "tpa_rate_pct"), ("tpa_breakpoint_us", "tpa_breakpoint_us"),
        ("anti_gravity_gain", "anti_gravity_gain"),
        ("anti_gravity_p_gain", "anti_gravity_p_gain"),
        ("anti_gravity_cutoff_hz", "anti_gravity_cutoff_hz"),
        ("ff_smooth_pct", "feedforward_smooth_pct"),
        ("ff_jitter_pct", "feedforward_jitter"),
        ("ff_boost_pct", "feedforward_boost"),
        ("ff_max_rate_limit", "feedforward_max_rate_pct"),
        ("yaw_lpf_hz", "yaw_lpf_hz"),
        ("iterm_relax_cutoff_hz", "iterm_relax_cutoff_hz"),
        ("pid_sum_limit", "pid_sum_limit"),
        ("pid_sum_limit_yaw", "pid_sum_limit_yaw"),
        ("iterm_windup_pct", "iterm_windup_pct"),
    )
    for bbl_key, adv_key in pairs:
        if adv_key in adv:
            out[bbl_key] = float(adv[adv_key])
    for bbl_key, ctl_key in (
        ("gyro_lpf1_min_hz", "gyro_lpf_min_hz"),
        ("gyro_lpf1_max_hz", "gyro_lpf_max_hz"),
        ("gyro_lpf2_static_hz", "gyro_lpf2_hz"),
        ("dterm_lpf1_min_hz", "dterm_lpf_min_hz"),
        ("dterm_lpf1_max_hz", "dterm_lpf_max_hz"),
        ("dterm_lpf2_static_hz", "dterm_lpf2_hz"),
    ):
        if ctl_key in flt:
            out[bbl_key] = float(flt[ctl_key])
    return out


def bbl_profile_matches(session: dict, control: dict) -> tuple[bool, list[str]]:
    """Verify the applied profile recorded in the BBL header matches control."""
    bbl = session.get("bbl_profile")
    if not isinstance(bbl, dict):
        return False, ["missing_bbl_profile"]
    exp = expected_bbl_profile(control)
    mismatches = []
    for k, want in exp.items():
        got = bbl.get(k)
        if got is None:
            continue  # field not logged in a particular BBL header version
        if isinstance(want, list):
            if not isinstance(got, list) or len(got) != len(want):
                mismatches.append(f"{k}:{got}!={want}")
                continue
            for i, (g, w) in enumerate(zip(got, want)):
                if abs(float(g) - float(w)) > 1e-6:
                    mismatches.append(f"{k}[{i}]:{g}!={w}")
        else:
            if abs(float(got) - float(want)) > 1e-6:
                mismatches.append(f"{k}:{got}!={want}")
    return (len(mismatches) == 0), mismatches


def _junction(link: Path, target: Path) -> None:
    link.parent.mkdir(parents=True, exist_ok=True)
    if link.exists():
        return
    if os.name == "nt":
        r = subprocess.run(["cmd", "/c", "mklink", "/J", str(link), str(target)],
                           capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError(f"mklink failed: {r.stderr or r.stdout}")
    else:
        os.symlink(str(target), str(link), target_is_directory=True)


def prepare_data_dir(build_dir: Path, control: dict, drone_id: str,
                     data_work_dir: Path) -> Path:
    """Create a clean isolated data-dir: junctions to build resources, fresh
    control/ (only the requested profile), no EEPROM and no migration marker."""
    build_dir = Path(build_dir)
    data_work_dir = Path(data_work_dir)
    data_work_dir.mkdir(parents=True, exist_ok=True)
    dd = Path(tempfile.mkdtemp(prefix="data_", dir=str(data_work_dir)))
    for sub in ("assets", "levels", "presets"):
        src = build_dir / sub
        if src.exists():
            _junction(dd / sub, src)
    ctl_dir = dd / "control"
    ctl_dir.mkdir(parents=True, exist_ok=True)
    # user path is data_dir/control/<drone_id>.json (drone_id already includes
    # the "drone_" prefix; shipped path is presets/control/drone_<short>.json)
    (ctl_dir / f"{drone_id}.json").write_text(
        json.dumps(control, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return dd


def _metric_profile(control: dict) -> dict:
    adv = control.get("pid_advanced", {})
    return {
        "pid_sum_limit": float(adv.get("pid_sum_limit", 500.0)),
        "pid_sum_limit_yaw": float(adv.get("pid_sum_limit_yaw", 450.0)),
        "iterm_limit": float(adv.get("iterm_limit", 400.0)),
        "iterm_windup_pct": float(adv.get("iterm_windup_pct", 85.0)),
        "yaw_lpf_hz": float(adv.get("yaw_lpf_hz", 160.0)),
    }


def summarize_log_root(log_root: Path, control: dict, descriptor: dict, cfg: dict):
    """Parse SITL logs for one run, validate BBL headers and return summary."""
    from . import logio, metrics as met
    sessions = logio.load_sessions_dir(Path(log_root))
    if not sessions:
        return {"available": False, "reason": "no_sessions", "bbl_matched": False,
                "mismatches": [], "summary": met.metric_summary({})}
    mismatches_all = []
    raw = []
    profiles = []
    for s in sessions:
        ok, mm = bbl_profile_matches(s, control)
        if not ok:
            mismatches_all.extend(mm)
        profiles.append(s.get("bbl_profile"))
        raw.append(met.analyze_session(s, descriptor, _metric_profile(control), cfg))
    comb = met.combine_metrics(raw, cfg)
    return {
        "available": bool(comb.get("available")),
        "session_ids": [s["id"] for s in sessions],
        "bbl_matched": len(mismatches_all) == 0,
        "mismatches": mismatches_all,
        "bbl_profile": profiles[0] if profiles else None,
        "summary": met.metric_summary(comb),
    }


def run_sitl_scenario(control: dict, drone_id: str, scenario: str, frames: int,
                      throttle_us: int, build_dir: Path, log_root: Path,
                      data_work_dir: Path, descriptor: dict, cfg: dict,
                      timeout: int = 120) -> dict:
    """Run one real SITL autotest flight on a clean data-dir and parse it."""
    build_dir = Path(build_dir)
    log_root = Path(log_root)
    if log_root.exists():
        shutil.rmtree(log_root, ignore_errors=True)
    log_root.mkdir(parents=True, exist_ok=True)
    dd = prepare_data_dir(build_dir, control, drone_id, Path(data_work_dir))
    exe = build_dir / "mt_app.exe"
    preset = build_dir / "presets" / f"{drone_id}.json"
    level = build_dir / "levels" / "bando" / "bando.mtlvl"
    cmd = [str(exe), "--start-flight", "--autotest", "--input", "synthetic",
           "--no-save", "--vsync", "0", "--width", "640", "--height", "360",
           "--scenario", scenario, "--frames", str(int(frames)),
           "--throttle-us", str(int(throttle_us)), "--preset", str(preset),
           "--level", str(level), f"--flight-log={log_root}",
           "--data-dir", str(dd)]
    t0 = time.time()
    try:
        r = subprocess.run(cmd, cwd=str(build_dir), capture_output=True, text=True,
                           encoding="utf-8", errors="replace", timeout=timeout)
        rc, out, err = r.returncode, r.stdout, r.stderr
    except subprocess.TimeoutExpired as e:
        rc = 124
        out = e.stdout or ""
        err = (e.stderr or "") + "\nTIMEOUT"
    dt = time.time() - t0
    (log_root / "run.stdout.log").write_text(out or "", encoding="utf-8")
    (log_root / "run.stderr.log").write_text(err or "", encoding="utf-8")
    applied = ""
    for tok in (out or "").split():
        if tok.startswith("bf_pid="):
            applied = tok
    res = summarize_log_root(log_root, control, descriptor, cfg)
    res.update({"rc": rc, "time_s": round(dt, 2), "applied_bf_pid": applied,
                "data_dir": str(dd), "log_root": str(log_root),
                "stdout_tail": (out or "")[-1200:], "stderr_tail": (err or "")[-600:]})
    return res


def default_scenarios() -> list[dict]:
    return [{"name": "autotest-axes", "frames": 1900},
            {"name": "autotest-acro", "frames": 3000}]


def evaluate_candidate(candidate_profile: dict, drone_id: str, baseline_control: dict,
                       scenarios: list[dict], cfg: dict, *, build_dir: Path,
                       work_dir: Path, descriptor: dict, throttle_us: int,
                       baseline_results: dict | None = None,
                       runner=run_sitl_scenario) -> dict:
    """Evaluate candidate vs baseline on identical SITL scenarios.

    ``runner`` is injectable for unit tests (no GUI required).  J terms and
    H1-H12 constraints use the existing pipeline functions without changing
    thresholds; ``acceptable`` uses baseline-infeasible tolerance semantics.
    """
    from . import config as cfgmod, plant as plantmod, pipeline
    cfg = cfg or cfgmod.default_config()
    base_ctrl = profile_to_control(baseline_control, drone_id, baseline_control)
    cand_ctrl = profile_to_control(candidate_profile, drone_id, baseline_control)
    plant = plantmod.derive_plant(descriptor, cfg=cfg)
    work_dir = Path(work_dir)
    work_dir.mkdir(parents=True, exist_ok=True)
    out = {"version": SITL_EVAL_VERSION, "drone_id": drone_id,
           "baseline_control": base_ctrl, "candidate_control": cand_ctrl,
           "scenarios": {}, "all_bbl_matched": True, "all_acceptable": True}
    baseline_results = baseline_results or {}
    for scen in scenarios:
        name = scen["name"]
        frames = int(scen.get("frames", 1900))
        thr = int(scen.get("throttle_us", throttle_us))
        base = baseline_results.get(name)
        if base is None:
            base = runner(base_ctrl, drone_id, name, frames, thr, build_dir,
                          work_dir / "logs" / f"{drone_id}_{name}_baseline",
                          work_dir / "data", descriptor, cfg)
        cand = runner(cand_ctrl, drone_id, name, frames, thr, build_dir,
                      work_dir / "logs" / f"{drone_id}_{name}_candidate",
                      work_dir / "data", descriptor, cfg)
        if not base.get("available") or not cand.get("available"):
            out["scenarios"][name] = {"baseline": base, "candidate": cand,
                                      "available": False}
            out["all_acceptable"] = False
            continue
        bs, cs = base["summary"], cand["summary"]
        jb = pipeline._j_terms(bs, bs, plant, cfg)
        jc = pipeline._j_terms(cs, bs, plant, cfg)
        base_fails = pipeline.check_constraints(bs, bs, plant, cfg)
        fails = pipeline.check_constraints(cs, bs, plant, cfg)
        acceptable = pipeline._fails_acceptable(fails, base_fails)
        bbl_ok = bool(base.get("bbl_matched") and cand.get("bbl_matched"))
        out["scenarios"][name] = {
            "available": True,
            "frames": frames, "throttle_us": thr,
            "baseline": {"summary": bs, "j": jb, "hard_fails": base_fails,
                         "bbl_matched": base.get("bbl_matched"),
                         "bbl_mismatches": base.get("mismatches", []),
                         "rc": base.get("rc"), "applied_bf_pid": base.get("applied_bf_pid")},
            "candidate": {"summary": cs, "j": jc, "hard_fails": fails,
                          "bbl_matched": cand.get("bbl_matched"),
                          "bbl_mismatches": cand.get("mismatches", []),
                          "rc": cand.get("rc"), "applied_bf_pid": cand.get("applied_bf_pid")},
            "j_improvement_pct": round((1.0 - jc["value"] / jb["value"]) * 100.0, 4)
            if jb["value"] else None,
            "acceptable": bool(acceptable),
            "bbl_matched": bbl_ok,
        }
        out["all_bbl_matched"] = out["all_bbl_matched"] and bbl_ok
        out["all_acceptable"] = out["all_acceptable"] and bool(acceptable)
    return out


# NaN/None safe marker for JSON serialization by callers
def json_safe(obj):
    if isinstance(obj, float) and not math.isfinite(obj):
        return None
    if isinstance(obj, dict):
        return {k: json_safe(v) for k, v in obj.items()}
    if isinstance(obj, (list, tuple)):
        return [json_safe(v) for v in obj]
    return obj
