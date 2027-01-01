# SPDX-License-Identifier: MIT
"""Deterministic synthetic BF 4.5.1 sessions/fixtures for the T-223 pipeline.

Used by tests and for local self-checks ONLY.  No real BF logs are stored in
the repository; these fixtures are explicitly marked ``synthetic=true`` so they
are never confused with real telemetry.  The generator writes a complete
session directory (meta.json, flight.bbl, flight.csv, manifest.json) using the
existing project BBL Data version 2 format (I-frames only, high_res=0).
"""
from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path

from . import evaluator as evmod
from . import metrics as met


def _uvb(v: int) -> bytes:
    if v < 0:
        v = 0
    out = bytearray()
    while v > 127:
        out.append((v & 0x7F) | 0x80)
        v >>= 7
    out.append(v)
    return bytes(out)


def _svb(v: int) -> bytes:
    z = (v << 1) if v >= 0 else ((-v - 1) << 1) | 1
    return _uvb(z)


def write_bbl(path: Path, trace: dict, *, minthrottle: int = 1000,
              maxthrottle: int = 2000, high_resolution: bool = False) -> None:
    names = [
        "loopIteration", "time",
        "axisP[0]", "axisP[1]", "axisP[2]",
        "axisI[0]", "axisI[1]", "axisI[2]",
        "axisD[0]", "axisD[1]", "axisD[2]",
        "axisF[0]", "axisF[1]", "axisF[2]",
        "rcCommand[0]", "rcCommand[1]", "rcCommand[2]", "rcCommand[3]",
        "setpoint[0]", "setpoint[1]", "setpoint[2]", "setpoint[3]",
        "vbatLatest", "amperageLatest",
        "gyroADC[0]", "gyroADC[1]", "gyroADC[2]",
        "motor[0]", "motor[1]", "motor[2]", "motor[3]",
    ]
    signed = [0, 0] + [1] * 9 + [1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 0, 1, 1, 1, 1] + [1, 0, 0, 0, 0]
    # rebuild signed by name for clarity
    signed = []
    for nm in names:
        if nm in ("loopIteration", "time", "rcCommand[3]", "vbatLatest", "amperageLatest", "motor[0]"):
            signed.append(0)
        else:
            signed.append(1)
    ipred = [0] * len(names)
    ienc = [1, 1] + [0] * (len(names) - 2)
    ipred[names.index("vbatLatest")] = 9
    ienc[names.index("vbatLatest")] = 3
    ipred[names.index("motor[0]")] = 11
    ienc[names.index("motor[0]")] = 1
    for i in range(1, 4):
        ipred[names.index(f"motor[{i}]")] = 5
    ppred = [1] * len(names)
    penc = [0] * len(names)
    out = bytearray()
    out += b"H Product:Blackbox flight data recorder by Nicholas Sherlock\n"
    out += b"H Data version:2\n"
    out += ("H Field I name:" + ",".join(names) + "\n").encode()
    out += ("H Field I signed:" + ",".join(str(x) for x in signed) + "\n").encode()
    out += ("H Field I predictor:" + ",".join(str(x) for x in ipred) + "\n").encode()
    out += ("H Field I encoding:" + ",".join(str(x) for x in ienc) + "\n").encode()
    out += ("H Field P predictor:" + ",".join(str(x) for x in ppred) + "\n").encode()
    out += ("H Field P encoding:" + ",".join(str(x) for x in penc) + "\n").encode()
    out += b"H Firmware type:Betaflight\n"
    out += b"H Firmware revision:Betaflight 4.5.1 (4.5.1) SITL\n"
    out += b"H Firmware date:Dec 16 2026 00:00:00\n"
    out += b"H BBL log start:0\n"
    out += b"H I interval:1\nH P interval:1\nH P ratio:1\n"
    out += f"H minthrottle:{minthrottle}\nH maxthrottle:{maxthrottle}\n".encode()
    out += f"H motorOutput:{minthrottle},{maxthrottle}\n".encode()
    out += b"H gyro_scale:0x3f800000\n"
    out += b"H vbatref:5000\nH looptime:125\n"
    out += f"H blackbox_high_resolution:{1 if high_resolution else 0}\n".encode()
    scale_h = 10 if high_resolution else 1
    gyro_sign = (1.0, -1.0, -1.0)
    out += b"H rates:67,67,67\n"
    n = len(trace["t"])
    prev_time_us = -1
    for i in range(n):
        t_us = int(round(trace["t"][i] * 1e6))
        if i == 0:
            # BBL parser expects first time field as unsigned VB; keep small relative
            t_us = 0
        out += b"I" + _uvb(i) + _uvb(t_us)
        for a in range(3):
            out += _svb(int(round(trace["pid_p"][i][a])))
        for a in range(3):
            out += _svb(int(round(trace["pid_i"][i][a])))
        for a in range(3):
            out += _svb(int(round(trace["pid_d"][i][a])))
        for a in range(3):
            out += _svb(int(round(trace["pid_f"][i][a])))
        rc = trace["rc"][i]
        out += _svb(int(round((rc[0] - 1500.0) * scale_h)))
        out += _svb(int(round((rc[1] - 1500.0) * scale_h)))
        out += _svb(int(round((rc[3] - 1500.0) * scale_h)))
        out += _uvb(int(round(rc[2] * scale_h)))
        # BF BBL setpoint/gyro are in the sensor frame (R, -P, -Y vs FRD)
        for a in range(3):
            out += _svb(int(round(trace["setpoint_dps"][i][a] * gyro_sign[a] * scale_h)))
        out += _svb(int(round(trace["setpoint_dps"][i][0] * gyro_sign[0] * scale_h)))
        vbat_raw = int(round(trace["vbat_v"][i] * 100.0))
        out += _uvb((5000 - vbat_raw) & 0x3FFF)
        out += _svb(int(round(trace["ibat_a"][i] * 100.0)))
        for a in range(3):
            out += _svb(int(round(trace["gyro_dps"][i][a] * gyro_sign[a] * scale_h)))
        mot = trace["motors"][i]
        # parser order BF: motor[0]=RR, motor[1]=FR, motor[2]=RL, motor[3]=FL.
        # Contract motor_cmd 0..1 maps to PWM 1000..2000 (idle 1070 -> 0.07),
        # matching the real BBL/CSV normalization in logio.
        bf = [mot[3], mot[0], mot[1], mot[2]]
        raw_base = 1000.0

        def _pwm(v):
            return int(round(raw_base + 1000.0 * max(0.0, min(1.0, float(v)))))

        m0 = _pwm(bf[0])
        out += _uvb(max(0, m0 - minthrottle))
        for k in range(1, 4):
            mk = _pwm(bf[k])
            out += _svb(mk - m0)
    path.write_bytes(bytes(out))


