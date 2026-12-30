# SPDX-License-Identifier: MIT
"""drone_descriptor_v1 loading, validation, completeness (L0/L1/L2) and preset bridge.

The descriptor describes the platform (mass/inertia, motors, props, battery,
ESC, frame/duct, sample/tick rate, sensors).  It never contains PID values and
its ``class``/``name`` fields are labels for reports only — the algorithm never
reads them for computations.

Completeness levels (report §4.4):
  L2 — full: L1 fields + inertia/geometry, motor R/L/kt, prop ct/cp/inertia,
       battery OCV/harness/thermal, optional thrust measurements.
  L1 — minimal: mass, motor_count, motor KV, prop D/pitch/blades, battery
       chemistry/S/P/cap/C-rate/r0, ESC limit, sample_rate/tick_rate.
  L0 — descriptor missing or incomplete for L1: pipeline returns ``blocked``.
"""
from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path

from . import DESCRIPTOR_VERSION

L1_REQUIRED = [
    "descriptor_version",
    "id",
    "mass_dry_kg",
    "battery_mass_kg",
    "motor_count",
    "motors",
    "props",
    "battery",
    "esc_current_limit_a",
    "sample_rate_hz",
    "tick_rate_hz",
]

L1_MOTOR_FIELDS = ["kv"]
L1_PROP_FIELDS = ["diameter_m", "pitch_m", "blades"]
L1_BATTERY_FIELDS = ["chemistry", "cells_series", "cells_parallel",
                     "cap_ah_cell", "c_rate_max", "r0_ohm"]

L2_EXTRA = [
    "inertia_kgm2",
    "arm_len_m",
    "drag_area_m2",
    "prop_radius_m",
    "max_speed_m_s",
    "max_rate_rad_s",
]

KNOWN_CHEMISTRIES = {"lipo", "liion", "lihv", "liion_hv", "nimh", "other"}


class DescriptorError(ValueError):
    """Descriptor file/schema error (bad JSON, wrong version, wrong types)."""


def _is_num(v) -> bool:
    return isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(float(v))


def _pos(v) -> bool:
    return _is_num(v) and float(v) > 0.0


def _nonneg(v) -> bool:
    return _is_num(v) and float(v) >= 0.0


def validate_descriptor(desc: dict, *, strict_version: bool = True) -> dict:
    """Validate structure/types and return a normalized warning list.

    Missing *required* fields are not an exception here: they reduce the
    completeness level (L1→L0) and are reported by ``completeness()``.
    """
    if not isinstance(desc, dict):
        raise DescriptorError("descriptor must be a JSON object")
    warnings: list[dict] = []
    if "descriptor_version" in desc:
        if desc["descriptor_version"] != DESCRIPTOR_VERSION:
            if strict_version:
                raise DescriptorError(
                    f"unsupported descriptor_version {desc['descriptor_version']!r} "
                    f"(expected {DESCRIPTOR_VERSION})")
            warnings.append({"code": "descriptor_version", "detail": str(desc.get("descriptor_version"))})
    for key in desc:
        if key not in _KNOWN_TOP:
            warnings.append({"code": "unknown_field", "detail": key})
    return {"warnings": warnings}


_KNOWN_TOP = {
    "descriptor_version", "id", "name", "class", "frame_type",
    "unvalidated_regime", "notes", "mass_dry_kg", "battery_mass_kg",
    "inertia_kgm2", "inertia_source", "arm_len_m", "arm_pos_m",
    "prop_radius_m", "body_radius_m", "body_half_len_m", "drag_area_m2",
    "duct", "max_speed_m_s", "max_rate_rad_s", "motor_count", "motors",
    "props", "battery", "esc_current_limit_a", "esc", "thrust_measured_n",
    "thrust_curve", "current_limit_override_a", "target_style",
    "sample_rate_hz", "tick_rate_hz", "telemetry", "extensions",
}


