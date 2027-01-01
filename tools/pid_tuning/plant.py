# SPDX-License-Identifier: MIT
"""Physical profile derivation from ``drone_descriptor_v1`` (algorithm v2).

Everything is computed from the descriptor and (optionally) the logs' own
measured baseline.  No drone-class tables are used.  Estimated values are
marked with provenance ``measured|derived|estimated|fallback`` so that the
pipeline can switch to conservative mode for L1/estimated descriptors.
"""
from __future__ import annotations

import math

from . import PLANT_MODEL_VERSION

RHO_AIR = 1.225
GRAVITY = 9.80665


def _num(v, default=None):
    try:
        if v is None or isinstance(v, bool):
            return default
        f = float(v)
        return f if math.isfinite(f) else default
    except (TypeError, ValueError):
        return default


def _ocv_max_cell(battery: dict) -> tuple[float, str]:
    ocv = battery.get("ocv_v")
    if isinstance(ocv, list):
        vals = [_num(x) for x in ocv]
        vals = [v for v in vals if v is not None and v > 0]
        if vals:
            return max(vals), "descriptor.ocv_v"
    chem = str(battery.get("chemistry") or "").lower()
    if chem in ("lipo", "liion", "liion_hv"):
        return (4.2 if chem != "liion_hv" else 4.35), "chemistry_default"
    if chem == "lihv":
        return 4.35, "chemistry_default"
    return 4.2, "fallback_default"


def _ocv_at_soc(battery: dict, soc: float) -> float:
    ocv = battery.get("ocv_v")
    if isinstance(ocv, list):
        vals = [_num(x) for x in ocv]
        vals = [v for v in vals if v is not None and v > 0]
        if len(vals) >= 2:
            s = max(0.0, min(1.0, soc))
            pos = s * (len(vals) - 1)
            lo = int(math.floor(pos))
            hi = min(len(vals) - 1, lo + 1)
            a = pos - lo
            return vals[lo] * (1 - a) + vals[hi] * a
    vmax, _ = _ocv_max_cell(battery)
    return vmax * max(0.0, min(1.0, soc))