def write_csv(path: Path, trace: dict, events: list[str] | None = None) -> None:
    cols = ("t_ms,wall_time,wall_ms,rc_a,rc_e,rc_t,rc_r,"
            "roll,pitch,yaw,armed,status,"
            "m0,m1,m2,m3,dshot0,dshot1,dshot2,dshot3,vbat,ibat,cell_v_min,soc")
    lines = [
        "# format_version=1",
        "# sample_rate_hz=1000",
        "# units=rc:us_AETR; gyro:rad/s_FRD; motor:0..1; vbat:V; ibat:A; soc:0..1",
        "# event=start segment=1",
        cols,
    ]
    n = len(trace["t"])
    rad = math.pi / 180.0
    for i in range(n):
        t_ms = int(round(trace["t"][i] * 1000.0))
        rc = trace["rc"][i]
        g = trace["gyro_dps"][i]
        m = trace["motors"][i]
        vbat = trace["vbat_v"][i]
        ibat = trace["ibat_a"][i]
        cells = 4 if vbat < 18.0 else 6
        status = int(trace["status"][i]) if trace.get("status") else 0
        if trace.get("armed") and not trace["armed"][i]:
            status |= 0x01
        else:
            status |= 0x01
        soc = 0.9
        lines.append(
            f"{t_ms},2026-01-01T00:00:00.000Z,1767225600000+"
            f"{t_ms},{rc[0]:.1f},{rc[1]:.1f},{rc[2]:.1f},{rc[3]:.1f},"
            f"{g[0]*rad:.5f},{g[1]*rad:.5f},{g[2]*rad:.5f},1,0x{status:08x},"
            f"{m[0]:.4f},{m[1]:.4f},{m[2]:.4f},{m[3]:.4f},"
            f"{int(round(min(2047,max(0,48+2000*m[0]))))},"
            f"{int(round(min(2047,max(0,48+2000*m[1]))))},"
            f"{int(round(min(2047,max(0,48+2000*m[2]))))},"
            f"{int(round(min(2047,max(0,48+2000*m[3]))))},"
            f"{vbat:.2f},{ibat:.2f},{vbat/cells:.3f},{soc:.3f}"
        )
        for ev in (events or []):
            if ev.startswith(f"@{t_ms}:"):
                lines.append("# event=" + ev.split(":", 1)[1])
    lines.append("# event=end reason=disarm")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def write_session(directory: Path, descriptor: dict, profile: dict, *,
                  session_id: str | None = None, role: str = "train",
                  duration_s: float = 3.0, scenario: dict | None = None,
                  synthetic: bool = True, meta_extra: dict | None = None,
                  events: list[str] | None = None,
                  status_override: dict[int, int] | None = None,
                  profile_version: str = "test-profile") -> dict:
    """Write one synthetic session dir and return its trace."""
    d = Path(directory)
    if session_id:
        d = d / session_id
    d.mkdir(parents=True, exist_ok=True)
    from . import plant as plantmod
    plant = plantmod.derive_plant(descriptor)
    if scenario is None:
        fs = float(descriptor.get("sample_rate_hz") or 1000.0)
        scenario = evmod.synthetic_protocol(duration_s, fs)
    trace = evmod.simulate_trace(profile, descriptor, plant, scenario, _default_cfg())
    if status_override:
        st = list(trace["status"])
        for idx, val in status_override.items():
            if 0 <= idx < len(st):
                st[idx] = val
        trace["status"] = st
    if trace["t"]:
        write_bbl(d / "flight.bbl", trace)
        write_csv(d / "flight.csv", trace, events=events)
    meta = {
        "backend": "betaflight",
        "sample_rate_hz": float(descriptor.get("sample_rate_hz") or 1000.0),
        "tick_rate_hz": float(descriptor.get("tick_rate_hz") or 8000.0),
        "blackbox_enabled": True,
        "closed": True,
        "limit_reached": False,
        "profile_version": profile_version,
        "git_commit": "synthetic",
        "build_sha256": "0" * 64,
        "role": role,
        "soc_start": 0.9,
        "operator": "synthetic",
        "date": "2026-12-31",
        "synthetic": bool(synthetic),
    }
    if meta_extra:
        meta.update(meta_extra)
    (d / "meta.json").write_text(json.dumps(meta, sort_keys=True, ensure_ascii=False, indent=2) + "\n",
                                 encoding="utf-8")
    manifest = {
        "synthetic": bool(synthetic),
        "role": role,
        "files": {},
    }
    for fn in ("flight.bbl", "flight.csv", "meta.json"):
        fp = d / fn
        if fp.exists():
            manifest["files"][fn] = hashlib.sha256(fp.read_bytes()).hexdigest()
    (d / "manifest.json").write_text(json.dumps(manifest, sort_keys=True, ensure_ascii=False, indent=2) + "\n",
                                     encoding="utf-8")
    return trace