def load_descriptor(path: str | Path) -> dict:
    p = Path(path)
    try:
        raw = json.loads(p.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise DescriptorError(f"cannot read descriptor {p}: {exc}") from exc
    if not isinstance(raw, dict):
        raise DescriptorError(f"descriptor {p}: root must be an object")
    info = validate_descriptor(raw)
    out = dict(raw)
    out["_source_path"] = str(p)
    out["_warnings"] = info["warnings"]
    return out


def descriptor_sha256(desc: dict) -> str:
    clean = {k: v for k, v in desc.items() if not k.startswith("_")}
    blob = json.dumps(clean, sort_keys=True, ensure_ascii=False, separators=(",", ":"))
    return hashlib.sha256(blob.encode("utf-8")).hexdigest()


def _is_preset(raw: dict) -> bool:
    return raw.get("kind") == "pt_drone" or ("body" in raw and "powertrain" in raw)


def descriptor_from_preset(raw: dict, *, preset_id: str | None = None,
                           sample_rate_hz: float = 1000.0,
                           tick_rate_hz: float = 8000.0,
                           name: str | None = None) -> dict:
    """Convert a repo ``presets/drone_*.json`` (pt_drone v2) to drone_descriptor_v1.

    sample/tick rates are not part of the preset; defaults 1000/8000 Hz are the
    documented BF 4.5.1 test-session facts (T-212 logs: 1 kHz logging, 8 kHz
    loop) and are recorded with provenance ``preset_bridge``.  ``class`` stays
    as a report label only.
    """
    if not isinstance(raw, dict) or not _is_preset(raw):
        raise DescriptorError("input is not a pt_drone preset")
    body = raw.get("body") or {}
    pt = raw.get("powertrain") or {}
    bat = pt.get("battery") or {}
    motors = pt.get("motor") or []
    props = pt.get("prop") or []
    escs = pt.get("esc") or []
    limits = raw.get("powertrain_limits") or {}
    esc0 = escs[0] if escs else {}

    inertia_source = body.get("inertia_source")
    if inertia_source == "class_estimate":
        inertia_source = "estimate"

    out = {
        "descriptor_version": 1,
        "id": preset_id or raw.get("id") or raw.get("class") or "preset",
        "name": name or raw.get("name") or preset_id or raw.get("class") or "preset",
        "class": raw.get("class"),
        "frame_type": _preset_frame_type(raw, preset_id),
        "unvalidated_regime": False,
        "notes": "Derived from pt_drone preset; class/name are report labels only.",
        "mass_dry_kg": body.get("dry_mass_kg"),
        "battery_mass_kg": body.get("battery_mass_kg", bat.get("mass_kg")),
        "inertia_kgm2": body.get("inertia_kgm2"),
        "inertia_source": inertia_source,
        "arm_len_m": body.get("arm_len_m"),
        "arm_pos_m": body.get("arm_pos_m"),
        "prop_radius_m": body.get("prop_radius_m"),
        "body_radius_m": body.get("body_radius_m"),
        "body_half_len_m": body.get("body_half_len_m"),
        "drag_area_m2": body.get("drag_area_m2"),
        "duct": bool(body.get("duct", False)),
        "max_speed_m_s": body.get("max_speed_m_s"),
        "max_rate_rad_s": body.get("max_rate_rad_s"),
        "motor_count": pt.get("motor_count") or len(motors),
        "motors": [
            {k: m.get(k) for k in ("kv", "r_phase_ohm", "l_phase_h", "pole_pairs",
                                   "kt", "rotor_inertia_kgm2", "temp_max_c")
             if m.get(k) is not None}
            for m in motors
        ],
        "props": [
            {k: p.get(k) for k in ("diameter_m", "pitch_m", "blades", "mass_kg",
                                   "inertia_kgm2", "ct", "cp")
             if p.get(k) is not None}
            for p in props
        ],
        "battery": {
            k: bat.get(k) for k in (
                "chemistry", "cells_series", "cells_parallel", "cap_ah_cell",
                "c_rate_max", "c_rate_burst", "r0_ohm", "r1_ohm", "r2_ohm",
                "r_harness_ohm", "ocv_v", "mass_kg", "temp_max_c",
                "temp_init_c", "v_min_cell", "v_cutoff_cell")
            if bat.get(k) is not None
        },
        "esc_current_limit_a": limits.get("esc_current_limit_a"),
        "esc": {
            "pwm_khz": esc0.get("pwm_khz"),
            "temp_max_c": esc0.get("temp_prot_c"),
            "rds_on_ohm": esc0.get("rds_on_ohm"),
        },
        "sample_rate_hz": sample_rate_hz,
        "tick_rate_hz": tick_rate_hz,
        "telemetry": {"vbat": True, "ibat": True, "rpm": True, "temp": False},
        "extensions": {
            "preset_bridge": {
                "source": "pt_drone_v2",
                "sample_rate_hz_source": "preset_bridge_default_t212_session_fact",
                "tick_rate_hz_source": "preset_bridge_default_t212_session_fact",
            }
        },
    }
    # drop None optional values but keep required keys present (even if None)
    for req in L1_REQUIRED:
        out.setdefault(req, None)
    info = validate_descriptor(out)
    out["_warnings"] = info["warnings"]
    return out


def _preset_frame_type(raw: dict, preset_id: str | None) -> str:
    # Metadata of a preset only (never used for algorithmic branching).
    cls = str(raw.get("class") or preset_id or "").lower()
    if "cinewhoop" in cls or "ducted" in cls:
        return "cinewhoop"
    if raw.get("body", {}).get("duct"):
        return "ducted"
    return "open"


def completeness(desc: dict | None) -> dict:
    """Return completeness level L0/L1/L2, missing fields and auto-regime flags."""
    if not desc or not isinstance(desc, dict):
        return {
            "level": "L0",
            "missing_l1": list(L1_REQUIRED),
            "missing_l2": list(L2_EXTRA),
            "auto_flags": [],
            "unvalidated_regime": True,
        }
    missing_l1: list[str] = []
    for key in L1_REQUIRED:
        v = desc.get(key)
        if key in ("mass_dry_kg", "battery_mass_kg", "esc_current_limit_a",
                   "sample_rate_hz", "tick_rate_hz"):
            if not _pos(v):
                missing_l1.append(key)
        elif key == "motor_count":
            if not (_is_num(v) and int(v) >= 3):
                missing_l1.append(key)
        elif key in ("motors", "props"):
            if not isinstance(v, list) or not v:
                missing_l1.append(key)
        elif key == "battery":
            if not isinstance(v, dict):
                missing_l1.append(key)
        elif v is None or (isinstance(v, str) and not v.strip()):
            missing_l1.append(key)
    if isinstance(desc.get("motors"), list) and desc["motors"]:
        for i, m in enumerate(desc["motors"]):
            if not isinstance(m, dict):
                missing_l1.append(f"motors[{i}]")
                continue
            for f in L1_MOTOR_FIELDS:
                if not _pos(m.get(f)):
                    missing_l1.append(f"motors[{i}].{f}")
    if isinstance(desc.get("props"), list) and desc["props"]:
        for i, p in enumerate(desc["props"]):
            if not isinstance(p, dict):
                missing_l1.append(f"props[{i}]")
                continue
            for f in L1_PROP_FIELDS:
                if f == "blades":
                    if not (_is_num(p.get(f)) and int(p.get(f)) >= 1):
                        missing_l1.append(f"props[{i}].{f}")
                elif not _pos(p.get(f)):
                    missing_l1.append(f"props[{i}].{f}")
    if isinstance(desc.get("battery"), dict):
        for f in L1_BATTERY_FIELDS:
            v = desc["battery"].get(f)
            if f == "chemistry":
                if not (isinstance(v, str) and v.strip()):
                    missing_l1.append(f"battery.{f}")
            elif f in ("cells_series", "cells_parallel"):
                if not (_is_num(v) and int(v) >= 1):
                    missing_l1.append(f"battery.{f}")
            elif not _pos(v):
                missing_l1.append(f"battery.{f}")

    missing_l2: list[str] = []
    for key in L2_EXTRA:
        v = desc.get(key)
        if not isinstance(v, (list, int, float)) or isinstance(v, bool) or (isinstance(v, (int, float)) and not _is_num(v)):
            missing_l2.append(key)
    if desc.get("inertia_kgm2") is None or not isinstance(desc.get("inertia_kgm2"), list) or len(desc.get("inertia_kgm2", [])) != 3:
        if "inertia_kgm2" not in missing_l2:
            missing_l2.append("inertia_kgm2")
    # L2 details
    if isinstance(desc.get("motors"), list) and desc["motors"]:
        m0 = desc["motors"][0]
        for f in ("r_phase_ohm", "l_phase_h", "kt", "pole_pairs"):
            if not _pos(m0.get(f)) and not _nonneg(m0.get(f)):
                missing_l2.append(f"motors[0].{f}")
    if isinstance(desc.get("props"), list) and desc["props"]:
        p0 = desc["props"][0]
        if not isinstance(p0.get("ct"), list) or not p0.get("ct"):
            missing_l2.append("props[0].ct")
        if not isinstance(p0.get("cp"), list) or not p0.get("cp"):
            missing_l2.append("props[0].cp")
    if isinstance(desc.get("battery"), dict):
        b = desc["battery"]
        if not isinstance(b.get("ocv_v"), list) or len(b.get("ocv_v") or []) < 2:
            missing_l2.append("battery.ocv_v")
        for f in ("v_min_cell", "v_cutoff_cell"):
            if not _pos(b.get(f)):
                missing_l2.append(f"battery.{f}")
    if not desc.get("thrust_measured_n") and not desc.get("thrust_curve"):
        pass  # optional: L2 is reachable without thrust measurements if model fields exist

    auto_flags: list[str] = []
    if desc.get("unvalidated_regime") is True:
        auto_flags.append("declared_unvalidated_regime")
    frame_type = str(desc.get("frame_type") or "open")
    if frame_type in ("ducted", "cinewhoop", "other"):
        auto_flags.append(f"frame_type:{frame_type}")
    if desc.get("duct") is True:
        auto_flags.append("duct")
    if _is_num(desc.get("motor_count")) and int(desc["motor_count"]) != 4:
        auto_flags.append(f"motor_count:{int(desc['motor_count'])}")
    chem = str((desc.get("battery") or {}).get("chemistry") or "").lower()
    if chem and chem not in ("lipo", "liion", "lihv"):
        auto_flags.append(f"chemistry:{chem}")
    pr = desc.get("prop_radius_m")
    if _pos(pr) and (float(pr) < 0.03 or float(pr) > 0.15):
        auto_flags.append("prop_radius_extreme")
    cells = (desc.get("battery") or {}).get("cells_series")
    if _is_num(cells) and (int(cells) < 1 or int(cells) > 14):
        auto_flags.append("cells_series_extreme")

    if missing_l1:
        level = "L0"
    elif missing_l2:
        level = "L1"
    else:
        level = "L2"
    return {
        "level": level,
        "missing_l1": sorted(set(missing_l1)),
        "missing_l2": sorted(set(missing_l2)),
        "auto_flags": sorted(set(auto_flags)),
        "unvalidated_regime": bool(auto_flags),
    }