def derive_plant(descriptor: dict, *, cfg: dict | None = None) -> dict:
    """Derive physical limits/plant parameters from a descriptor."""
    desc = descriptor or {}
    warnings: list[str] = []
    provenance: dict[str, str] = {}
    motor_count = int(_num(desc.get("motor_count"), 0) or 0)
    if motor_count <= 0 and isinstance(desc.get("motors"), list):
        motor_count = len(desc["motors"])
    mass_dry = _num(desc.get("mass_dry_kg"))
    bat_d = desc.get("battery") if isinstance(desc.get("battery"), dict) else {}
    bat_mass = _num(desc.get("battery_mass_kg"), _num(bat_d.get("mass_kg")))
    if mass_dry is None or bat_mass is None or motor_count <= 0:
        return {
            "valid": False,
            "version": PLANT_MODEL_VERSION,
            "reason": "incomplete_descriptor",
            "warnings": ["missing_mass_or_motors"],
            "provenance": provenance,
        }
    m_total = mass_dry + bat_mass
    W = m_total * GRAVITY
    motors = desc.get("motors") if isinstance(desc.get("motors"), list) else []
    props = desc.get("props") if isinstance(desc.get("props"), list) else []
    if not motors or not props:
        return {
            "valid": False,
            "version": PLANT_MODEL_VERSION,
            "reason": "incomplete_descriptor",
            "warnings": ["missing_motor_or_prop"],
            "provenance": provenance,
        }
    m0 = motors[0] if isinstance(motors[0], dict) else {}
    p0 = props[0] if isinstance(props[0], dict) else {}
    kv = _num(m0.get("kv"))
    if kv is None or kv <= 0:
        return {
            "valid": False,
            "version": PLANT_MODEL_VERSION,
            "reason": "incomplete_descriptor",
            "warnings": ["missing_motor_kv"],
            "provenance": provenance,
        }
    predicted_estimate = False

    # --- geometry / inertia ---
    D = _num(p0.get("diameter_m"))
    if D is None or D <= 0:
        return {
            "valid": False,
            "version": PLANT_MODEL_VERSION,
            "reason": "incomplete_descriptor",
            "warnings": ["missing_prop_diameter"],
            "provenance": provenance,
        }
    prop_radius = _num(desc.get("prop_radius_m"), D / 2.0)
    arm_len = _num(desc.get("arm_len_m"))
    if arm_len is None or arm_len <= 0:
        arm_len = 1.8 * prop_radius
        warnings.append("arm_len_estimated")
        predicted_estimate = True
    arm_pos = desc.get("arm_pos_m")
    if isinstance(arm_pos, list) and len(arm_pos) >= motor_count and all(
            isinstance(r, list) and len(r) >= 2 for r in arm_pos[:motor_count]):
        ys = [abs(_num(r[1], 0.0)) for r in arm_pos[:motor_count]]
        xs = [abs(_num(r[0], 0.0)) for r in arm_pos[:motor_count]]
        lever_roll_sum = sum(ys) / 2.0
        lever_pitch_sum = sum(xs) / 2.0
        provenance["arm_pos_m"] = "descriptor"
    else:
        lever = arm_len / math.sqrt(2.0)
        lever_roll_sum = motor_count * lever / 2.0
        lever_pitch_sum = lever_roll_sum
        warnings.append("arm_pos_estimated_from_arm_len")
        predicted_estimate = True
        provenance["arm_pos_m"] = "estimated"

    inertia = desc.get("inertia_kgm2")
    inertia_source = str(desc.get("inertia_source") or "estimated")
    if isinstance(inertia, list) and len(inertia) == 3 and all(
            (_num(x) or 0) > 0 for x in inertia):
        Ixx, Iyy, Izz = (_num(x) for x in inertia)
        provenance["inertia_kgm2"] = inertia_source if inertia_source in ("measured", "derived", "estimate", "estimated") else "descriptor"
        if inertia_source in ("estimate", "estimated", "class_estimate"):
            predicted_estimate = True
    else:
        lever = arm_len / math.sqrt(2.0)
        Ixy = 0.65 * m_total * lever * lever
        Ixx = Iyy = Ixy
        Izz = 1.7 * Ixy
        warnings.append("inertia_estimated_from_mass_geometry")
        predicted_estimate = True
        provenance["inertia_kgm2"] = "estimated"
    I_vec = [Ixx, Iyy, Izz]

    # --- battery ---
    S = int(_num(bat_d.get("cells_series"), 0) or 0)
    P = int(_num(bat_d.get("cells_parallel"), 0) or 0)
    cap = _num(bat_d.get("cap_ah_cell"))
    c_max = _num(bat_d.get("c_rate_max"))
    c_burst = _num(bat_d.get("c_rate_burst"), c_max)
    r0 = _num(bat_d.get("r0_ohm"))
    r1 = _num(bat_d.get("r1_ohm"), 0.0)
    r2 = _num(bat_d.get("r2_ohm"), 0.0)
    r_harness = _num(bat_d.get("r_harness_ohm"), 0.0)
    if S <= 0 or P <= 0 or cap is None or c_max is None or r0 is None:
        return {
            "valid": False,
            "version": PLANT_MODEL_VERSION,
            "reason": "incomplete_descriptor",
            "warnings": ["missing_battery_fields"],
            "provenance": provenance,
        }
    # r0/r1/r2 are per-cell (include/mt_api/core_powertrain.h); pack resistance
    # is (S/P)*r_cell + r_harness (pt_battery.c pt_battery_r0_pack).
    pack_factor = float(S) / float(P)
    r_total = max(1e-6, pack_factor * r0 + r_harness)
    r_transient = max(1e-6, pack_factor * (r0 + r1 + r2) + r_harness)
    # Effective pack resistance for 0.2-1 s sag pulses: midway between DC r0
    # and the fast transient r0+r1+r2 (first-order RC branch midpoint). Used
    # for the descriptor-vs-log sag cross-check.
    r_dynamic = max(1e-6, r_total + 0.5 * (r_transient - r_total))
    i_cont_batt = c_max * cap * P
    i_burst_batt = c_burst * cap * P
    esc_limit = _num(desc.get("esc_current_limit_a"))
    if esc_limit is None or esc_limit <= 0:
        return {
            "valid": False,
            "version": PLANT_MODEL_VERSION,
            "reason": "incomplete_descriptor",
            "warnings": ["missing_esc_current_limit"],
            "provenance": provenance,
        }
    esc_total = esc_limit * motor_count
    i_limit_cont = min(i_cont_batt, esc_total)
    i_limit_burst = min(i_burst_batt, esc_total)
    override = _num(desc.get("current_limit_override_a"))
    if override is not None and override > 0:
        i_limit_cont = min(i_limit_cont, override)
        i_limit_burst = min(i_limit_burst, override)
    v_rest_cell, v_rest_src = _ocv_max_cell(bat_d)
    v_rest_pack = v_rest_cell * S
    v_min_cell = _num(bat_d.get("v_min_cell"))
    v_cutoff_cell = _num(bat_d.get("v_cutoff_cell"))
    sag_limit_v = None
    if v_min_cell is not None and v_min_cell > 0:
        sag_limit_v = max(0.0, (v_rest_cell - v_min_cell) * S)
    provenance["v_rest_v"] = v_rest_src
    provenance["r_total_ohm"] = "descriptor" if (r0 is not None) else "estimated"
    provenance["r_dynamic_ohm"] = "derived_first_order_rc_midpoint"

    # --- motor / prop model for T_max ---
    ct_list = p0.get("ct") if isinstance(p0.get("ct"), list) else None
    cp_list = p0.get("cp") if isinstance(p0.get("cp"), list) else None
    ct0 = _num(ct_list[0]) if ct_list else None
    cp0 = _num(cp_list[0]) if cp_list else None
    r_phase = _num(m0.get("r_phase_ohm"))
    kt = _num(m0.get("kt"))
    if kt is None or kt <= 0:
        kt = 9.549296585513721 / kv  # SI motor torque constant from kv [rpm/V]
        provenance["kt"] = "derived_from_kv"
    else:
        provenance["kt"] = "descriptor"
    thrust_measured = desc.get("thrust_measured_n")
    t_source = "model_ct_cp"
    t_ci_factor = 1.0
    t_total_n = None
    i_full_model_a = None
    if isinstance(thrust_measured, list) and thrust_measured:
        vals = [_num(x) for x in thrust_measured]
        vals = [v for v in vals if v is not None and v >= 0]
        if len(vals) == motor_count:
            t_total_n = sum(vals)
        elif len(vals) == 1:
            t_total_n = vals[0] * motor_count
        elif vals:
            t_total_n = max(vals) * motor_count
        if t_total_n is not None:
            t_source = "measured_thrust"
            provenance["thrust"] = "measured"
    if t_total_n is None:
        if r_phase is None or r_phase <= 0:
            r_phase = 0.08
            warnings.append("motor_r_phase_estimated_l1")
            provenance["r_phase_ohm"] = "estimated"
            predicted_estimate = True
        if ct0 is None or ct0 <= 0:
            ct0 = 0.14
            warnings.append("prop_ct_estimated_l1")
            provenance["prop_ct"] = "estimated"
            predicted_estimate = True
            t_source = "l1_conservative_fallback"
        if cp0 is None or cp0 <= 0:
            cp0 = 0.10
            warnings.append("prop_cp_estimated_l1")
            provenance["prop_cp"] = "estimated"
            predicted_estimate = True
            t_source = "l1_conservative_fallback"
        kv_rad = kv * 2.0 * math.pi / 60.0
        n_no_load = kv * v_rest_pack / 60.0
        if n_no_load <= 0:
            n_no_load = 1.0

        def current_of_n(n: float) -> float:
            # static prop torque Q = cp0 * rho * n^2 * D^5 / (2*pi)  [N*m]
            q = cp0 * RHO_AIR * (n ** 2) * (D ** 5) / (2.0 * math.pi)
            return max(0.0, q / kt)

        def f(n: float) -> float:
            i_m = current_of_n(n)
            # BLDC: two phases in series -> 2 * r_phase voltage drop
            v_motor = (2.0 * math.pi * n) / kv_rad + i_m * 2.0 * r_phase
            v_bus = v_rest_pack - motor_count * i_m * r_total
            return v_motor - v_bus

        lo, hi = 0.0, n_no_load
        flo, fhi = f(lo), f(hi)
        if flo > 0:
            n_sol = 0.0
        elif fhi < 0:
            n_sol = n_no_load
        else:
            for _ in range(60):
                mid = 0.5 * (lo + hi)
                fm = f(mid)
                if fm < 0:
                    lo = mid
                else:
                    hi = mid
            n_sol = 0.5 * (lo + hi)
        t_motor = ct0 * RHO_AIR * (n_sol ** 2) * (D ** 4)
        t_total_n = t_motor * motor_count
        i_full_model_a = current_of_n(n_sol) * motor_count
        if t_source == "l1_conservative_fallback":
            t_ci_factor = 0.5  # wide CI for estimated ct/cp
        provenance["thrust"] = "derived_model" if t_source == "model_ct_cp" else "estimated"
        if t_source == "model_ct_cp":
            predicted_estimate = True
    twr = t_total_n / W if W > 0 else 0.0
    disk_area_total = motor_count * math.pi * (D / 2.0) ** 2
    disk_loading = W / disk_area_total if disk_area_total > 0 else 0.0

    # --- angular authority ---
    t_motor_max = t_total_n / motor_count if motor_count else 0.0
    alpha_max_rp = [
        (t_motor_max * lever_roll_sum) / Ixx if Ixx > 0 else 0.0,
        (t_motor_max * lever_pitch_sum) / Iyy if Iyy > 0 else 0.0,
    ]
    # yaw reaction torque from prop drag coefficient
    nmax_rps = kv * v_rest_pack / 60.0
    q_max = cp0 * RHO_AIR * (nmax_rps ** 2) * (D ** 5) / (2.0 * math.pi) if cp0 else 0.0
    yaw_torque = (motor_count / 2.0) * q_max
    alpha_max_yaw = yaw_torque / Izz if Izz > 0 else 0.0
    alpha_max = [alpha_max_rp[0], alpha_max_rp[1], alpha_max_yaw]

    sample_rate = _num(desc.get("sample_rate_hz"), 0.0) or 0.0
    tick_rate = _num(desc.get("tick_rate_hz"), 0.0) or 0.0

    # model full-throttle current estimate (used by evaluator/current proxy)
    # I_total at max thrust estimate; if the model was skipped, use I_limit_burst.
    if i_full_model_a is None or i_full_model_a <= 0:
        i_full_model_a = i_limit_burst

    return {
        "valid": True,
        "version": PLANT_MODEL_VERSION,
        "mass_total_kg": round(m_total, 6),
        "weight_n": round(W, 6),
        "motor_count": motor_count,
        "thrust_total_n": round(t_total_n, 6),
        "thrust_source": t_source,
        "thrust_ci_factor": t_ci_factor,
        "twr": round(twr, 6),
        "disk_loading_n_m2": round(disk_loading, 6),
        "prop_diameter_m": D,
        "prop_radius_m": prop_radius,
        "arm_len_m": round(arm_len, 6),
        "inertia_kgm2": [round(x, 9) for x in I_vec],
        "alpha_max_rad_s2": [round(x, 6) for x in alpha_max],
        "arms": {"roll": round(arm_len, 6), "lever_sum_roll_m": round(lever_roll_sum, 6),
                 "lever_sum_pitch_m": round(lever_pitch_sum, 6)},
        "battery": {
            "chemistry": str(bat_d.get("chemistry") or ""),
            "cells_series": S,
            "cells_parallel": P,
            "cap_ah_cell": cap,
            "c_rate_max": c_max,
            "c_rate_burst": c_burst,
            "r_total_ohm": round(r_total, 9),
            "r_transient_ohm": round(r_transient, 9),
            "r_dynamic_ohm": round(r_dynamic, 9),
            "i_cont_battery_a": round(i_cont_batt, 6),
            "i_burst_battery_a": round(i_burst_batt, 6),
            "v_rest_pack_v": round(v_rest_pack, 6),
            "v_min_cell_v": v_min_cell,
            "v_cutoff_cell_v": v_cutoff_cell,
            "sag_limit_v": round(sag_limit_v, 6) if sag_limit_v is not None else None,
        },
        "i_limit_cont_a": round(i_limit_cont, 6),
        "i_limit_burst_a": round(i_limit_burst, 6),
        "esc_current_limit_a": esc_limit,
        "esc_total_limit_a": round(esc_total, 6),
        "i_full_model_a": round(i_full_model_a, 6),
        "sag_at_limit_v": round(i_limit_burst * r_total, 6),
        "sample_rate_hz": sample_rate,
        "tick_rate_hz": tick_rate,
        "f_nyq_hz": round(sample_rate / 2.0, 6),
        "f_loop_hz": tick_rate,
        "estimated_fields": bool(predicted_estimate),
        "warnings": sorted(set(warnings)),
        "provenance": provenance,
    }