def _default_cfg():
    from . import config as cfgmod
    return cfgmod.default_config()


def make_descriptor_l1_l2() -> dict:
    """Hand-written L2 descriptor for a generic 5-inch-like garage build (test)."""
    return {
        "descriptor_version": 1,
        "id": "garage_quad_x_6s",
        "name": "Garage quad X 6S test build",
        "class": "unknown_garage_class",  # label only
        "frame_type": "open",
        "mass_dry_kg": 0.40,
        "battery_mass_kg": 0.22,
        "inertia_kgm2": [0.0026, 0.0026, 0.0044],
        "inertia_source": "measured",
        "arm_len_m": 0.115,
        "arm_pos_m": [[0.0813, 0.0813, 0.0], [-0.0813, -0.0813, 0.0],
                      [0.0813, -0.0813, 0.0], [-0.0813, 0.0813, 0.0]],
        "prop_radius_m": 0.06477,
        "drag_area_m2": [0.012, 0.015, 0.024],
        "max_speed_m_s": 60.0,
        "max_rate_rad_s": 40.0,
        "motor_count": 4,
        "motors": [{"kv": 1750.0, "r_phase_ohm": 0.075, "l_phase_h": 0.000015,
                    "pole_pairs": 7, "kt": 0.005459, "rotor_inertia_kgm2": 2.2e-6,
                    "temp_max_c": 130.0}] * 4,
        "props": [{"diameter_m": 0.12954, "pitch_m": 0.11684, "blades": 3,
                   "mass_kg": 0.0041, "inertia_kgm2": 8.5e-6,
                   "ct": [0.182, -0.1092, -0.2002], "cp": [0.123, 0.0246, -0.246]}] * 4,
        "battery": {"chemistry": "lipo", "cells_series": 6, "cells_parallel": 1,
                    "cap_ah_cell": 1.5, "c_rate_max": 70.0, "c_rate_burst": 120.0,
                    "r0_ohm": 0.0015, "r1_ohm": 0.00075, "r2_ohm": 0.00075,
                    "r_harness_ohm": 0.0012, "mass_kg": 0.22, "temp_max_c": 70.0,
                    "v_min_cell": 2.5, "v_cutoff_cell": 3.0,
                    "ocv_v": [3.0 + 1.2 * i / 20.0 for i in range(21)]},
        "esc_current_limit_a": 55.0,
        "esc": {"pwm_khz": 48.0, "temp_max_c": 120.0, "rds_on_ohm": 0.005},
        "sample_rate_hz": 1000.0,
        "tick_rate_hz": 8000.0,
        "telemetry": {"vbat": True, "ibat": True, "rpm": True, "temp": False},
    }


