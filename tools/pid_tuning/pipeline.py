# SPDX-License-Identifier: MIT
"""Universal offline PID tuning pipeline (T-223, algorithm v2 T-251).

Input: arbitrary drone_descriptor_v1 + BF 4.5.1 sessions (BBL/CSV/meta) + a
baseline BF profile (theta0).  No descriptor class/name branching: all limits,
metrics, deficits, weighting and search bounds derive from the descriptor, the
profile and the drone's own baseline.

Output: canonical deterministic JSON report (schema_version=pid_algorithm_v2)
and human-readable Markdown.  Verdict is one of PASS / inconclusive / blocked /
physically_limited with explicit reasons and criteria P0–P5 (P6 — T-224).
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
from pathlib import Path

from . import (ALGORITHM_VERSION, DESCRIPTOR_VERSION, DETECTOR_VERSION, EVALUATOR_VERSION,
               LOGIO_VERSION, PLANT_MODEL_VERSION)
from . import config as cfgmod
from . import descriptor as descm
from . import evaluator as evmod
from . import logio
from . import metrics as met
from . import plant as plantmod

SCHEMA_VERSION = "pid_algorithm_v2"


def _r(x, nd=6):
    if x is None:
        return None
    if isinstance(x, float):
        if math.isnan(x) or math.isinf(x):
            return None
        return round(x, nd)
    return x


def _round_obj(o, nd=6):
    if isinstance(o, float):
        if math.isnan(o) or math.isinf(o):
            return None
        return round(o, nd)
    if isinstance(o, dict):
        return {k: _round_obj(v, nd) for k, v in o.items()}
    if isinstance(o, list):
        return [_round_obj(v, nd) for v in o]
    return o


def canonical_json(obj) -> str:
    return json.dumps(_round_obj(obj), sort_keys=True, ensure_ascii=False, indent=2) + "\n"


def _get_param(profile: dict, name: str):
    if "[" in name:
        key, idx = name[:-1].split("[")
        return float(profile[key][int(idx)])
    return float(profile[name])


def _set_param(profile: dict, name: str, value: float) -> dict:
    p = copy.deepcopy(profile)
    if "[" in name:
        key, idx = name[:-1].split("[")
        p[key][int(idx)] = value
    else:
        p[name] = value
    return p


def _param_bounds(profile: dict, spec: dict, conservative: bool, cfg: dict) -> tuple[float, float, float]:
    base = _get_param(profile, spec["name"])
    if spec["rel_step"] > 0 and abs(base) > 1e-9:
        step = abs(base) * spec["rel_step"]
        bound = abs(base) * spec["rel_bound"]
    else:
        step = spec["abs_step"]
        bound = spec["abs_bound"]
    scale = cfg["search"]["step_scale_conservative"] if conservative else 1.0
    step *= scale
    lo = max(float(spec["bf_min"]), base - bound)
    hi = min(float(spec["bf_max"]), base + bound)
    return step, lo, hi


def _profile_diff(a: dict, b: dict) -> dict:
    out = {}
    keys = ["pid_p", "pid_i", "pid_d", "pid_ff", "d_min"]
    for k in keys:
        for i in range(3):
            va = float(a.get(k, [0, 0, 0])[i])
            vb = float(b.get(k, [0, 0, 0])[i])
            if abs(va - vb) > 1e-9:
                out[f"{k}[{i}]"] = {"baseline": _r(va), "candidate": _r(vb),
                                    "delta": _r(vb - va)}
    for k in ("tpa_rate_pct", "tpa_breakpoint_us", "anti_gravity_gain",
              "gyro_lpf1_max_hz", "dterm_lpf1_max_hz", "iterm_limit",
              "pid_sum_limit", "pid_sum_limit_yaw"):
        va = float(a.get(k, 0.0))
        vb = float(b.get(k, 0.0))
        if abs(va - vb) > 1e-9:
            out[k] = {"baseline": _r(va), "candidate": _r(vb), "delta": _r(vb - va)}
    return out


def _validate_session(session: dict, cfg: dict) -> dict:
    meta = session.get("meta") or {}
    reasons = []
    backend = meta.get("backend")
    if backend is not None and str(backend).lower() != "betaflight":
        reasons.append("backend_not_betaflight")
    if meta.get("closed") is False:
        reasons.append("session_not_closed")
    if meta.get("limit_reached") is True:
        reasons.append("limit_reached")
    role = session.get("role")
    role_source = session.get("role_source")
    if role not in ("train", "validation", "holdout"):
        role = meta.get("role")
        role_source = "meta.role" if role in ("train", "validation", "holdout") else None
    if role not in ("train", "validation", "holdout"):
        role = None
    prov_warnings = []
    if not meta.get("profile_version"):
        prov_warnings.append("missing_profile_version")
    if not meta.get("build_sha256"):
        prov_warnings.append("missing_build_sha256")
    if not session.get("manifest"):
        prov_warnings.append("missing_manifest")
    if role is None:
        prov_warnings.append("missing_role")
    return {
        "valid": not reasons,
        "reasons": reasons,
        "role": role,
        "role_source": role_source,
        "backend": backend,
        "profile_version": meta.get("profile_version"),
        "git_commit": meta.get("git_commit"),
        "soc_start": meta.get("soc_start"),
        "end_reason": session.get("segment_end_reason") or meta.get("end_reason"),
        "segment_index": session.get("segment_index", 1),
        "segment_count": session.get("segment_count", 1),
        "preset": meta.get("preset"),
        "app_version": meta.get("app_version"),
        "closed": meta.get("closed"),
        "limit_reached": meta.get("limit_reached"),
        "provenance_warnings": sorted(set(prov_warnings)),
        "warnings": session.get("warnings", []),
    }


def _assign_roles(sessions: list[dict], validations: list[dict]) -> tuple[list[str | None], list[str]]:
    roles: list[str | None] = [v["role"] for v in validations]
    warnings: list[str] = []
    n_valid = sum(1 for v in validations if v["valid"])
    if any(r is None for r in roles) and n_valid >= 3:
        valid_idx = [i for i, v in enumerate(validations) if v["valid"]]
        # deterministic fallback: sorted session order -> train, validation, holdout...
        assigned = ["train", "validation"] + ["holdout"] * max(0, len(valid_idx) - 2)
        for k, idx in enumerate(valid_idx):
            if roles[idx] is None:
                roles[idx] = assigned[min(k, len(assigned) - 1)]
                warnings.append(f"role_assumed:{sessions[idx]['id']}:{roles[idx]}")
    return roles, warnings


def _collect_role_metrics(sessions: list[dict], roles: list[str | None], valid: list[dict],
                          descriptor: dict, profile: dict, cfg: dict,
                          good_roles: set[str]) -> tuple[dict, list[dict]]:
    per = []
    for s, r, v in zip(sessions, roles, valid):
        if not v["valid"] or r not in good_roles:
            continue
        m = met.analyze_session(s, descriptor, profile, cfg)
        per.append({"session_id": s["id"], "role": r, "metrics": m})
    combined = met.combine_metrics([p["metrics"] for p in per], cfg)
    return combined, per


def _session_summary(session: dict, role: str | None, v: dict, m: dict | None) -> dict:
    out = {
        "id": session["id"],
        "role": role,
        "role_source": v.get("role_source"),
        "valid": v["valid"],
        "reasons": v["reasons"],
        "sources": session.get("sources", {}),
        "warnings": v.get("warnings", []),
        "provenance_warnings": v.get("provenance_warnings", []),
        "segment_index": v.get("segment_index", 1),
        "segment_count": v.get("segment_count", 1),
        "end_reason": v.get("end_reason"),
        "bbl_csv_offset_s": session.get("bbl_csv_offset_s"),
        "meta": {
            "backend": v.get("backend"),
            "preset": v.get("preset"),
            "app_version": v.get("app_version"),
            "profile_version": v.get("profile_version"),
            "git_commit": v.get("git_commit"),
            "soc_start": v.get("soc_start"),
            "closed": v.get("closed"),
            "limit_reached": v.get("limit_reached"),
        },
    }
    if m is not None:
        out["metrics_available"] = m.get("available", False)
        out["clean_rows"] = m.get("clean_rows", 0)
        out["duration_s"] = m.get("duration_s", 0.0)
        out["anomalies"] = m.get("anomalies", [])
        out["overflow"] = m.get("overflow", {})
        out["step_events"] = len(m.get("step", {}).get("events", []))
        out["release_events"] = len(m.get("release", {}).get("events", []))
    return out


def _deficits(summary: dict, plant: dict, scenario_authority: dict, cfg: dict,
              metrics: dict | None = None) -> dict:
    if not summary.get("available"):
        return {}
    top_sat = summary.get("top_sat_high_frac", 0.0)
    i_lim = float(plant.get("i_limit_burst_a") or 1.0)
    peak = summary.get("current_peak_a")
    d_current = (peak / i_lim) if peak is not None else 0.0
    sag_lim = (plant.get("battery") or {}).get("sag_limit_v")
    sag = summary.get("sag_p99_v")
    d_sag = (sag / sag_lim) if (sag is not None and sag_lim and sag_lim > 0) else 0.0
    d_spring = max(summary.get("step_os_pct", 0.0) / 100.0,
                   summary.get("rebound_ratio_pct", 0.0) / 100.0)
    peak_ratio = summary.get("max_peak_ratio", 1.0) if summary.get("has_peak") else 0.0
    d_osc = min(2.0, max(0.0, (peak_ratio - 1.0) / 9.0)) if summary.get("has_peak") else 0.0
    # authority deficit from setpoint derivative vs alpha_max
    auth = scenario_authority.get("max_ratio", 0.0)
    d_sat = max(top_sat, auth)
    d_yaw_i = 0.0
    if metrics and metrics.get("iterm", {}).get("available"):
        d_yaw_i = float((metrics["iterm"].get("near_frac") or {}).get("yaw", 0.0) or 0.0)
    d_latency = float(summary.get("settle_ms", 0.0) or 0.0) / 200.0
    return {
        "d_sat": _r(d_sat),
        "d_current": _r(d_current),
        "d_sag": _r(d_sag),
        "d_spring": _r(d_spring),
        "d_osc": _r(d_osc),
        "d_yaw_I": _r(d_yaw_i),
        "d_latency": _r(d_latency),
        "authority_ratio": _r(auth),
    }


def _order_families(deficits: dict, cfg: dict) -> list[str]:
    allowed = [f for f in cfg["search"]["enabled_families"]]
    if not cfg["search"].get("allow_limit_changes", False) and "limits" in allowed:
        allowed.remove("limits")
    mapping = {
        "d_sat": ["D_MIN_TPA", "P_D", "FF", "filters"],
        "d_current": ["D_MIN_TPA", "P_D", "FF", "filters"],
        "d_sag": ["D_MIN_TPA", "P_D", "FF"],
        "d_spring": ["P_D", "FF", "D_MIN_TPA"],
        "d_osc": ["filters", "P_D"],
        "d_yaw_I": ["I_relax"],
        "d_latency": ["filters"],
    }
    canonical = {f: i for i, f in enumerate(cfgmod.FAMILY_ORDER)}
    ordered: list[str] = []
    items = sorted(deficits.items(), key=lambda kv: (-float(kv[1] or 0.0), kv[0]))
    for name, val in items:
        if name in ("authority_ratio",):
            continue
        if float(val or 0.0) <= 0.0:
            continue
        for fam in mapping.get(name, []):
            if fam in allowed and fam not in ordered:
                ordered.append(fam)
    for fam in allowed:
        if fam not in ordered:
            ordered.append(fam)
    return ordered


def _check_family_trigger(family: str, deficits: dict, cfg: dict) -> bool:
    trig = cfgmod.FAMILY_TRIGGER.get(family)
    if not trig:
        return True
    key, threshold = trig
    return float(deficits.get(key, 0.0) or 0.0) >= float(threshold)


def _j_terms(summary: dict, base_summary: dict, plant: dict, cfg: dict) -> dict:
    xmin = cfg["x_min"]
    weights = cfg["weights"]
    i_lim = float(plant.get("i_limit_burst_a") or 1.0)
    keys = {
        "step_os_pct": "step_os_pct",
        "rebound_ratio_pct": "rebound_ratio_pct",
        "settle_ms": "settle_ms",
        "tracking_rms_dps": "tracking_rms_dps",
        "noise_hf_rms_dps": "noise_hf_rms_dps",
        "top_sat_high_frac": "top_sat_high_frac",
        "iterm_near_frac": "iterm_near_frac",
        "pidsum_near_frac": "pidsum_near_frac",
    }
    terms = {}
    j = 0.0
    # For a zero baseline, scale small near-limit fractions by the hard limit
    # instead of the tiny x_min (prevents a 0 -> 0.001 change producing a 10x
    # J explosion while the hard constraint itself is unchanged).
    limit_floor = {
        "iterm_near_frac": float(cfg["constraints"].get("iterm_near_limit_max_frac", 0.0) or 0.0),
        "pidsum_near_frac": float(cfg["constraints"].get("pid_sum_near_limit_max_frac", 0.0) or 0.0),
    }
    for key, xmin_key in keys.items():
        val = float(summary.get(key, 0.0) or 0.0)
        base = float(base_summary.get(key, 0.0) or 0.0)
        floor = float(xmin.get(xmin_key, 1e-6))
        if base <= 0.0:
            floor = max(floor, limit_floor.get(key, 0.0))
        denom = max(base, floor)
        norm = val / denom if denom > 0 else 0.0
        w = float(weights.get(_weight_name(key), 0.0))
        terms[key] = _r(norm)
        j += w * norm
    # current ratio
    peak = summary.get("current_peak_a")
    base_peak = base_summary.get("current_peak_a")
    cur_val = (float(peak) / i_lim) if peak is not None else 0.0
    cur_base = (float(base_peak) / i_lim) if base_peak is not None else 0.0
    denom = max(cur_base, float(xmin.get("current_peak_ratio", 0.05)))
    cur_norm = cur_val / denom if denom > 0 else 0.0
    terms["current_peak_ratio"] = _r(cur_norm)
    j += float(weights.get("current", 0.0)) * cur_norm
    # sag
    sag = summary.get("sag_p99_v") or 0.0
    base_sag = base_summary.get("sag_p99_v") or 0.0
    denom = max(float(base_sag), float(xmin.get("sag_v", 0.05)))
    sag_norm = float(sag) / denom if denom > 0 else 0.0
    terms["sag_v"] = _r(sag_norm)
    j += float(weights.get("sag", 0.0)) * sag_norm
    return {"terms": terms, "value": _r(j)}


def _weight_name(key: str) -> str:
    return {
        "step_os_pct": "step_os",
        "rebound_ratio_pct": "rebound",
        "settle_ms": "settle",
        "tracking_rms_dps": "tracking",
        "noise_hf_rms_dps": "noise",
        "top_sat_high_frac": "sat",
        "iterm_near_frac": "iterm",
        "pidsum_near_frac": "pidsum",
    }.get(key, key)


def _j_total(summary: dict, base_summary: dict, profile: dict, base_profile: dict,
             plant: dict, cfg: dict) -> dict:
    t = _j_terms(summary, base_summary, plant, cfg)
    w = cfg["weights"]
    # parameter deviation penalty relative to own baseline (bounded scale)
    acc = 0.0
    n = 0
    for spec in cfgmod.SEARCH_PARAMS:
        name = spec["name"]
        base = _get_param(base_profile, name)
        cur = _get_param(profile, name)
        step, lo, hi = _param_bounds(base_profile, spec, False, cfg)
        scale = max(abs(base) * spec["rel_bound"], spec["abs_bound"], 1e-9)
        acc += ((cur - base) / scale) ** 2
        n += 1
    pen = float(w.get("lambda", 0.1)) * (acc / max(1, n))
    total = float(t["value"] or 0.0) + pen
    return {"value": _r(total), "terms": t["terms"], "regularization": _r(pen)}


def _growth_fail(cand, base, frac: float, xmin: float) -> bool:
    if cand is None or base is None:
        return False
    tol = max(float(xmin), abs(float(base)) * float(frac))
    return float(cand) > float(base) + tol + 1e-12


def check_constraints(cand: dict, base: dict, plant: dict, cfg: dict,
                      *, relative_only: bool = False) -> list[dict]:
    """Hard constraints H1–H12 (class-independent), candidate vs baseline summary.

    relative_only=True is used for descriptor-perturbation generalization: a
    perturbed config whose own baseline already exceeds an absolute limit is
    judged by non-regression relative to that baseline (report P5).
    """
    c = cfg["constraints"]
    xmin = cfg["x_min"]
    fails: list[dict] = []
    if not cand.get("available"):
        return [{"code": "H11_no_metrics", "detail": "candidate metrics unavailable"}]
    # H1 overflow/crash
    ov_new = float(cand.get("overflow_rows", 0) or 0) - float(base.get("overflow_rows", 0) or 0)
    if ov_new > c["overflow_new_max"]:
        fails.append({"code": "H1_overflow", "candidate": cand.get("overflow_rows"),
                      "baseline": base.get("overflow_rows")})
    if float(cand.get("overflow_rate", 0.0)) > float(base.get("overflow_rate", 0.0)) + c["overflow_rate_growth_max"]:
        fails.append({"code": "H1_overflow_rate", "candidate": cand.get("overflow_rate"),
                      "baseline": base.get("overflow_rate")})
    # H2 I near limit
    if float(cand.get("iterm_near_frac", 0.0)) > c["iterm_near_limit_max_frac"]:
        if not (relative_only and float(base.get("iterm_near_frac", 0.0)) >= float(cand.get("iterm_near_frac", 0.0))):
            fails.append({"code": "H2_iterm_near_limit",
                          "candidate": cand.get("iterm_near_frac"),
                          "limit": c["iterm_near_limit_max_frac"]})
    # H3 PID sum near limit (settled windows |setpoint|<50 dps)
    if float(cand.get("pidsum_near_settle_frac", 0.0)) > c["pid_sum_near_limit_max_frac"]:
        if not (relative_only and float(base.get("pidsum_near_settle_frac", 0.0)) >= float(cand.get("pidsum_near_settle_frac", 0.0))):
            fails.append({"code": "H3_pidsum_near_limit",
                          "candidate": cand.get("pidsum_near_settle_frac"),
                          "limit": c["pid_sum_near_limit_max_frac"]})
    # H4 current
    peak = cand.get("current_peak_a")
    if peak is not None:
        lim = float(plant.get("i_limit_burst_a") or 0.0)
        if lim > 0 and float(peak) > lim + 1e-9:
            base_peak_abs = base.get("current_peak_a")
            if not (relative_only and base_peak_abs is not None and float(base_peak_abs) >= float(peak)):
                fails.append({"code": "H4_current_limit", "candidate": peak, "limit": lim})
        bp = base.get("current_peak_a")
        if bp is not None and float(peak) > float(bp) * c["current_peak_factor"] + 1e-9:
            fails.append({"code": "H4_current_growth", "candidate": peak, "baseline": bp,
                          "factor": c["current_peak_factor"]})
    # H5 sag
    sag = cand.get("sag_p99_v")
    if sag is not None:
        bs = base.get("sag_p99_v")
        if bs is not None and float(sag) > float(bs) * c["sag_factor"] + 1e-9:
            fails.append({"code": "H5_sag_growth", "candidate": sag, "baseline": bs})
        sag_lim = (plant.get("battery") or {}).get("sag_limit_v")
        if sag_lim is not None and float(sag) > float(sag_lim) + 1e-9:
            if not (relative_only and bs is not None and float(bs) >= float(sag)):
                fails.append({"code": "H5_sag_physical_limit", "candidate": sag, "limit": sag_lim})
    # H6 saturation
    if _growth_fail(cand.get("top_sat_high_frac"), base.get("top_sat_high_frac"),
                    c["top_sat_growth_max"], xmin.get("top_sat_high_frac", 0.005)):
        fails.append({"code": "H6_saturation_growth",
                      "candidate": cand.get("top_sat_high_frac"),
                      "baseline": base.get("top_sat_high_frac")})
    if cand.get("bottom_sat_frac", 0.0) is not None and base.get("bottom_sat_frac") is not None:
        if float(cand["bottom_sat_frac"]) > float(base["bottom_sat_frac"]) + c["bottom_sat_growth_max"] + 1e-12:
            fails.append({"code": "H6_bottom_saturation", "candidate": cand["bottom_sat_frac"],
                          "baseline": base["bottom_sat_frac"]})
    # H8 spectral / noise
    if cand.get("has_peak") and not base.get("has_peak"):
        fails.append({"code": "H8_new_peak", "candidate": cand.get("max_peak_ratio"),
                      "baseline": base.get("max_peak_ratio")})
    if cand.get("has_peak") and base.get("has_peak"):
        if float(cand.get("max_peak_ratio", 1.0)) > float(base.get("max_peak_ratio", 1.0)) + 0.5:
            fails.append({"code": "H8_peak_growth", "candidate": cand.get("max_peak_ratio"),
                          "baseline": base.get("max_peak_ratio")})
    base_hf = float(base.get("noise_hf_rms_dps", 0.0) or 0.0)
    cand_hf = float(cand.get("noise_hf_rms_dps", 0.0) or 0.0)
    if base_hf > 1e-9 and cand_hf > 0:
        if 20.0 * math.log10(max(cand_hf, 1e-12) / base_hf) > c["hf_rms_growth_db"]:
            fails.append({"code": "H8_hf_growth_db", "candidate": cand_hf, "baseline": base_hf})
    # H9 tracking / step / rebound / settle
    bc = base.get("tracking_corr_min")
    cc = cand.get("tracking_corr_min")
    if bc is not None and cc is not None and float(cc) < float(bc) - c["tracking_corr_drop_max"]:
        fails.append({"code": "H9_tracking_corr", "candidate": cc, "baseline": bc})
    if _growth_fail(cand.get("step_os_pct"), base.get("step_os_pct"),
                    c["step_os_growth_max"], xmin.get("step_os_pct", 0.5)):
        fails.append({"code": "H9_step_os_growth", "candidate": cand.get("step_os_pct"),
                      "baseline": base.get("step_os_pct")})
    if _growth_fail(cand.get("rebound_ratio_pct"), base.get("rebound_ratio_pct"),
                    c["rebound_growth_max"], xmin.get("rebound_ratio_pct", 0.5)):
        fails.append({"code": "H9_rebound_growth", "candidate": cand.get("rebound_ratio_pct"),
                      "baseline": base.get("rebound_ratio_pct")})
    if _growth_fail(cand.get("settle_ms"), base.get("settle_ms"),
                    c["settle_growth_max"], xmin.get("settle_ms", 1.0)):
        fails.append({"code": "H9_settle_growth", "candidate": cand.get("settle_ms"),
                      "baseline": base.get("settle_ms")})
    # H7 stability: metrics available and finite checks already done; NaN guard
    for k in ("step_os_pct", "tracking_rms_dps"):
        v = cand.get(k)
        if v is None or (isinstance(v, float) and not math.isfinite(v)):
            fails.append({"code": "H7_nonfinite", "metric": k})
    return fails


def _fail_severity(fail: dict) -> float:
    """Positive violation magnitude of one hard-constraint failure."""
    code = str(fail.get("code", ""))
    if code in ("H7_nonfinite", "H11_no_metrics", "H11_candidate_unavailable",
                "H11_holdout_unavailable"):
        return 1e9
    cand = fail.get("candidate")
    base = fail.get("baseline")
    limit = fail.get("limit")
    if code == "H9_tracking_corr":
        if cand is None or base is None:
            return 0.0
        return max(0.0, float(base) - float(cand))
    if cand is None:
        return 0.0
    if limit is not None and base is None:
        return max(0.0, float(cand) - float(limit))
    if base is not None:
        return max(0.0, float(cand) - float(base))
    if limit is not None:
        return max(0.0, float(cand) - float(limit))
    return 1.0


def _fails_acceptable(cand_fails: list[dict], base_fails: list[dict]) -> bool:
    """Candidate feasibility relative to an already-infeasible baseline.

    A candidate may not introduce a new hard-fail code and may not worsen any
    hard-fail already present in the baseline (its violation must decrease or
    stay equal).  Absolute thresholds themselves are unchanged; final PASS
    still requires zero hard-fails.
    """
    if not cand_fails:
        return True
    base_by_code: dict[str, float] = {}
    for f in base_fails:
        code = str(f.get("code", ""))
        sev = _fail_severity(f)
        if code not in base_by_code or sev > base_by_code[code]:
            base_by_code[code] = sev
    for f in cand_fails:
        code = str(f.get("code", ""))
        if code not in base_by_code:
            return False
        if _fail_severity(f) > base_by_code[code] + 1e-9:
            return False
    return True


def _profile_header_check(profile: dict, sessions: list[dict], validations: list[dict]) -> dict:
    """Compare the baseline profile theta0 with the profile recorded in BBL headers.

    This is a provenance check only: it proves which profile actually flew the
    session.  It never feeds the tuning math.
    """
    fields = ["pid_p", "pid_i", "pid_d", "pid_ff", "d_min", "tpa_rate_pct",
              "anti_gravity_gain", "anti_gravity_p_gain", "ff_smooth_pct",
              "ff_jitter_pct", "ff_boost_pct", "gyro_lpf1_max_hz",
              "dterm_lpf1_max_hz", "yaw_lpf_hz", "iterm_relax_cutoff_hz",
              "pid_sum_limit", "pid_sum_limit_yaw"]
    checked = 0
    mismatches: list[dict] = []
    per_session = []
    for s, v in zip(sessions, validations):
        if not v["valid"]:
            continue
        bp = s.get("bbl_profile") or {}
        if not bp:
            per_session.append({"id": s["id"], "checked": False, "reason": "no_bbl_header_profile"})
            continue
        checked += 1
        sess_mism = []
        for field in fields:
            if field not in bp or field not in profile:
                continue
            pv = profile[field]
            bv = bp[field]
            if isinstance(pv, list):
                if not isinstance(bv, list) or len(pv) != len(bv):
                    sess_mism.append({"field": field, "baseline": pv, "bbl_header": bv})
                    continue
                if any(abs(float(a) - float(b)) > 1e-6 for a, b in zip(pv, bv)):
                    sess_mism.append({"field": field, "baseline": pv, "bbl_header": bv})
            else:
                try:
                    if abs(float(pv) - float(bv)) > 1e-6:
                        sess_mism.append({"field": field, "baseline": pv, "bbl_header": bv})
                except (TypeError, ValueError):
                    continue
        for mm in sess_mism:
            mismatches.append({"session_id": s["id"], **mm})
        per_session.append({"id": s["id"], "checked": True, "matched": not sess_mism})
    return {
        "checked_sessions": checked,
        "matched": checked > 0 and not mismatches,
        "mismatches": mismatches[:30],
        "sessions": per_session,
    }


def _scenario_authority(session: dict, plant: dict, cfg: dict | None = None) -> dict:
    """Compute |d(setpoint)/dt| vs alpha_max (authority utilisation).

    Uses armed rows with finite setpoint and excludes abnormal time gaps; the
    ratio is reported at p99.5 of the per-row acceleration (a single noised
    sample does not define the requirement) together with the max.
    """
    t = session.get("t") or []
    sp = session.get("setpoint_dps") or []
    armed = session.get("armed") or [1] * len(t)
    if len(t) < 3 or not sp:
        return {"max_ratio": 0.0, "p995_ratio": 0.0,
                "alpha_req_rad_s2": [0.0, 0.0, 0.0], "per_axis_ratio": [0.0, 0.0, 0.0]}
    alpha_max = plant.get("alpha_max_rad_s2") or [1.0, 1.0, 1.0]
    dps2rad = math.pi / 180.0
    acc_vals = [[], [], []]
    for i in range(1, len(t)):
        if armed is not None and i < len(armed) and not armed[i]:
            continue
        dt = t[i] - t[i - 1]
        if dt <= 1e-6 or dt > 0.05:
            continue
        for a in range(3):
            a0, a1 = sp[i - 1][a], sp[i][a]
            if a0 is None or a1 is None or math.isnan(a0) or math.isnan(a1):
                continue
            acc = abs(a1 - a0) / dt * dps2rad
            acc_vals[a].append(acc)
    max_rad = [max(v) if v else 0.0 for v in acc_vals]
    p995_rad = [met.quantile(v, 0.995) if v else 0.0 for v in acc_vals]
    ratios = [max_rad[a] / max(1e-9, float(alpha_max[a])) for a in range(3)]
    p_ratios = [p995_rad[a] / max(1e-9, float(alpha_max[a])) for a in range(3)]
    return {"max_ratio": _r(max(p_ratios)) if p_ratios else 0.0,
            "raw_max_ratio": _r(max(ratios)) if ratios else 0.0,
            "p995_ratio": _r(max(p_ratios)) if p_ratios else 0.0,
            "alpha_req_rad_s2": [_r(x) for x in max_rad],
            "alpha_req_p995_rad_s2": [_r(x) for x in p995_rad],
            "per_axis_ratio": [_r(x) for x in p_ratios]}


def _pick_scenario_windows(session: dict, cfg: dict) -> list[dict]:
    """Pick deterministic stimulus-rich, non-overlapping windows from a session.

    Uses only armed rows with valid setpoint; windows never span time gaps or
    disarmed/crash regions.  Windows are selected greedily by the sum of
    |d(setpoint)| and throttle activity, so several distinct manoeuvre sections
    are represented (validation multi-window aggregation) instead of a single
    arbitrary slice.
    """
    t = session.get("t") or []
    sp = session.get("setpoint_dps") or []
    rc = session.get("rc") or []
    n = len(t)
    if n < 20 or len(sp) != n or not session.get("has_setpoint", False):
        return []
    armed = session.get("armed") or [1] * n
    thr_list = session.get("throttle_us") or [r[2] for r in rc]
    max_s = float(cfg["evaluator"].get("scenario_max_s", 6.0))
    k_windows = max(1, int(cfg["evaluator"].get("scenario_windows", 1) or 1))
    valid = [False] * n
    for i in range(n):
        if armed is not None and i < len(armed) and not armed[i]:
            continue
        spv = sp[i]
        if spv is None or any(v is None or v != v for v in spv):
            continue
        valid[i] = True
    runs: list[list[int]] = []
    cur: list[int] = []
    gap_lim = 0.05
    for i in range(n):
        if not valid[i]:
            if cur:
                runs.append(cur)
                cur = []
            continue
        if cur and t[i] - t[cur[-1]] > max(gap_lim, 0.005 * (i - cur[-1])):
            runs.append(cur)
            cur = []
        cur.append(i)
    if cur:
        runs.append(cur)
    if not runs:
        return []
    act = [0.0] * n
    for i in range(1, n):
        if not (valid[i] and valid[i - 1]):
            continue
        dt = t[i] - t[i - 1]
        if dt <= 0 or dt > max(gap_lim, 0.005):
            continue
        dsp = sum(abs(sp[i][a] - sp[i - 1][a]) for a in range(3))
        dthr = abs(float(thr_list[i]) - float(thr_list[i - 1]))
        act[i] = dsp + 0.5 * dthr
    selected_t: list[tuple[float, float]] = []
    windows: list[dict] = []
    for _ in range(k_windows):
        best = None  # (score, start_i, end_i)
        for run in runs:
            if len(run) < 5:
                continue
            lo = 0
            prefix = [0.0]
            for idx in run:
                prefix.append(prefix[-1] + act[idx])
            for hi in range(len(run)):
                while lo <= hi and t[run[hi]] - t[run[lo]] > max_s:
                    lo += 1
                i0, i1 = run[lo], run[hi]
                a0, a1 = t[i0], t[i1]
                if any(not (a1 <= s0 or a0 >= s1) for s0, s1 in selected_t):
                    continue
                score = prefix[hi + 1] - prefix[lo]
                if best is None or score > best[0] + 1e-12 or (
                        abs(score - best[0]) <= 1e-12 and i0 < best[1]):
                    best = (score, i0, i1)
        if best is None:
            break
        _, i0, i1 = best
        if t[i1] - t[i0] < 0.25:
            break
        selected_t.append((t[i0], t[i1]))
        idxs = list(range(i0, i1 + 1))
        raw = {
            "t": [t[k] for k in idxs],
            "sp": [sp[k] for k in idxs],
            "rc": [rc[k] for k in idxs],
            "throttle_us": [thr_list[k] for k in idxs],
        }
        scen = evmod.build_scenario_from_trace(raw, cfg)
        scen["window_start_s"] = _r(t[i0])
        scen["window_end_s"] = _r(t[i1])
        windows.append(scen)
    return windows


def _pick_scenario_window(session: dict, cfg: dict) -> dict | None:
    """Single best deterministic active window (backwards-compatible helper)."""
    wins = _pick_scenario_windows(session, cfg)
    return wins[0] if wins else None


def _make_scenarios(sessions: list[dict], roles: list[str | None], valid: list[dict],
                    role: str, cfg: dict) -> list[dict]:
    for s, r, v in zip(sessions, roles, valid):
        if r == role and v["valid"]:
            if not s.get("has_setpoint"):
                continue
            scens = _pick_scenario_windows(s, cfg)
            if scens:
                return scens
    return [evmod.synthetic_protocol(3.0, 1000.0)]


def _make_scenario(sessions: list[dict], roles: list[str | None], valid: list[dict],
                   role: str, cfg: dict) -> dict:
    return _make_scenarios(sessions, roles, valid, role, cfg)[0]


def _eval_profile(profile: dict, descriptor: dict, plant: dict, scenarios,
                  cfg: dict) -> dict:
    """Evaluator dispatch supporting single- or multi-window scenarios."""
    if isinstance(scenarios, dict):
        scenarios = [scenarios]
    return evmod.evaluate_profile_multi(profile, descriptor, plant, scenarios, cfg)


def _median(vals: list[float]) -> float | None:
    if not vals:
        return None
    s = sorted(float(x) for x in vals)
    n = len(s)
    return s[n // 2] if n % 2 else 0.5 * (s[n // 2 - 1] + s[n // 2])


def _calibrate_evaluator(train_sessions: list[dict], profile: dict, plant: dict,
                         cfg: dict) -> dict:
    """Deterministically calibrate offline-model gains from baseline train logs.

    Only ``train`` role sessions are used (never validation/holdout), and no
    descriptor class/name labels are consulted.  Calibrated quantities are:
      * effective full-throttle current proxy (p90 of ibat / mean_motor^2);
      * D-term gain from logged pid_d vs -pid_d*dgyro/dt regression;
      * FF gain from logged pid_f vs pid_ff*setpoint_rate regression.
    If a train log has insufficient excitation for a parameter, the universal
    v2.3 default is kept and the fallback is recorded.
    """
    ev = cfg["evaluator"]
    applied = {}
    sources = {}
    # --- current proxy ---
    ratios = []
    i_limit = float(plant.get("i_limit_burst_a") or 0.0)
    for s in train_sessions:
        t = s.get("t") or []
        motors = s.get("motors") or []
        ibat = s.get("ibat_a") or []
        armed = s.get("armed") or [1] * len(t)
        if len(motors) != len(t) or len(ibat) != len(t):
            continue
        for i in range(len(t)):
            if i < len(armed) and not armed[i]:
                continue
            ib = ibat[i]
            mot = motors[i]
            if ib is None or ib != ib or not mot or any(v is None or v != v for v in mot):
                continue
            mean_m = sum(float(v) for v in mot) / max(1, len(mot))
            if mean_m <= 0.25 or float(ib) < max(1.0, 0.10 * i_limit):
                continue
            ratios.append(float(ib) / (mean_m * mean_m))
    if len(ratios) >= 50:
        p90 = sorted(ratios)[min(len(ratios) - 1, int(0.90 * (len(ratios) - 1)))]
        ev["current_i_full_a"] = round(max(0.05, p90), 6)
        applied["current_i_full_a"] = ev["current_i_full_a"]
        sources["current_proxy"] = {"method": "p90_ibat_over_mean_motor2",
                                    "samples": len(ratios)}
    else:
        sources["current_proxy"] = {"method": "default_insufficient_samples",
                                    "samples": len(ratios)}
    # --- D / FF / I gains from PID term regressions ---
    d_slopes = []
    ff_slopes = []
    i_slopes = []
    for s in train_sessions:
        if not s.get("has_pid_terms"):
            continue
        t = s.get("t") or []
        sp = s.get("setpoint_dps") or []
        gy = s.get("gyro_dps") or []
        pd = s.get("pid_d") or []
        pf = s.get("pid_f") or []
        pi = s.get("pid_i") or []
        armed = s.get("armed") or [1] * len(t)
        n = len(t)
        if n < 20 or len(sp) != n or len(gy) != n:
            continue
        pid_d_gains = list(profile.get("pid_d") or [0.0, 0.0, 0.0])
        pid_ff_gains = list(profile.get("pid_ff") or [0.0, 0.0, 0.0])
        pid_i_gains = list(profile.get("pid_i") or [0.0, 0.0, 0.0])
        for a in range(3):
            # D regression: y = pid_d, x = -dgyro/dt; slope = gain * profile D
            xs, ys = [], []
            for k in range(1, n - 1):
                if k < len(armed) and (not armed[k - 1] or not armed[k + 1]):
                    continue
                dt = t[k + 1] - t[k - 1]
                if dt <= 0.0 or dt > 0.005:
                    continue
                g0, g1 = gy[k - 1][a], gy[k + 1][a]
                y = pd[k][a]
                if g0 is None or g1 is None or g0 != g0 or g1 != g1 or y is None or y != y:
                    continue
                xs.append(-(float(g1) - float(g0)) / dt)
                ys.append(float(y))
            if len(xs) >= 2000 and pid_d_gains[a]:
                mx = sum(xs) / len(xs)
                my = sum(ys) / len(ys)
                sxx = sum((x - mx) ** 2 for x in xs)
                if sxx > 1e-9:
                    slope = sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sxx
                    gain = abs(slope) / float(pid_d_gains[a])
                    if 0.00015 <= gain <= 0.0015:
                        d_slopes.append(gain)
            # FF regression: y = pid_f, x = setpoint rate [dps/ms]
            xs2, ys2 = [], []
            for k in range(1, n):
                if k < len(armed) and not armed[k]:
                    continue
                dt = t[k] - t[k - 1]
                if dt <= 0.0 or dt > 0.005:
                    continue
                a0, a1 = sp[k - 1][a], sp[k][a]
                y = pf[k][a]
                if a0 is None or a1 is None or a0 != a0 or a1 != a1 or y is None or y != y:
                    continue
                xs2.append((float(a1) - float(a0)) / (dt * 1000.0))
                ys2.append(float(y))
            if len(xs2) >= 2000 and pid_ff_gains[a]:
                mx = sum(xs2) / len(xs2)
                my = sum(ys2) / len(ys2)
                sxx = sum((x - mx) ** 2 for x in xs2)
                if sxx > 1e-9:
                    slope = sum((x - mx) * (y - my) for x, y in zip(xs2, ys2)) / sxx
                    gain = abs(slope) / float(pid_ff_gains[a])
                    if 0.015 <= gain <= 0.15:
                        ff_slopes.append(gain)
            # I regression: y = d(pid_i)/dt [1/s], x = pid_i * err * yaw_scale
            if len(pi) == n and pid_i_gains[a]:
                xs3, ys3 = [], []
                for k in range(1, n):
                    if k < len(armed) and (not armed[k] or not armed[k - 1]):
                        continue
                    dt = t[k] - t[k - 1]
                    if dt <= 0.0 or dt > 0.005:
                        continue
                    e0, e1 = sp[k - 1][a], sp[k][a]
                    y0, y1 = gy[k - 1][a], gy[k][a]
                    i0, i1 = pi[k - 1][a], pi[k][a]
                    if any(v is None or v != v for v in (e0, e1, y0, y1, i0, i1)):
                        continue
                    err = 0.5 * (float(e0) + float(e1) - float(y0) - float(y1))
                    xs3.append(float(pid_i_gains[a]) * err * (2.5 if a == 2 else 1.0))
                    ys3.append((float(i1) - float(i0)) / dt)
                if len(xs3) >= 2000:
                    mx = sum(xs3) / len(xs3)
                    my = sum(ys3) / len(ys3)
                    sxx = sum((x - mx) ** 2 for x in xs3)
                    if sxx > 1e-9:
                        slope = abs(sum((x - mx) * (y - my) for x, y in zip(xs3, ys3)) / sxx)
                        if 0.02 <= slope <= 0.15:
                            i_slopes.append(slope)
    if d_slopes:
        g = _median(d_slopes)
        if g is not None and 0.00015 <= g <= 0.0015:
            ev["dterm_gain"] = round(g, 6)
            applied["dterm_gain"] = ev["dterm_gain"]
            sources["dterm_gain"] = {"method": "train_pid_d_gyro_regression",
                                      "samples": len(d_slopes)}
    if not d_slopes:
        sources["dterm_gain"] = {"method": "default_insufficient_excitation", "samples": 0}
    if ff_slopes:
        g = _median(ff_slopes)
        if g is not None and 0.015 <= g <= 0.15:
            ev["feedforward_gain"] = round(g, 6)
            applied["feedforward_gain"] = ev["feedforward_gain"]
            sources["feedforward_gain"] = {"method": "train_pid_f_setpoint_regression",
                                           "samples": len(ff_slopes)}
    if not ff_slopes:
        sources["feedforward_gain"] = {"method": "default_insufficient_excitation", "samples": 0}
    if i_slopes:
        g = _median(i_slopes)
        if g is not None and 0.02 <= g <= 0.15:
            ev["iterm_scale"] = round(g, 6)
            applied["iterm_scale"] = ev["iterm_scale"]
            sources["iterm_scale"] = {"method": "train_pid_i_derivative_regression",
                                      "samples": len(i_slopes)}
    if not i_slopes:
        sources["iterm_scale"] = {"method": "default_insufficient_excitation", "samples": 0}
    return {"method": "train_logs_v2.4", "applied": applied, "sources": sources}


def _perturb_descriptor(descriptor: dict, perturbation: dict) -> dict:
    d = copy.deepcopy(descriptor)
    for k, v in perturbation.items():
        if k == "mass_dry_factor":
            if isinstance(d.get("mass_dry_kg"), (int, float)):
                d["mass_dry_kg"] = d["mass_dry_kg"] * v
        elif k == "battery_mass_factor":
            if isinstance(d.get("battery_mass_kg"), (int, float)):
                d["battery_mass_kg"] = d["battery_mass_kg"] * v
        elif k == "r0_factor":
            if isinstance(d.get("battery"), dict) and isinstance(d["battery"].get("r0_ohm"), (int, float)):
                d["battery"]["r0_ohm"] = d["battery"]["r0_ohm"] * v
        elif k == "kv_factor":
            if isinstance(d.get("motors"), list):
                for m in d["motors"]:
                    if isinstance(m, dict) and isinstance(m.get("kv"), (int, float)):
                        m["kv"] = m["kv"] * v
        elif k == "prop_diam_factor":
            if isinstance(d.get("props"), list):
                for p in d["props"]:
                    if isinstance(p, dict) and isinstance(p.get("diameter_m"), (int, float)):
                        p["diameter_m"] = p["diameter_m"] * v
            if isinstance(d.get("prop_radius_m"), (int, float)):
                d["prop_radius_m"] = d["prop_radius_m"] * v
        elif k == "c_rate_factor":
            if isinstance(d.get("battery"), dict):
                b = d["battery"]
                for f in ("c_rate_max", "c_rate_burst"):
                    if isinstance(b.get(f), (int, float)):
                        b[f] = b[f] * v
    return d


GENERALIZATION_PERTURBATIONS = [
    {"name": "mass_plus15", "mass_dry_factor": 1.15, "battery_mass_factor": 1.15},
    {"name": "resistance_plus50_kv_plus5", "r0_factor": 1.50, "kv_factor": 1.05},
    {"name": "prop_plus5_c_rate_minus10", "prop_diam_factor": 1.05, "c_rate_factor": 0.90},
]


def _generalization(descriptor: dict, profile_base: dict, profile_cand: dict,
                    scenario_val: dict, scenario_hold: dict, cfg: dict) -> dict:
    results = []
    ok = True
    reasons = []
    for pert in GENERALIZATION_PERTURBATIONS:
        pdesc = _perturb_descriptor(descriptor, pert)
        pplant = plantmod.derive_plant(pdesc, cfg=cfg)
        if not pplant.get("valid"):
            results.append({"perturbation": pert["name"], "skipped": True,
                            "reason": "invalid_plant"})
            continue
        rb = _eval_profile(profile_base, pdesc, pplant, scenario_val, cfg)
        rc = _eval_profile(profile_cand, pdesc, pplant, scenario_val, cfg)
        if not rb["available"] or not rc["available"]:
            results.append({"perturbation": pert["name"], "skipped": True,
                            "reason": "no_metrics"})
            continue
        jb = _j_total(rb["summary"], rb["summary"], profile_base, profile_base, pplant, cfg)["value"]
        jc = _j_total(rc["summary"], rb["summary"], profile_cand, profile_base, pplant, cfg)["value"]
        fails = check_constraints(rc["summary"], rb["summary"], pplant, cfg,
                                  relative_only=True)
        no_regress = (jc is not None and jb is not None and float(jc) <= float(jb) * 1.001 + 1e-9)
        entry = {
            "perturbation": pert["name"],
            "j_baseline": jb,
            "j_candidate": jc,
            "hard_fails": fails,
            "non_regression": bool(no_regress),
            "passed": bool(not fails and no_regress),
        }
        results.append(entry)
        if not entry["passed"]:
            ok = False
            reasons.append(f"perturbation_failed:{pert['name']}")
    return {"perturbations": results, "passed": ok, "reasons": reasons}


def run_analysis(descriptor: dict, sessions: list[dict], profile: dict,
                 cfg: dict | None = None, *,
                 descriptor_source: str | None = None,
                 session_source: str | None = None,
                 profile_source: str | None = None) -> dict:
    cfg = copy.deepcopy(cfg) if cfg else cfgmod.default_config()
    comp = descm.completeness(descriptor)
    desc_for_sha = {k: v for k, v in (descriptor or {}).items() if not k.startswith("_")}
    desc_sha = descm.descriptor_sha256(desc_for_sha) if descriptor else None

    # Profiles (baseline + working copy)
    profile_base = copy.deepcopy(profile)
    profile_source = profile_source or profile.get("_source", "unknown")

    # Validate sessions
    valid_info = [_validate_session(s, cfg) for s in sessions]
    roles, role_warnings = _assign_roles(sessions, valid_info)
    n_valid = sum(1 for v in valid_info if v["valid"])
    data_warnings = list(role_warnings)
    profile_header = _profile_header_check(profile_base, sessions, valid_info)
    if profile_header["checked_sessions"] > 0 and not profile_header["matched"]:
        for mm in profile_header["mismatches"]:
            data_warnings.append(f"{mm['session_id']}:profile_header_mismatch:{mm['field']}")
    roles_present = {roles[i] for i, v in enumerate(valid_info) if v["valid"] and roles[i]}
    if any(s.get("warnings") for s in sessions):
        for s in sessions:
            for w in s.get("warnings", []):
                data_warnings.append(f"{s['id']}:{w}")
    if any(not v["valid"] for v in valid_info):
        for s, v in zip(sessions, valid_info):
            for r in v["reasons"]:
                data_warnings.append(f"{s['id']}:{r}")

    # L0: blocked immediately (diagnostics only), still report missing fields.
    if comp["level"] == "L0":
        report = {
            "schema_version": SCHEMA_VERSION,
            "meta": {
                "algorithm_version": ALGORITHM_VERSION,
                "detector_version": DETECTOR_VERSION,
                "plant_model_version": PLANT_MODEL_VERSION,
                "evaluator_version": EVALUATOR_VERSION,
                "descriptor_version": DESCRIPTOR_VERSION,
                "seed": cfg["seed"],
                "config_digest": _config_digest(cfg),
                "evaluator": "builtin",
            },
            "descriptor": {
                "id": descriptor.get("id") if descriptor else None,
                "sha256": desc_sha,
                "completeness": comp,
                "source": descriptor_source,
            },
            "sessions": {
                "count": len(sessions),
                "valid": n_valid,
                "items": [_session_summary(s, roles[i], valid_info[i], None)
                          for i, s in enumerate(sessions)],
                "warnings": sorted(set(data_warnings)),
            },
            "verdict": "blocked",
            "criteria": {
                "P0_data": {"passed": False, "reasons": ["descriptor_level_L0"]},
            },
            "blocked_reasons": ["descriptor_level_L0_missing:" + ",".join(comp["missing_l1"])],
        }
        return _finalize_report(report, cfg)

    plant = plantmod.derive_plant(descriptor, cfg=cfg)
    if not plant.get("valid"):
        report = {
            "schema_version": SCHEMA_VERSION,
            "meta": {
                "algorithm_version": ALGORITHM_VERSION,
                "detector_version": DETECTOR_VERSION,
                "plant_model_version": PLANT_MODEL_VERSION,
                "evaluator_version": EVALUATOR_VERSION,
                "descriptor_version": DESCRIPTOR_VERSION,
                "seed": cfg["seed"],
                "config_digest": _config_digest(cfg),
            },
            "descriptor": {"id": descriptor.get("id"), "sha256": desc_sha,
                           "completeness": comp, "source": descriptor_source},
            "sessions": {"count": len(sessions), "valid": n_valid, "items": [],
                         "warnings": sorted(set(data_warnings))},
            "plant": plant,
            "verdict": "blocked",
            "criteria": {"P0_data": {"passed": False,
                                     "reasons": ["plant_not_derivable:" + plant.get("reason", "")]}},
            "blocked_reasons": ["plant_not_derivable:" + str(plant.get("reason"))],
        }
        return _finalize_report(report, cfg)

    # Metrics per role
    train_m, train_sessions = _collect_role_metrics(sessions, roles, valid_info, descriptor,
                                                    profile_base, cfg, {"train"})
    val_m, val_sessions = _collect_role_metrics(sessions, roles, valid_info, descriptor,
                                                profile_base, cfg, {"validation"})
    hold_m, hold_sessions = _collect_role_metrics(sessions, roles, valid_info, descriptor,
                                                  profile_base, cfg, {"holdout"})
    base_summary = met.metric_summary(train_m)
    val_summary = met.metric_summary(val_m)
    hold_summary = met.metric_summary(hold_m)

    # cross-check descriptor vs measured logs (train+all valid for picked metrics)
    all_valid_metrics = met.combine_metrics(
        [p["metrics"] for p in train_sessions + val_sessions + hold_sessions], cfg)
    cross = plantmod.cross_check_plant(plant, all_valid_metrics, cfg)
    conservative = bool(cross["conservative"]) or comp["level"] == "L1" or bool(
        comp.get("auto_flags"))
    if cross["conflicts"]:
        data_warnings.extend(c["code"] for c in cross["conflicts"])

    # scenarios for deterministic evaluation
    scenario_val = _make_scenarios(sessions, roles, valid_info, "validation", cfg)
    scenario_hold = _make_scenarios(sessions, roles, valid_info, "holdout", cfg)
    train_raw = [s for s, r, v in zip(sessions, roles, valid_info)
                 if v["valid"] and r == "train"]
    calibration = _calibrate_evaluator(train_raw, profile_base, plant, cfg)
    authority = _scenario_authority(
        next((s for s, r, v in zip(sessions, roles, valid_info)
              if r == "validation" and v["valid"]), sessions[0] if sessions else {}), plant, cfg)
    # Research §5.7: baseline = aggregate(train); deficits are measured on
    # validation (fall back to train only if validation metrics are missing).
    deficits = _deficits(val_summary if val_summary.get("available") else base_summary,
                         plant, authority, cfg,
                         metrics=val_m if val_m.get("available") else train_m)
    family_order = _order_families(deficits, cfg)

    # Evaluator baseline (theta0) on validation and holdout scenarios
    eval_base_val = _eval_profile(profile_base, descriptor, plant, scenario_val, cfg)
    eval_base_hold = _eval_profile(profile_base, descriptor, plant, scenario_hold, cfg)
    sim_base_val_sum = eval_base_val["summary"]
    sim_base_hold_sum = eval_base_hold["summary"]

    # Model/log consistency check (only when log validation summary available)
    model_log_mismatch = _model_log_mismatch(val_summary, sim_base_val_sum) if val_summary.get("available") else ["no_validation_metrics"]

    # P0 data/provenance checks
    p0_reasons = []
    if comp["level"] == "L0":
        p0_reasons.append("descriptor_level_L0")
    if n_valid < cfg["constraints"]["min_sessions"]:
        p0_reasons.append(f"valid_sessions<{cfg['constraints']['min_sessions']}")
    for role in ("train", "validation", "holdout"):
        if role not in roles_present:
            p0_reasons.append(f"missing_role:{role}")
    if not train_m.get("available") or not val_m.get("available") or not hold_m.get("available"):
        p0_reasons.append("role_metrics_unavailable")

    # Search (coordinate descent over enabled families/params)
    search_result = run_search(profile_base, descriptor, plant, scenario_val, cfg,
                               eval_base_val, deficits, family_order, conservative)
    best_profile = search_result["best_profile"]
    best_val = search_result["best_eval"]
    best_summary = best_val["summary"] if best_val else met.metric_summary({})
    j_base_val = _j_total(sim_base_val_sum, sim_base_val_sum, profile_base, profile_base,
                          plant, cfg)
    j_best_val = _j_total(best_summary, sim_base_val_sum, best_profile, profile_base,
                          plant, cfg) if best_val and best_val.get("available") else {"value": None, "terms": {}, "regularization": 0.0}
    val_fails = check_constraints(best_summary, sim_base_val_sum, plant, cfg) if best_val and best_val.get("available") else [{"code": "H11_candidate_unavailable"}]

    # Holdout evaluation of best candidate
    hold_eval = _eval_profile(best_profile, descriptor, plant, scenario_hold, cfg)
    hold_cand_summary = hold_eval["summary"]
    j_base_hold = _j_total(sim_base_hold_sum, sim_base_hold_sum, profile_base, profile_base,
                           plant, cfg)
    j_best_hold = _j_total(hold_cand_summary, sim_base_hold_sum, best_profile, profile_base,
                           plant, cfg) if hold_eval.get("available") else {"value": None, "terms": {}, "regularization": 0.0}
    hold_fails = check_constraints(hold_cand_summary, sim_base_hold_sum, plant, cfg) if hold_eval.get("available") else [{"code": "H11_holdout_unavailable"}]

    # Generalization over deterministic descriptor perturbations
    generalization = {"perturbations": [], "passed": False, "reasons": ["not_evaluated"]}
    if best_val and best_val.get("available") and p0_reasons == [] and not model_log_mismatch:
        generalization = _generalization(descriptor, profile_base, best_profile,
                                         scenario_val, scenario_hold, cfg)

    # Criteria
    p1_ok = True
    p1_reasons = []
    delta = cfg["pass"]["delta_improve"]
    low_sample_val = bool(best_summary.get("low_sample")) and (
        float(best_summary.get("step_os_pct", 0.0)) == 0.0 or bool(val_summary.get("low_sample")))
    # cheap summary: low_sample is flagged in metric_summary if both step and release low
    low_sample_val = bool(val_summary.get("low_sample"))
    low_sample_hold = bool(hold_summary.get("low_sample")) or bool(hold_cand_summary.get("low_sample"))
    p3_reasons = []
    if j_best_val["value"] is None or j_base_val["value"] is None:
        p3_reasons.append("j_unavailable")
    elif float(j_base_val["value"]) <= 0 or float(j_best_val["value"]) > (1.0 - delta) * float(j_base_val["value"]) + 1e-12:
        p3_reasons.append("j_improvement_insufficient")
    if low_sample_val:
        p3_reasons.append("low_sample")
    p4_reasons = []
    if not hold_eval.get("available"):
        p4_reasons.append("holdout_unavailable")
    else:
        fac = float(cfg["pass"].get("holdout_j_factor", 1.0))
        if j_best_hold["value"] is None or j_base_hold["value"] is None:
            p4_reasons.append("j_holdout_unavailable")
        elif float(j_best_hold["value"]) > fac * float(j_base_hold["value"]) + 1e-9:
            p4_reasons.append("holdout_j_worse")
        if low_sample_hold:
            p4_reasons.append("holdout_low_sample")
    p5_ok = bool(generalization.get("passed")) and not generalization.get("reasons")
    p5_reasons = list(generalization.get("reasons", []))

    criteria = {
        "P0_data": {
            "passed": not p0_reasons,
            "reasons": p0_reasons,
            "descriptor_level": comp["level"],
            "valid_sessions": n_valid,
            "roles_present": sorted(x for x in roles_present if x),
            "conflicts": cross["conflicts"],
            "conservative_mode": conservative,
        },
        "P1_tool_determinism": {"passed": p1_ok, "reasons": p1_reasons,
                                "algorithm_version": ALGORITHM_VERSION,
                                "detector_version": DETECTOR_VERSION},
        "P2_hard_constraints": {
            "passed": bool(best_val and best_val.get("available") and not val_fails and not hold_fails),
            "validation_fails": val_fails,
            "holdout_fails": hold_fails,
        },
        "P3_improvement": {
            "passed": not p3_reasons and not val_fails,
            "reasons": sorted(set(p3_reasons + (["hard_fail"] if val_fails else []))),
            "j_baseline_val": j_base_val["value"],
            "j_candidate_val": j_best_val["value"],
            "delta_required": delta,
        },
        "P4_holdout": {
            "passed": not p4_reasons and not hold_fails,
            "reasons": sorted(set(p4_reasons + (["hard_fail"] if hold_fails else []))),
            "j_baseline_holdout": j_base_hold["value"],
            "j_candidate_holdout": j_best_hold["value"],
        },
        "P5_generalization": {
            "passed": p5_ok,
            "reasons": p5_reasons,
        },
        "P6_integration": {"passed": None, "status": "pending_T-224",
                           "note": "fc_parity.c / fc_parity_bf_defaults.h sync is T-224"},
    }

    # Verdict
    blocked_reasons = list(p0_reasons)
    if comp["level"] == "L0":
        blocked_reasons.append("descriptor_level_L0")
    physically_limited = False
    physical_evidence = {}
    if not blocked_reasons and not model_log_mismatch and not val_fails and not hold_fails \
            and not cross["conflicts"]:
        top_sat = float(val_summary.get("top_sat_high_frac", 0.0) or 0.0)
        auth_ratio = float(authority.get("max_ratio", 0.0) or 0.0)
        if top_sat >= 0.80 and auth_ratio >= 1.0 and "j_improvement_insufficient" in p3_reasons:
            physically_limited = True
            physical_evidence = {"top_sat_high_frac": top_sat, "authority_ratio": auth_ratio}
    verdict = "inconclusive"
    if blocked_reasons:
        verdict = "blocked"
    elif model_log_mismatch:
        verdict = "inconclusive"
    elif physically_limited:
        verdict = "physically_limited"
    elif (criteria["P0_data"]["passed"] and criteria["P1_tool_determinism"]["passed"]
          and criteria["P2_hard_constraints"]["passed"] and criteria["P3_improvement"]["passed"]
          and criteria["P4_holdout"]["passed"] and criteria["P5_generalization"]["passed"]):
        verdict = "PASS"
    # conflicts make PASS impossible (conservative unresolved)
    if verdict == "PASS" and cross["conflicts"]:
        verdict = "inconclusive"

    report = {
        "schema_version": SCHEMA_VERSION,
        "meta": {
            "algorithm_version": ALGORITHM_VERSION,
            "detector_version": DETECTOR_VERSION,
            "plant_model_version": PLANT_MODEL_VERSION,
            "evaluator_version": EVALUATOR_VERSION,
            "descriptor_version": DESCRIPTOR_VERSION,
            "logio_version": LOGIO_VERSION,
            "seed": cfg["seed"],
            "config_digest": _config_digest(cfg),
            "evaluator": "builtin",
            "conservative_mode": conservative,
            "model_log_mismatch": model_log_mismatch,
        },
        "descriptor": {
            "id": descriptor.get("id"),
            "label_class": descriptor.get("class"),
            "label_name": descriptor.get("name"),
            "sha256": desc_sha,
            "source": descriptor_source,
            "completeness": comp,
        },
        "profile": {
            "baseline": _public_profile(profile_base),
            "source": profile_source,
        },
        "plant": plant,
        "sessions": {
            "count": len(sessions),
            "valid": n_valid,
            "items": [_session_summary(sessions[i], roles[i], valid_info[i],
                                       None) for i in range(len(sessions))],
            "warnings": sorted(set(data_warnings)),
            "roles": {"train": len(train_sessions), "validation": len(val_sessions),
                      "holdout": len(hold_sessions)},
        },
        "baseline": {
            "train": _compact_metrics(train_m),
            "validation": _compact_metrics(val_m),
            "holdout": _compact_metrics(hold_m),
            "validation_summary": val_summary,
            "authority": authority,
        },
        "calibration": calibration,
        "validation_windows": [
            {"start_s": w.get("window_start_s"), "end_s": w.get("window_end_s")}
            for w in (scenario_val if isinstance(scenario_val, list) else [scenario_val])
            if isinstance(w, dict) and "window_start_s" in w
        ],
        "deficits": deficits,
        "family_order": family_order,
        "constraints": {
            "descriptor_conflicts": cross["conflicts"],
            "conservative_mode": conservative,
            "hard_constraint_profile": {
                "overflow_new_max": cfg["constraints"]["overflow_new_max"],
                "iterm_near_limit_max_frac": cfg["constraints"]["iterm_near_limit_max_frac"],
                "pid_sum_near_limit_max_frac": cfg["constraints"]["pid_sum_near_limit_max_frac"],
                "current_peak_factor": cfg["constraints"]["current_peak_factor"],
                "sag_factor": cfg["constraints"]["sag_factor"],
                "top_sat_growth_max": cfg["constraints"]["top_sat_growth_max"],
                "tracking_corr_drop_max": cfg["constraints"]["tracking_corr_drop_max"],
                "hf_rms_growth_db": cfg["constraints"]["hf_rms_growth_db"],
            },
        },
        "search": {
            "method": "coordinate_descent",
            "budget": cfg["search"]["max_evals"],
            "evaluations": search_result["evaluations"],
            "accepted_steps": search_result["accepted_steps"],
            "candidate_profile": _public_profile(best_profile),
            "delta_parameters": _profile_diff(profile_base, best_profile),
            "j_baseline_val": j_base_val,
            "j_candidate_val": j_best_val,
            "validation_fails": val_fails,
            "holdout_fails": hold_fails,
            "candidate_metrics_validation": best_summary,
            "candidate_metrics_holdout": hold_cand_summary,
            "evaluation_source": best_val.get("evaluation_source") if best_val else None,
        },
        "generalization": generalization,
        "criteria": criteria,
        "verdict": verdict,
        "verdict_reasons": sorted(set(
            blocked_reasons
            + p3_reasons + p4_reasons + p5_reasons
            + (["model_log_mismatch"] if model_log_mismatch else [])
            + (["descriptor_conflict_unresolved"] if cross["conflicts"] else [])
            + (["hard_constraints_failed"] if (val_fails or hold_fails) else [])
            + (["physically_limited"] if physically_limited else [])
        )),
        "provenance": {
            "descriptor_sha256": desc_sha,
            "profile_source": profile_source,
            "session_source": session_source,
            "profile_header_check": profile_header,
            "synthetic": bool(any(str(s.get("meta", {}).get("synthetic", "")).lower() in ("true", "1", "yes")
                                  for s in sessions)),
            "sessions_manifest": [
                {
                    "id": s["id"],
                    "meta_sha256": _hash_json(s.get("meta", {})),
                    "manifest_sha256": _hash_json(s.get("manifest", {})),
                }
                for s in sessions
            ],
        },
    }
    return _finalize_report(report, cfg)


def _public_profile(p: dict) -> dict:
    out = copy.deepcopy(p)
    out.pop("_source", None)
    return out


def _compact_metrics(m: dict) -> dict:
    if not m or not m.get("available"):
        return {"available": False}
    return {
        "available": True,
        "n_sessions": m.get("n_sessions"),
        "clean_rows": m.get("clean_rows"),
        "duration_s": m.get("duration_s"),
        "fs_hz": m.get("fs_hz"),
        "step": m.get("step"),
        "release": m.get("release"),
        "tracking": m.get("tracking"),
        "saturation": m.get("saturation"),
        "iterm": m.get("iterm"),
        "pidsum": m.get("pidsum"),
        "battery": m.get("battery"),
        "psd": m.get("psd"),
        "overflow": m.get("overflow"),
        "anomalies": m.get("anomalies"),
        "summary": met.metric_summary(m),
    }


def _model_log_mismatch(log_summary: dict, sim_summary: dict) -> list[str]:
    reasons = []
    if not log_summary.get("available") or not sim_summary.get("available"):
        return ["metrics_unavailable"]
    # compare key metrics with generous physical tolerance
    for key, abs_tol, rel_tol in (
            ("step_os_pct", 30.0, 2.0),
            ("rebound_ratio_pct", 35.0, 3.0),
            ("tracking_rms_dps", 40.0, 3.0),
            ("noise_hf_rms_dps", 40.0, 4.0)):
        lv = log_summary.get(key)
        sv = sim_summary.get(key)
        if lv is None or sv is None:
            continue
        lv, sv = float(lv), float(sv)
        if abs(lv - sv) > max(abs_tol, rel_tol * max(abs(lv), 1.0)):
            reasons.append(f"mismatch:{key}")
    lc = log_summary.get("current_peak_a")
    sc = sim_summary.get("current_peak_a")
    if lc is not None and sc is not None and lc > 1e-6:
        if sc / lc > 3.0 or lc / max(sc, 1e-9) > 3.0:
            reasons.append("mismatch:current_peak_a")
    return reasons


def _hash_json(obj) -> str:
    blob = json.dumps(obj, sort_keys=True, ensure_ascii=False, separators=(",", ":"))
    return hashlib.sha256(blob.encode("utf-8")).hexdigest()[:16]


def _config_digest(cfg: dict) -> str:
    return _hash_json(cfg)


def run_search(profile_base: dict, descriptor: dict, plant: dict, scenario: dict,
               cfg: dict, eval_base: dict, deficits: dict, family_order: list[str],
               conservative: bool) -> dict:
    """Deterministic coordinate descent over configured families/params."""
    max_evals = int(cfg["search"]["max_evals"])
    evals = 0
    accepted_steps: list[dict] = []
    current_profile = copy.deepcopy(profile_base)
    current_eval = eval_base
    current_j = _j_total(current_eval["summary"], eval_base["summary"],
                         current_profile, profile_base, plant, cfg)["value"]
    base_summary = eval_base["summary"]
    base_fails = check_constraints(base_summary, base_summary, plant, cfg)
    history = []
    if not current_eval.get("available"):
        return {"best_profile": current_profile, "best_eval": current_eval,
                "evaluations": 0, "accepted_steps": [], "history": history}
    # Ordered (family, spec) list respecting family triggers; bounds are always
    # relative to the baseline profile theta0 (never drift across passes).
    param_seq: list[tuple[str, dict]] = []
    for family in family_order:
        if not _check_family_trigger(family, deficits, cfg):
            continue
        for spec in cfgmod.SEARCH_PARAMS:
            if spec["family"] == family:
                param_seq.append((family, spec))
    coarse = bool(cfg["search"].get("coarse_at_bound", True))

    def try_target(family: str, spec: dict, target: float) -> tuple[bool, dict | None]:
        nonlocal evals, current_profile, current_eval, current_j
        if evals >= max_evals:
            return False, None
        old_val = _get_param(current_profile, spec["name"])
        if abs(target - old_val) < 1e-9:
            return False, None
        cand_profile = _set_param(current_profile, spec["name"], target)
        cand_eval = _eval_profile(cand_profile, descriptor, plant, scenario, cfg)
        evals += 1
        if not cand_eval.get("available"):
            return False, None
        fails = check_constraints(cand_eval["summary"], base_summary, plant, cfg)
        j = _j_total(cand_eval["summary"], base_summary, cand_profile, profile_base,
                     plant, cfg)["value"]
        feasible = _fails_acceptable(fails, base_fails)
        history.append({
            "param": spec["name"], "value": _r(target), "family": family,
            "j": j, "feasible": feasible, "hard_fails": [f["code"] for f in fails],
        })
        if feasible and j is not None and current_j is not None and j < current_j - 1e-9:
            current_profile = cand_profile
            current_eval = cand_eval
            current_j = j
            accepted_steps.append({
                "family": family, "param": spec["name"],
                "from": _r(old_val), "to": _r(target), "j": _r(j),
            })
            return True, {"j": j}
        return False, None

    if coarse:
        # Coarse coordinate pass: test the +/- bound of each parameter once
        # (first direction that improves is accepted).  Guarantees coverage of
        # every enabled parameter/family within the <=40 evaluation budget.
        for family, spec in param_seq:
            if evals >= max_evals:
                break
            step, lo, hi = _param_bounds(profile_base, spec, conservative, cfg)
            cur_val = _get_param(current_profile, spec["name"])
            targets = []
            for t in (hi, lo):
                if abs(t - cur_val) > 1e-9 and all(abs(t - x) > 1e-9 for x in targets):
                    targets.append(t)
            for t in targets:
                ok, _ = try_target(family, spec, t)
                if ok or evals >= max_evals:
                    break
    # Fine pass with remaining budget: local +-step line search around the
    # current values for parameters that did not use the whole bound range.
    for family, spec in param_seq:
        while evals < max_evals:
            step, lo, hi = _param_bounds(profile_base, spec, conservative, cfg)
            cur_val = _get_param(current_profile, spec["name"])
            moved = False
            for direction in (+1.0, -1.0):
                if evals >= max_evals:
                    break
                target = max(lo, min(hi, cur_val + direction * step))
                if abs(target - cur_val) < 1e-9:
                    continue
                ok, _ = try_target(family, spec, target)
                if ok:
                    moved = True
                    break
            if not moved:
                break
    return {"best_profile": current_profile, "best_eval": current_eval,
            "evaluations": evals, "accepted_steps": accepted_steps,
            "history": history}


def _finalize_report(report: dict, cfg: dict) -> dict:
    # canonical ordering / rounding: lists in provenance already sorted by session order
    out = _round_obj(report)
    out["report_sha256"] = hashlib.sha256(
        json.dumps(out, sort_keys=True, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    ).hexdigest()
    return out


def render_markdown(report: dict) -> str:
    """Human-readable report (Russian labels, deterministic, no timestamps)."""
    lines = []
    meta = report.get("meta", {})
    desc = report.get("descriptor", {})
    comp = desc.get("completeness", {})
    verdict = report.get("verdict", "?")
    lines.append("# Отчёт PID-тюнинга (pid_algorithm_v2)")
    lines.append("")
    lines.append(f"- Дескриптор: `{desc.get('id')}` (уровень полноты: **{comp.get('level')}**)")
    lines.append(f"- Алгоритм: `{meta.get('algorithm_version')}`, детекторы `{meta.get('detector_version')}`, "
                 f"модель `{meta.get('plant_model_version')}`")
    lines.append(f"- Seed: `{meta.get('seed')}`, консервативный режим: `{meta.get('conservative_mode')}`")
    lines.append(f"- Вердикт: **{verdict}**")
    if report.get("verdict_reasons"):
        lines.append("- Причины: " + ", ".join(f"`{r}`" for r in report["verdict_reasons"]))
    lines.append("")
    plant = report.get("plant") or {}
    if plant.get("valid"):
        lines.append("## Физический профиль (из дескриптора)")
        lines.append("")
        lines.append(f"- Масса: {plant.get('mass_total_kg')} кг, TWR: {plant.get('twr')}, "
                     f"T_max: {plant.get('thrust_total_n')} Н ({plant.get('thrust_source')})")
        lines.append(f"- α_max (roll/pitch/yaw): {plant.get('alpha_max_rad_s2')} рад/с²")
        lines.append(f"- Лимит тока: cont {plant.get('i_limit_cont_a')} А / burst {plant.get('i_limit_burst_a')} А")
        lines.append(f"- Просадка при лимите: {plant.get('sag_at_limit_v')} В; f_Nyq: {plant.get('f_nyq_hz')} Гц")
        if plant.get("warnings"):
            lines.append("- Предупреждения: " + ", ".join(plant["warnings"]))
        lines.append("")
    deficits = report.get("deficits") or {}
    if deficits:
        lines.append("## Дефициты собственного baseline")
        lines.append("")
        for k, v in sorted(deficits.items()):
            lines.append(f"- `{k}`: {v}")
        lines.append("")
        lines.append("Порядок семейств поиска: " + " → ".join(report.get("family_order") or []))
        lines.append("")
    val = report.get("baseline", {}).get("validation_summary") or {}
    if val.get("available"):
        lines.append("## Baseline (validation, логи)")
        lines.append("")
        lines.append(f"- step OS med: {val.get('step_os_pct')} %, rebound med: {val.get('rebound_ratio_pct')} %, "
                     f"tracking RMS: {val.get('tracking_rms_dps')} °/с")
        lines.append(f"- top_sat_high: {val.get('top_sat_high_frac')}, I near limit: {val.get('iterm_near_frac')}, "
                     f"PID-sum near limit: {val.get('pidsum_near_frac')}")
        lines.append(f"- Ibat peak: {val.get('current_peak_a')} А, sag p99: {val.get('sag_p99_v')} В; "
                     f"peak: {val.get('has_peak')} ({val.get('max_peak_ratio')})")
        lines.append("")
    search = report.get("search") or {}
    lines.append("## Поиск (coordinate descent)")
    lines.append("")
    lines.append(f"- Оценок: {search.get('evaluations')} / {search.get('budget')}; "
                 f"J baseline: {search.get('j_baseline_val', {}).get('value')}, "
                 f"J candidate: {search.get('j_candidate_val', {}).get('value')}")
    if search.get("delta_parameters"):
        lines.append("- Изменения параметров:")
        for k, v in sorted(search["delta_parameters"].items()):
            lines.append(f"  - `{k}`: {v['baseline']} → {v['candidate']} (Δ {v['delta']})")
    if search.get("validation_fails"):
        lines.append("- Hard-fail validation: " + ", ".join(f["code"] for f in search["validation_fails"]))
    if search.get("holdout_fails"):
        lines.append("- Hard-fail holdout: " + ", ".join(f["code"] for f in search["holdout_fails"]))
    lines.append("")
    gen = report.get("generalization") or {}
    if gen.get("perturbations"):
        lines.append("## Обобщение (возмущения дескриптора)")
        lines.append("")
        for p in gen["perturbations"]:
            if p.get("skipped"):
                lines.append(f"- `{p['perturbation']}`: пропущено ({p.get('reason')})")
            else:
                lines.append(f"- `{p['perturbation']}`: J {p.get('j_baseline')} → {p.get('j_candidate')}, "
                             f"hard_fails={len(p.get('hard_fails') or [])}, passed={p.get('passed')}")
        lines.append("")
    crit = report.get("criteria") or {}
    if crit:
        lines.append("## Критерии приёмки")
        lines.append("")
        for name, c in crit.items():
            st = c.get("passed")
            st_s = "PASS" if st is True else ("FAIL" if st is False else str(c.get("status", st)))
            lines.append(f"- **{name}**: {st_s}" + (
                f" ({', '.join(str(r) for r in c.get('reasons', []))})" if c.get("reasons") else ""))
        lines.append("")
    lines.append("## Ограничения")
    lines.append("")
    lines.append("- Оценка кандидатов выполняется детерминированной offline-моделью по дескриптору; "
                 "приёмка коэффициентов T-224/T-225 требует свежих реальных BF 4.5.1 логов.")
    lines.append("- Детекторы/пороги — версионированные параметры алгоритма, не классовые константы.")
    lines.append("")
    return "\n".join(lines)


def run_ab(descriptor: dict, sessions: list[dict], profile_a: dict, profile_b: dict,
           cfg: dict | None = None) -> dict:
    """Deterministic A/B protocol: compare two profiles on the same scenarios."""
    cfg = cfg or cfgmod.default_config()
    comp = descm.completeness(descriptor)
    if comp["level"] == "L0":
        return _round_obj({
            "schema_version": "pid_ab_v2",
            "meta": _meta_block(cfg),
            "descriptor": {"id": descriptor.get("id"), "completeness": comp},
            "verdict": "blocked",
            "reasons": ["descriptor_level_L0"],
        })
    plant = plantmod.derive_plant(descriptor, cfg=cfg)
    valid_info = [_validate_session(s, cfg) for s in sessions]
    roles, _ = _assign_roles(sessions, valid_info)
    scenario_val = _make_scenarios(sessions, roles, valid_info, "validation", cfg)
    scenario_hold = _make_scenarios(sessions, roles, valid_info, "holdout", cfg)
    ev_a_val = _eval_profile(profile_a, descriptor, plant, scenario_val, cfg)
    ev_b_val = _eval_profile(profile_b, descriptor, plant, scenario_val, cfg)
    ev_a_hold = _eval_profile(profile_a, descriptor, plant, scenario_hold, cfg)
    ev_b_hold = _eval_profile(profile_b, descriptor, plant, scenario_hold, cfg)
    if not (ev_a_val.get("available") and ev_b_val.get("available")):
        return _round_obj({
            "schema_version": "pid_ab_v2",
            "meta": _meta_block(cfg),
            "descriptor": {"id": descriptor.get("id"), "completeness": comp},
            "verdict": "blocked",
            "reasons": ["evaluation_unavailable"],
        })
    j_a = _j_total(ev_a_val["summary"], ev_a_val["summary"], profile_a, profile_a, plant, cfg)
    j_b = _j_total(ev_b_val["summary"], ev_b_val["summary"], profile_b, profile_b, plant, cfg)
    fails_b_val = check_constraints(ev_b_val["summary"], ev_a_val["summary"], plant, cfg)
    fails_b_hold = check_constraints(ev_b_hold["summary"], ev_a_hold["summary"], plant, cfg)
    j_b_hold = _j_total(ev_b_hold["summary"], ev_a_hold["summary"], profile_b, profile_a, plant, cfg)
    better = float(j_b["value"]) < float(j_a["value"]) - 1e-9
    verdict = "PASS" if (better and not fails_b_val and not fails_b_hold) else "inconclusive"
    return _round_obj({
        "schema_version": "pid_ab_v2",
        "meta": _meta_block(cfg),
        "descriptor": {"id": descriptor.get("id"), "completeness": comp},
        "plant": plant,
        "profiles": {"A": _public_profile(profile_a), "B": _public_profile(profile_b)},
        "validation": {
            "A": {"j": j_a, "summary": ev_a_val["summary"]},
            "B": {"j": j_b, "summary": ev_b_val["summary"]},
            "hard_fails": fails_b_val,
        },
        "holdout": {
            "A": ev_a_hold["summary"],
            "B": {"j": j_b_hold, "summary": ev_b_hold["summary"]},
            "hard_fails": fails_b_hold,
        },
        "verdict": verdict,
        "reasons": (["improvement_insufficient"] if not better else [])
                   + (["hard_constraints_failed"] if (fails_b_val or fails_b_hold) else []),
    })


def _meta_block(cfg: dict) -> dict:
    return {
        "algorithm_version": ALGORITHM_VERSION,
        "detector_version": DETECTOR_VERSION,
        "plant_model_version": PLANT_MODEL_VERSION,
        "evaluator_version": EVALUATOR_VERSION,
        "descriptor_version": DESCRIPTOR_VERSION,
        "seed": cfg["seed"],
        "config_digest": _config_digest(cfg),
    }


def write_outputs(report: dict, json_path: str | Path | None = None,
                  md_path: str | Path | None = None) -> list[str]:
    written = []
    if json_path is not None:
        p = Path(json_path)
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(canonical_json(report), encoding="utf-8")
        written.append(str(p))
    if md_path is not None:
        p = Path(md_path)
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(render_markdown(report), encoding="utf-8")
        written.append(str(p))
    return written