def cross_check_plant(plant: dict, metrics: dict, cfg: dict) -> dict:
    """Cross-check descriptor-derived plant against measured log metrics.

    Measured log values take priority for measured quantities; a mismatch above
    the configured tolerance raises ``descriptor_conflict`` and switches the
    pipeline to conservative mode (report §4.4).
    """
    c = cfg["constraints"]
    conflicts: list[dict] = []
    if not plant.get("valid") or not metrics or not metrics.get("available"):
        return {"conflicts": conflicts, "conservative": bool(plant.get("estimated_fields"))}
    bat = metrics.get("battery", {})
    peak = bat.get("ibat_peak_a")
    if peak is not None and plant.get("i_limit_burst_a"):
        if peak > c["conflict_current_factor"] * plant["i_limit_burst_a"]:
            conflicts.append({
                "code": "descriptor_conflict_current",
                "measured": peak,
                "plant_limit": plant["i_limit_burst_a"],
            })
    sag = bat.get("sag_p99_v")
    i_ref = bat.get("ibat_p99_a")
    if i_ref is None:
        i_ref = peak
    if sag is not None and i_ref is not None and plant.get("battery", {}).get("r_dynamic_ohm"):
        # compare the 99th-percentile measured OCV-referenced sag with the
        # predicted dynamic IR drop at the 99th-percentile current, excluding
        # the hover current baseline.
        twr = float(plant.get("twr") or 1.0)
        hover_i = float(plant.get("i_full_model_a") or 0.0) / max(1.0, twr)
        if bat.get("sag_reference") == "ocv_soc":
            r_eff = float(plant["battery"]["r_dynamic_ohm"])
        else:
            # session-max referenced sag is a pure IR drop in synthetic/fallback
            # sessions (no OCV/SoC reference available): compare with DC r_total.
            r_eff = float(plant["battery"]["r_total_ohm"])
        pred = max(0.0, (float(i_ref) - hover_i) * r_eff)
        if pred <= 1e-9:
            pred = float(i_ref) * r_eff
        if pred > 1e-6 and sag > 0:
            ratio = sag / pred
            if ratio > c["conflict_sag_factor"] or ratio < 1.0 / c["conflict_sag_factor"]:
                conflicts.append({
                    "code": "descriptor_conflict_sag",
                    "measured_sag_v": sag,
                    "predicted_sag_v": round(pred, 6),
                    "ratio": round(ratio, 6),
                    "reference": bat.get("sag_reference"),
                })
    conservative = bool(conflicts) or bool(plant.get("estimated_fields"))
    return {"conflicts": conflicts, "conservative": conservative}