def make_l1_descriptor(base: dict | None = None) -> dict:
    """L1 descriptor: minimal required fields only."""
    d = make_descriptor_l1_l2() if base is None else json.loads(json.dumps(base))
    for k in ("inertia_kgm2", "inertia_source", "arm_pos_m", "arm_len_m",
              "drag_area_m2", "prop_radius_m", "max_speed_m_s", "max_rate_rad_s",
              "thrust_measured_n", "thrust_curve", "esc", "telemetry"):
        d.pop(k, None)
    for m in d["motors"]:
        for k in ("r_phase_ohm", "l_phase_h", "kt", "rotor_inertia_kgm2", "temp_max_c"):
            m.pop(k, None)
    for p in d["props"]:
        for k in ("mass_kg", "inertia_kgm2", "ct", "cp"):
            p.pop(k, None)
    for k in ("r1_ohm", "r2_ohm", "r_harness_ohm", "ocv_v", "temp_max_c",
              "v_min_cell", "v_cutoff_cell", "mass_kg"):
        d["battery"].pop(k, None)
    return d


def make_garage_descriptor() -> dict:
    """New unknown-class garage build (hexa/ducted-like regime -> unvalidated)."""
    d = make_descriptor_l1_l2()
    d["id"] = "garage_hex_ducted_unknown"
    d["class"] = "brand_new_garage_hex"
    d["name"] = "Unknown garage hexacopter"
    d["frame_type"] = "ducted"
    d["duct"] = True
    d["motor_count"] = 6
    d["motors"] = d["motors"][:1] * 6
    d["props"] = d["props"][:1] * 6
    d["arm_pos_m"] = [[0.09 * math.cos(2 * math.pi * k / 6), 0.09 * math.sin(2 * math.pi * k / 6), 0.0]
                      for k in range(6)]
    d["battery"] = dict(d["battery"], cells_series=8, cap_ah_cell=1.5,
                        chemistry="liion_hv_test")
    return d


def make_profile(**overrides) -> dict:
    from . import config as cfgmod
    p = cfgmod.default_profile()
    p["profile_version"] = overrides.pop("profile_version", "test-round4")
    for k, v in overrides.items():
        if k in p:
            p[k] = v
        else:
            p[k] = v
    return p
