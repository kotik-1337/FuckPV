# SPDX-License-Identifier: MIT
"""Session loader for BF 4.5.1 logs/telemetry.

Input session directory (report §6.1):
  meta.json     backend=betaflight, sample_rate_hz, tick_rate_hz, role,
                profile_version, git_commit, build_sha256, closed, limit_reached,
                soc_start, segments_detail (multi-segment sessions), ...
  flight.bbl / flight_2.bbl ...   BF 4.5.1 Blackbox (Data version 2,
                multi-block) — decoded with the existing project parser
                scripts/compare_flight_log_bb.py
  flight.csv / flight_2.csv ...   app flight CSV (t_ms, rc_a/e/t/r, roll/pitch/yaw
                rad/s FRD, armed, status hex, m0..m3 0..1, vbat V, ibat A, ...)
  manifest.json optional SHA-256 / maneuver tags
  roles.json    optional deterministic role map (session_id -> train/validation/
                holdout) placed next to session directories.

The loader produces one unified per-session trace (CSV time base when CSV exists,
otherwise BBL), normalized to SI-ish units used by metrics:
  gyro_dps, setpoint_dps (deg/s FRD), rc (us AETR), motors (0..1),
  vbat (V), ibat (A), status (int), armed (0/1), pid_p/i/d/f terms.

Multi-segment sessions (flight.csv + flight_2.csv ...): every segment is a
separate flight (meta.segments_detail) and is loaded as a separate session with
id ``<folder>-s<index>``; single-segment folders keep id ``<folder>``.

BBL normalization (BF 4.5.1, verified against the app CSV channels):
  * ``gyroADC`` and ``setpoint`` are stored deg/s * 10^high_res in the BF sensor
    frame and are divided by 10^high_res and mapped with ``gyro_sign`` to the
    contract FRD frame; ``setpoint`` uses the same sign map as the gyro;
  * ``rcCommand[0..2]`` are stick offsets (us * 10^high_res), throttle is us *
    10^high_res; both are divided by 10^high_res;
  * ``motor[*]`` are PWM us (1000..2000) and become contract ``motor_cmd`` 0..1
    as ``(us - 1000) / 1000`` (idle 1070 us -> 0.07);
  * BBL ``time`` is the FC microsecond clock, continuous across logging blocks;
    all blocks share the absolute clock (a gap between blocks is preserved, not
    collapsed).  When merged with CSV, the deterministic cross-correlation
    offset between the BBL gyro and CSV gyro is estimated (``bbl_csv_offset_s``)
    and BBL channels are interpolated on the CSV grid without interpolating
    across block gaps (NaN outside coverage).
Missing channels are reported explicitly in ``session.channels`` — nothing is
silently invented.
"""
from __future__ import annotations

import bisect
import importlib.util
import json
import math
import re
from pathlib import Path

DPS_PER_RAD = 180.0 / math.pi
_REPO_ROOT = Path(__file__).resolve().parents[2]
_COMPARE_PATH = _REPO_ROOT / "scripts" / "compare_flight_log_bb.py"

# BF 4.5.1 motor output PWM base/span mapping to contract motor_cmd 0..1.
# Verified on real logs: raw 1070..2000 us -> CSV motor_cmd 0.07..1.0.
BBL_MOTOR_BASE_US = 1000.0
BBL_MOTOR_SPAN_US = 1000.0
VALID_ROLES = ("train", "validation", "holdout")


def _load_compare_module():
    spec = importlib.util.spec_from_file_location("_mt_compare_flight_log_bb", _COMPARE_PATH)
    mod = importlib.util.module_from_spec(spec)  # type: ignore[arg-type]
    spec.loader.exec_module(mod)  # type: ignore[union-attr]
    return mod


_COMPARE = None


def compare_module():
    global _COMPARE
    if _COMPARE is None:
        _COMPARE = _load_compare_module()
    return _COMPARE


CSV_EXPECTED = [
    "t_ms", "wall_time", "wall_ms", "rc_a", "rc_e", "rc_t", "rc_r",
    "roll", "pitch", "yaw", "armed", "status",
    "m0", "m1", "m2", "m3", "dshot0", "dshot1", "dshot2", "dshot3",
    "vbat", "ibat", "cell_v_min", "soc",
]
CSV_BASE = CSV_EXPECTED[:20]


class SessionError(ValueError):
    pass


def _parse_int_auto(s) -> int:
    s = str(s).strip()
    try:
        return int(s, 0)
    except ValueError:
        try:
            return int(float(s))
        except ValueError:
            return 0


def _interp_uniform(src_t: list[float], src_y: list[float], dst_t: list[float]) -> list[float]:
    """Linear interpolation of src (strictly nondecreasing time) onto dst_t."""
    if not src_t or not src_y:
        return [0.0] * len(dst_t)
    out = []
    j = 0
    n = len(src_t)
    for x in dst_t:
        if x <= src_t[0]:
            out.append(src_y[0])
            continue
        if x >= src_t[-1]:
            out.append(src_y[-1])
            continue
        while j + 1 < n and src_t[j + 1] <= x:
            j += 1
        t0, t1 = src_t[j], src_t[j + 1]
        if t1 <= t0:
            out.append(src_y[j])
        else:
            a = (x - t0) / (t1 - t0)
            out.append(src_y[j] + (src_y[j + 1] - src_y[j]) * a)
    return out


def _interp_gap(src_t: list[float], src_y: list[float], dst_t: list[float],
                max_gap_s: float = 0.05, edge_tol_s: float = 0.002) -> list[float]:
    """Gap-aware linear interpolation; returns NaN outside coverage or inside gaps."""
    n = len(src_t)
    out = [math.nan] * len(dst_t)
    if n == 0 or not src_y:
        return out
    for di, x in enumerate(dst_t):
        if x < src_t[0] - edge_tol_s or x > src_t[-1] + edge_tol_s:
            continue
        if x <= src_t[0]:
            out[di] = src_y[0]
            continue
        if x >= src_t[-1]:
            out[di] = src_y[-1]
            continue
        i = bisect.bisect_right(src_t, x) - 1
        if i < 0 or i >= n - 1:
            continue
        t0, t1 = src_t[i], src_t[i + 1]
        if t1 - t0 > max_gap_s:
            continue
        if t1 <= t0:
            out[di] = src_y[i]
        else:
            a = (x - t0) / (t1 - t0)
            out[di] = src_y[i] + (src_y[i + 1] - src_y[i]) * a
    return out


def _gyro_scale_from_header(hdr: dict) -> float:
    raw = hdr.get("gyro_scale")
    if not raw:
        return 1.0
    try:
        import struct
        v = int(str(raw[-1]).strip(), 16)
        f = struct.unpack("<f", struct.pack("<I", v & 0xFFFFFFFF))[0]
        return f if (f == f and f > 0.0) else 1.0
    except Exception:
        return 1.0


def _header_val(hdr: dict, key: str):
    v = hdr.get(key)
    if isinstance(v, list):
        return v[-1] if v else None
    return v


def _header_nums(hdr: dict, key: str) -> list[float]:
    raw = _header_val(hdr, key)
    if raw is None:
        return []
    vals = []
    for part in str(raw).split(","):
        try:
            vals.append(float(part.strip()))
        except ValueError:
            return []
    return vals


def extract_bbl_profile(hdr: dict | None) -> dict:
    """Extract the FC profile snapshot stored in the BBL header (provenance).

    Used only to verify that the baseline profile theta0 matches the profile
    that actually flew the session; it is never used as an algorithm input.
    """
    if not isinstance(hdr, dict):
        return {}
    out: dict = {}
    roll = _header_nums(hdr, "rollPID")
    pitch = _header_nums(hdr, "pitchPID")
    yaw = _header_nums(hdr, "yawPID")
    if len(roll) == 3 and len(pitch) == 3 and len(yaw) == 3:
        out["pid_p"] = [roll[0], pitch[0], yaw[0]]
        out["pid_i"] = [roll[1], pitch[1], yaw[1]]
        out["pid_d"] = [roll[2], pitch[2], yaw[2]]
    dmin = _header_nums(hdr, "d_min")
    if len(dmin) == 3:
        out["d_min"] = dmin
    ff = _header_nums(hdr, "ff_weight")
    if len(ff) == 3:
        out["pid_ff"] = ff
    simple = {
        "tpa_rate": ("tpa_rate_pct", 1.0),
        "tpa_breakpoint": ("tpa_breakpoint_us", 1.0),
        "anti_gravity_gain": ("anti_gravity_gain", 1.0),
        "anti_gravity_p_gain": ("anti_gravity_p_gain", 1.0),
        "anti_gravity_cutoff_hz": ("anti_gravity_cutoff_hz", 1.0),
        "feedforward_smooth_factor": ("ff_smooth_pct", 1.0),
        "feedforward_jitter_factor": ("ff_jitter_pct", 1.0),
        "feedforward_boost": ("ff_boost_pct", 1.0),
        "feedforward_max_rate_limit": ("ff_max_rate_limit", 1.0),
        "yaw_lowpass_hz": ("yaw_lpf_hz", 1.0),
        "iterm_relax_cutoff": ("iterm_relax_cutoff_hz", 1.0),
        "pidsum_limit": ("pid_sum_limit", 1.0),
        "pidsum_limit_yaw": ("pid_sum_limit_yaw", 1.0),
        "iterm_windup": ("iterm_windup_pct", 1.0),
        "gyro_lpf2_static_hz": ("gyro_lpf2_static_hz", 1.0),
        "dterm_lpf2_static_hz": ("dterm_lpf2_static_hz", 1.0),
    }
    for hkey, (pkey, scale) in simple.items():
        raw = _header_val(hdr, hkey)
        if raw is None:
            continue
        try:
            out[pkey] = float(str(raw).strip()) * scale
        except ValueError:
            pass
    gyro_dyn = _header_nums(hdr, "gyro_lpf1_dyn_hz")
    if len(gyro_dyn) == 2:
        out["gyro_lpf1_min_hz"], out["gyro_lpf1_max_hz"] = gyro_dyn[0], gyro_dyn[1]
    dterm_dyn = _header_nums(hdr, "dterm_lpf1_dyn_hz")
    if len(dterm_dyn) == 2:
        out["dterm_lpf1_min_hz"], out["dterm_lpf1_max_hz"] = dterm_dyn[0], dterm_dyn[1]
    rate_limits = _header_nums(hdr, "rate_limits")
    if len(rate_limits) == 3 and max(rate_limits) - min(rate_limits) < 1e-9:
        out["rate_limit_dps"] = rate_limits[0]
    if out:
        out["_source"] = "bbl_header"
    return out


def read_bbl_trace(path: Path, *, gyro_sign=(1.0, -1.0, -1.0)) -> dict:
    """Decode .bbl into a unified dict of traces (multi-block, absolute time)."""
    mod = compare_module()
    data = path.read_bytes()
    logs = mod.parse_bbl(data)
    if not logs:
        raise SessionError(f"{path}: no BBL logs parsed")
    t_all: list[float] = []
    gyro_all: list[list[float]] = []
    sp_all: list[list[float]] = []
    rc_all: list[list[float]] = []
    mot_all: list[list[float]] = []
    vbat_all: list[float] = []
    ibat_all: list[float] = []
    pidp_all: list[list[float]] = []
    pidi_all: list[list[float]] = []
    pidd_all: list[list[float]] = []
    pidf_all: list[list[float]] = []
    has_setpoint = False
    has_vbat = False
    has_ibat = False
    has_pid = False
    has_motor = False
    warnings: list[str] = []
    blocks: list[list[float]] = []
    bbl_profile: dict = {}
    t_origin_us: float | None = None
    prev_last_abs_us: float | None = None
    time_shift_us = 0.0
    for li, log in enumerate(logs):
        if not log.frames:
            continue
        if not bbl_profile:
            bbl_profile = extract_bbl_profile(log.header)
        names = [f.name for f in log.fields_i] if log.fields_i else list(log.frames[0].keys())
        hdr = log.header
        gyro_scale = _gyro_scale_from_header(hdr)
        try:
            high_res = int(_header_val(hdr, "blackbox_high_resolution") or "0")
        except (TypeError, ValueError):
            high_res = 0
        scale_h = 10.0 if high_res else 1.0
        has_sp = any(nm.startswith("setpoint") for nm in names)
        has_v = "vbatLatest" in names
        has_i = "amperageLatest" in names
        has_p = "axisP[0]" in names
        n_motor = 4 if "motor[0]" in names else 0
        if has_sp:
            has_setpoint = True
        if has_v:
            has_vbat = True
        if has_i:
            has_ibat = True
        if has_p:
            has_pid = True
        if n_motor:
            has_motor = True
        raw_times = [float(f.get("time", 0)) for f in log.frames]
        if raw_times[0] < 0:
            raw_times = [0.0 for _ in raw_times]
        # absolute FC clock; handle a clock reset only if a block moves backwards
        block_t_abs = [x + time_shift_us for x in raw_times]
        if prev_last_abs_us is not None and block_t_abs[0] < prev_last_abs_us:
            shift = prev_last_abs_us + 1000.0 - block_t_abs[0]
            time_shift_us += shift
            block_t_abs = [x + shift for x in block_t_abs]
        if t_origin_us is None:
            t_origin_us = block_t_abs[0]
        block_rel = [(x - t_origin_us) / 1e6 for x in block_t_abs]
        if blocks and block_rel[0] <= blocks[-1][1] + 0.002:
            blocks[-1][1] = block_rel[-1]
        else:
            blocks.append([block_rel[0], block_rel[-1]])
        prev_last_abs_us = block_t_abs[-1]
        for idx, f in enumerate(log.frames):
            t_all.append(block_rel[idx])
            g_raw = [float(f.get(f"gyroADC[{a}]", 0)) for a in range(3)]
            gyro_all.append([
                g_raw[a] * gyro_scale / scale_h * gyro_sign[a] for a in range(3)
            ])
            if has_sp:
                sp_all.append([
                    float(f.get(f"setpoint[{a}]", 0)) / scale_h * gyro_sign[a]
                    for a in range(3)
                ])
            else:
                sp_all.append([math.nan, math.nan, math.nan])
            rc_thr = float(f.get("rcCommand[3]", 1000 * scale_h)) / scale_h
            rc_all.append([
                1500.0 + float(f.get("rcCommand[0]", 0)) / scale_h,
                1500.0 + float(f.get("rcCommand[1]", 0)) / scale_h,
                rc_thr,
                1500.0 + float(f.get("rcCommand[2]", 0)) / scale_h,
            ])
            if n_motor:
                mot_all.append([
                    max(0.0, min(1.0, (float(f.get(f"motor[{k}]", BBL_MOTOR_BASE_US))
                                       - BBL_MOTOR_BASE_US) / BBL_MOTOR_SPAN_US))
                    for k in (1, 2, 3, 0)  # BF order RR,FR,RL,FL -> contract FR,RL,FL,RR
                ])
            else:
                mot_all.append([0.0, 0.0, 0.0, 0.0])
            vbat_all.append(float(f.get("vbatLatest", 0)) * 0.01 if has_v else math.nan)
            ibat_all.append(float(f.get("amperageLatest", 0)) * 0.01 if has_i else math.nan)
            if has_p:
                pidp_all.append([float(f.get(f"axisP[{a}]", 0)) for a in range(3)])
                pidi_all.append([float(f.get(f"axisI[{a}]", 0)) for a in range(3)])
                pidd_all.append([float(f.get(f"axisD[{a}]", 0)) for a in range(3)])
                pidf_all.append([float(f.get(f"axisF[{a}]", 0)) for a in range(3)])
            else:
                pidp_all.append([math.nan] * 3)
                pidi_all.append([math.nan] * 3)
                pidd_all.append([math.nan] * 3)
                pidf_all.append([math.nan] * 3)
    if not t_all:
        raise SessionError(f"{path}: BBL log has no frames")
    if not has_setpoint:
        warnings.append("bbl_no_setpoint")
    if not has_vbat:
        warnings.append("bbl_no_vbat")
    if not has_ibat:
        warnings.append("bbl_no_ibat")
    if not has_motor:
        warnings.append("bbl_no_motor")
    if not has_pid:
        warnings.append("bbl_no_pid_terms")
    if len(blocks) > 1:
        gaps = [round(blocks[i + 1][0] - blocks[i][1], 3) for i in range(len(blocks) - 1)]
        if any(g > 0.05 for g in gaps):
            warnings.append("bbl_block_gaps")
    # BBL main frames do not carry FC status/armed; armed is assumed while frames run.
    status = None
    armed = [1] * len(t_all)
    return {
        "source": "bbl",
        "t": t_all,
        "blocks": blocks,
        "gyro_dps": gyro_all,
        "setpoint_dps": sp_all,
        "rc": rc_all,
        "motors": mot_all,
        "vbat_v": vbat_all,
        "ibat_a": ibat_all,
        "status": status,
        "armed": armed,
        "pid_p": pidp_all,
        "pid_i": pidi_all,
        "pid_d": pidd_all,
        "pid_f": pidf_all,
        "throttle_us": [r[2] for r in rc_all],
        "has_setpoint": has_setpoint,
        "has_vbat": has_vbat,
        "has_ibat": has_ibat,
        "has_status": False,
        "has_pid_terms": has_pid,
        "bbl_profile": bbl_profile,
        "high_resolution": high_res if 'high_res' in locals() else 0,
        "warnings": warnings,
    }


def read_csv_trace(path: Path) -> dict:
    """Parse app flight CSV with event lines and exact row order."""
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    meta: dict = {}
    events: list[dict] = []
    header = None
    at = 0
    for i, ln in enumerate(lines):
        if ln.startswith("#"):
            body = ln[1:].strip()
            if "=" in body:
                k, v = body.split("=", 1)
                k = k.strip()
                v = v.strip()
                if k == "event":
                    events.append({"text": v, "t_s": None})
                else:
                    meta[k] = v
            at = i + 1
            continue
        if ln.strip():
            header = [h.strip() for h in ln.split(",")]
            at = i + 1
            break
    if header is None:
        raise SessionError(f"{path}: no CSV header")
    if header not in (CSV_EXPECTED, CSV_BASE):
        raise SessionError(f"{path}: unexpected CSV columns: {header}")
    col = {name: i for i, name in enumerate(header)}
    rows: list[dict] = []
    last_t_ms = None
    for ln in lines[at:]:
        if not ln.strip():
            continue
        if ln.startswith("#"):
            body = ln[1:].strip()
            if "=" in body:
                k, v = body.split("=", 1)
                k = k.strip()
                v = v.strip()
                if k == "event":
                    ev = {"text": v, "t_s": (last_t_ms / 1000.0) if last_t_ms is not None else 0.0}
                    events.append(ev)
            continue
        q = ln.split(",")
        if len(q) != len(header):
            continue
        try:
            t_ms = float(q[col["t_ms"]])
            obj = {
                "t_s": t_ms / 1000.0,
                "rc": [float(q[col["rc_a"]]), float(q[col["rc_e"]]),
                       float(q[col["rc_t"]]), float(q[col["rc_r"]])],
                "gyro_dps": [float(q[col["roll"]]) * DPS_PER_RAD,
                             float(q[col["pitch"]]) * DPS_PER_RAD,
                             float(q[col["yaw"]]) * DPS_PER_RAD],
                "armed": 1 if float(q[col["armed"]]) != 0.0 else 0,
                "status": _parse_int_auto(q[col["status"]]),
                "motors": [float(q[col[f"m{k}"]]) for k in range(4)],
            }
            if "vbat" in col:
                obj["vbat_v"] = float(q[col["vbat"]])
            if "ibat" in col:
                obj["ibat_a"] = float(q[col["ibat"]])
            if "cell_v_min" in col:
                obj["cell_v_min_v"] = float(q[col["cell_v_min"]])
            if "soc" in col:
                obj["soc"] = float(q[col["soc"]])
            rows.append(obj)
            last_t_ms = t_ms
        except (ValueError, IndexError):
            continue
    if not rows:
        raise SessionError(f"{path}: CSV has no data rows")
    n = len(rows)

    def colv(k, default=math.nan):
        return [r.get(k, default) for r in rows]

    return {
        "source": "csv",
        "meta": meta,
        "events": events,
        "t": [r["t_s"] for r in rows],
        "gyro_dps": [r["gyro_dps"] for r in rows],
        "rc": [r["rc"] for r in rows],
        "motors": [r["motors"] for r in rows],
        "vbat_v": colv("vbat_v"),
        "ibat_a": colv("ibat_a"),
        "cell_v_min_v": colv("cell_v_min_v"),
        "soc": colv("soc"),
        "status": [r["status"] for r in rows],
        "armed": [r["armed"] for r in rows],
        "has_vbat": "vbat" in col,
        "has_ibat": "ibat" in col,
        "has_status": "status" in col,
        "has_soc": "soc" in col,
        "warnings": [],
    }


def _parse_manifest(path: Path) -> dict:
    if not path.exists():
        return {}
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return {}


def _interp_bbl_magnitude(bbl: dict, x: float) -> float:
    """Gyro magnitude from BBL at relative time x; NaN outside blocks/gaps."""
    t = bbl["t"]
    if not t:
        return math.nan
    blocks = bbl.get("blocks") or [[t[0], t[-1]]]
    # block lookup
    inside = False
    for b0, b1 in blocks:
        if b0 - 0.002 <= x <= b1 + 0.002:
            inside = True
            break
    if not inside:
        return math.nan
    i = bisect.bisect_right(t, x) - 1
    if i < 0:
        i = 0
    if i >= len(t) - 1:
        i = len(t) - 2
    if i < 0:
        return math.nan
    t0, t1 = t[i], t[i + 1]
    if t1 - t0 > 0.05:
        return math.nan
    a = (x - t0) / (t1 - t0) if t1 > t0 else 0.0
    g0 = bbl["gyro_dps"][i]
    g1 = bbl["gyro_dps"][i + 1]
    mag0 = abs(g0[0]) + abs(g0[1]) + abs(g0[2])
    mag1 = abs(g1[0]) + abs(g1[1]) + abs(g1[2])
    return mag0 * (1.0 - a) + mag1 * a


def estimate_bbl_csv_offset(csv_trace: dict, bbl: dict) -> float:
    """Estimate delta such that t_bbl = t_csv - delta (BBL start on CSV time).

    Deterministic grid search on gyro magnitude; returns 0.0 when signals are
    unavailable.  The real logs start ~0.121 s after ARM; synthetic fixtures
    start at 0.
    """
    if not bbl.get("gyro_dps") or not csv_trace.get("gyro_dps"):
        return 0.0
    t_csv = csv_trace["t"]
    csv_mag = [abs(r[0]) + abs(r[1]) + abs(r[2]) for r in csv_trace["gyro_dps"]]
    # limit to first 30 s to bound cost; alignment offset is constant per file
    max_idx = min(len(t_csv), 30000)
    step_coarse = 20
    step_fine = 5
    sample_coarse = [(k, t_csv[k], csv_mag[k]) for k in range(0, max_idx, step_coarse)]
    sample_fine = [(k, t_csv[k], csv_mag[k]) for k in range(0, max_idx, step_fine)]

    def score(delta: float, samples) -> tuple[float, int]:
        tot = 0.0
        n = 0
        for _, tc, cm in samples:
            bm = _interp_bbl_magnitude(bbl, tc - delta)
            if bm != bm:  # NaN
                continue
            d = bm - cm
            tot += d * d
            n += 1
        if n < 20:
            return 1e18, n
        return tot / n, n

    best_delta = 0.0
    best_score = float("inf")
    delta = -0.30
    while delta <= 0.3001:
        sc, n = score(delta, sample_coarse)
        if sc < best_score:
            best_score, best_delta = sc, delta
        delta += 0.01
    # refine around coarse best
    base = best_delta
    delta = base - 0.012
    while delta <= base + 0.0121:
        sc, n = score(delta, sample_fine)
        if sc < best_score:
            best_score, best_delta = sc, delta
        delta += 0.001
    base = best_delta
    delta = base - 0.0015
    while delta <= base + 0.00151:
        sc, n = score(delta, sample_fine)
        if sc < best_score or abs(sc - best_score) < 1e-12 and abs(delta) < abs(best_delta):
            best_score, best_delta = sc, delta
        delta += 0.0005
    # 0.0 is preferred on exact ties (synthetic / no shift)
    sc0, _ = score(0.0, sample_fine)
    if sc0 <= best_score * 1.0000001:
        best_delta = 0.0
    return round(best_delta, 6)


def _load_trace(csv_path: Path | None, bbl_path: Path | None, *,
                gyro_sign=(1.0, -1.0, -1.0)) -> dict:
    """Load CSV and/or BBL into the unified trace dict (without session meta)."""
    has_csv = bool(csv_path and csv_path.exists())
    has_bbl = bool(bbl_path and bbl_path.exists())
    if not has_csv and not has_bbl:
        raise SessionError("no flight.bbl or flight.csv")
    bbl = read_bbl_trace(bbl_path, gyro_sign=gyro_sign) if has_bbl else None
    csv_t = read_csv_trace(csv_path) if has_csv else None
    warnings: list[str] = []
    bbl_offset = None
    bbl_profile = bbl.get("bbl_profile", {}) if bbl else {}
    if csv_t and bbl:
        delta = estimate_bbl_csv_offset(csv_t, bbl)
        bbl_offset = delta
        t = csv_t["t"]
        t_bbl = [x - delta for x in t]
        bt = bbl["t"]
        setpoint = []
        for a in range(3):
            src = [r[a] for r in bbl["setpoint_dps"]]
            setpoint.append(_interp_gap(bt, src, t_bbl) if bbl["has_setpoint"]
                            else [math.nan] * len(t))
        sp_rows = [[setpoint[0][i], setpoint[1][i], setpoint[2][i]] for i in range(len(t))]

        def _resamp_pid(key):
            if not bbl["has_pid_terms"]:
                return [[math.nan, math.nan, math.nan] for _ in t]
            out = [[math.nan, math.nan, math.nan] for _ in t]
            for a in range(3):
                vals = _interp_gap(bt, [r[a] for r in bbl[key]], t_bbl)
                for i in range(len(t)):
                    out[i][a] = vals[i]
            return out

        pid_p = _resamp_pid("pid_p")
        pid_i = _resamp_pid("pid_i")
        pid_d = _resamp_pid("pid_d")
        pid_f = _resamp_pid("pid_f")
        if csv_t.get("has_vbat"):
            vbat = csv_t["vbat_v"]
        elif bbl["has_vbat"]:
            vbat = _interp_gap(bt, bbl["vbat_v"], t_bbl)
        else:
            vbat = [math.nan] * len(t)
        if csv_t.get("has_ibat"):
            ibat = csv_t["ibat_a"]
        elif bbl["has_ibat"]:
            ibat = _interp_gap(bt, bbl["ibat_a"], t_bbl)
        else:
            ibat = [math.nan] * len(t)
        warnings.extend(bbl["warnings"])
        nan_sp = sum(1 for row in sp_rows if any(v != v for v in row))
        if nan_sp:
            warnings.append("merged_setpoint_gaps")
        if not bbl["has_setpoint"]:
            warnings.append("merged_no_setpoint")
        return {
            "t": t,
            "gyro_dps": csv_t["gyro_dps"],
            "setpoint_dps": sp_rows,
            "rc": csv_t["rc"],
            "motors": csv_t["motors"],
            "vbat_v": vbat,
            "ibat_a": ibat,
            "cell_v_min_v": csv_t.get("cell_v_min_v", [math.nan] * len(t)),
            "soc": csv_t.get("soc", [math.nan] * len(t)),
            "status": csv_t["status"],
            "armed": csv_t["armed"],
            "pid_p": pid_p, "pid_i": pid_i, "pid_d": pid_d, "pid_f": pid_f,
            "throttle_us": [r[2] for r in csv_t["rc"]],
            "has_setpoint": bbl["has_setpoint"],
            "has_vbat": csv_t.get("has_vbat") or bbl["has_vbat"],
            "has_ibat": csv_t.get("has_ibat") or bbl["has_ibat"],
            "has_status": csv_t.get("has_status", False),
            "has_pid_terms": bbl["has_pid_terms"],
            "has_soc": bool(csv_t.get("has_soc", False)),
            "events": csv_t["events"],
            "sources": {"bbl": True, "csv": True},
            "bbl_csv_offset_s": bbl_offset,
            "bbl_profile": bbl_profile,
            "warnings": sorted(set(warnings)),
        }
    src = csv_t if csv_t else bbl
    t = src["t"]
    n = len(t)
    setpoint = src.get("setpoint_dps") or [[math.nan] * 3 for _ in range(n)]
    if csv_t and not bbl:
        warnings.append("csv_only_no_bbl")
    return {
        "t": t,
        "gyro_dps": src["gyro_dps"],
        "setpoint_dps": setpoint,
        "rc": src["rc"],
        "motors": src["motors"],
        "vbat_v": src.get("vbat_v") or [math.nan] * n,
        "ibat_a": src.get("ibat_a") or [math.nan] * n,
        "cell_v_min_v": src.get("cell_v_min_v") or [math.nan] * n,
        "soc": src.get("soc") or [math.nan] * n,
        "status": src.get("status"),
        "armed": src.get("armed") or [1] * n,
        "pid_p": src.get("pid_p") or [[math.nan] * 3 for _ in range(n)],
        "pid_i": src.get("pid_i") or [[math.nan] * 3 for _ in range(n)],
        "pid_d": src.get("pid_d") or [[math.nan] * 3 for _ in range(n)],
        "pid_f": src.get("pid_f") or [[math.nan] * 3 for _ in range(n)],
        "throttle_us": src.get("throttle_us") or [r[2] for r in src["rc"]],
        "has_setpoint": bool(src.get("has_setpoint", csv_t is not None)),
        "has_vbat": bool(src.get("has_vbat", False)),
        "has_ibat": bool(src.get("has_ibat", False)),
        "has_status": bool(src.get("has_status", False)),
        "has_pid_terms": bool(src.get("has_pid_terms", False)),
        "has_soc": bool(src.get("has_soc", False)),
        "events": src.get("events", []),
        "sources": {"bbl": bool(bbl), "csv": bool(csv_t)},
        "bbl_csv_offset_s": None,
        "bbl_profile": bbl_profile,
        "warnings": sorted(set(warnings + list(src.get("warnings", [])))),
    }


def _read_meta(d: Path) -> dict:
    meta_path = d / "meta.json"
    if not meta_path.exists():
        return {}
    try:
        raw = json.loads(meta_path.read_text(encoding="utf-8"))
        return raw if isinstance(raw, dict) else {}
    except (OSError, json.JSONDecodeError) as exc:
        raise SessionError(f"{meta_path}: {exc}") from exc


def _segment_specs(d: Path, meta: dict) -> list[dict]:
    specs: list[dict] = []
    sd = meta.get("segments_detail")
    if isinstance(sd, list) and sd:
        for i, item in enumerate(sd, 1):
            if not isinstance(item, dict):
                continue
            idx = int(item.get("index", i) or i)
            csv_name = item.get("csv_file") or ("flight.csv" if idx == 1 else f"flight_{idx}.csv")
            bbl_name = item.get("bbl_file") or ("flight.bbl" if idx == 1 else f"flight_{idx}.bbl")
            specs.append({"index": idx, "csv_name": csv_name, "bbl_name": bbl_name,
                          "csv": d / csv_name, "bbl": d / bbl_name, "info": item})
    if not specs:
        idxs = set()
        if d.exists():
            for p in d.iterdir():
                m = re.match(r"^flight(?:_(\d+))?\.(?:csv|bbl)$", p.name)
                if m:
                    idxs.add(int(m.group(1) or 1))
        for i in sorted(idxs):
            csv_name = "flight.csv" if i == 1 else f"flight_{i}.csv"
            bbl_name = "flight.bbl" if i == 1 else f"flight_{i}.bbl"
            specs.append({"index": i, "csv_name": csv_name, "bbl_name": bbl_name,
                          "csv": d / csv_name, "bbl": d / bbl_name, "info": {}})
    if not specs:
        specs = [{"index": 1, "csv_name": "flight.csv", "bbl_name": "flight.bbl",
                  "csv": d / "flight.csv", "bbl": d / "flight.bbl", "info": {}}]
    present = [s for s in specs if s["csv"].exists() or s["bbl"].exists()]
    return present if present else specs


def _role_from_meta(meta: dict, index: int) -> tuple[str | None, str | None]:
    role = meta.get("role")
    if role in VALID_ROLES:
        return role, "meta.role"
    seg_roles = meta.get("segment_roles")
    if isinstance(seg_roles, dict):
        r = seg_roles.get(str(index)) or seg_roles.get(index)
        if r in VALID_ROLES:
            return r, "meta.segment_roles"
    if isinstance(seg_roles, list) and 1 <= index <= len(seg_roles):
        r = seg_roles[index - 1]
        if r in VALID_ROLES:
            return r, "meta.segment_roles"
    return None, None


def load_session_segments(session_dir: str | Path, *,
                          gyro_sign=(1.0, -1.0, -1.0)) -> list[dict]:
    """Load all flight segments of one session directory as separate sessions."""
    d = Path(session_dir)
    meta = _read_meta(d)
    specs = _segment_specs(d, meta)
    out: list[dict] = []
    multi = len(specs) > 1
    for spec in specs:
        idx = int(spec["index"])
        trace = _load_trace(spec["csv"] if spec["csv"].exists() else None,
                            spec["bbl"] if spec["bbl"].exists() else None,
                            gyro_sign=gyro_sign)
        info = spec["info"] if isinstance(spec["info"], dict) else {}
        seg_meta = dict(meta)
        if multi or info:
            seg_meta["segment_index"] = idx
            seg_meta["segment_count"] = len(specs)
            if "end_reason" in info:
                seg_meta["end_reason"] = info.get("end_reason")
                seg_meta["segment_end_reason"] = info.get("end_reason")
            if "closed" in info:
                seg_meta["closed"] = bool(info.get("closed"))
            if "rows" in info:
                seg_meta["segment_rows"] = info.get("rows")
            if "duration_ms" in info:
                seg_meta["segment_duration_ms"] = info.get("duration_ms")
            if "index" in info:
                seg_meta["segment_index"] = int(info.get("index") or idx)
        if multi:
            seg_meta["parent_session"] = d.name
            if str(seg_meta.get("end_reason") or "") == "limit":
                seg_meta["limit_reached"] = True
        role, role_source = _role_from_meta(seg_meta, idx)
        if multi:
            sid = f"{d.name}-s{idx}"
        else:
            sid = d.name
        session = {
            "id": sid,
            "path": str(d),
            "session_dir": str(d),
            "segment_index": idx,
            "segment_count": len(specs),
            "segment_end_reason": info.get("end_reason") if info else meta.get("end_reason"),
            "csv_file": spec["csv_name"],
            "bbl_file": spec["bbl_name"],
            "meta": seg_meta,
            "manifest": _parse_manifest(d / "manifest.json"),
            "role": role,
            "role_source": role_source,
            **trace,
        }
        out.append(session)
    return out


def load_session(session_dir: str | Path, *, gyro_sign=(1.0, -1.0, -1.0)) -> dict:
    """Load one session directory (first segment if multi-segment)."""
    sess = load_session_segments(session_dir, gyro_sign=gyro_sign)
    if not sess:
        raise SessionError(f"{session_dir}: no sessions found")
    return sess[0]


def load_profile(path: str | Path | None) -> dict:
    """Load a BF profile JSON (PID/FF/TPA/AG/filters/limits) with defaults filled."""
    from . import config as _cfg
    prof = _cfg.default_profile()
    source = "bf_4.5.1_defaults"
    if path is not None:
        p = Path(path)
        try:
            raw = json.loads(p.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as exc:
            raise SessionError(f"cannot read profile {p}: {exc}") from exc
        if not isinstance(raw, dict):
            raise SessionError(f"profile {p}: root must be an object")
        _merge_profile(prof, raw)
        source = str(p)
    prof["_source"] = source
    return prof


_PROFILE_ALIASES = {
    "p": "pid_p", "i": "pid_i", "d": "pid_d", "ff": "pid_ff",
    "dmin": "d_min", "tpa_rate": "tpa_rate_pct", "tpa_breakpoint": "tpa_breakpoint_us",
    "iterm_relax_cutoff": "iterm_relax_cutoff_hz",
    "anti_gravity": "anti_gravity_gain",
    "gyro_lpf1_max": "gyro_lpf1_max_hz", "gyro_lpf1_min": "gyro_lpf1_min_hz",
    "dterm_lpf1_max": "dterm_lpf1_max_hz", "dterm_lpf1_min": "dterm_lpf1_min_hz",
    "yaw_lpf": "yaw_lpf_hz", "pidsum_limit": "pid_sum_limit",
    "pidsum_limit_yaw": "pid_sum_limit_yaw", "iterm": "iterm_limit",
}


def _merge_profile(prof: dict, raw: dict) -> None:
    for k, v in raw.items():
        if k.startswith("_"):
            continue
        key = _PROFILE_ALIASES.get(k, k)
        if key not in prof:
            # unknown keys are preserved with warning-free pass-through under extensions
            prof.setdefault("extensions", {})[key] = v
            continue
        base = prof[key]
        if isinstance(base, list):
            if not isinstance(v, list) or len(v) != len(base):
                continue
            prof[key] = [float(x) for x in v]
        elif isinstance(base, str):
            prof[key] = str(v)
        elif isinstance(base, (int, float)) and not isinstance(base, bool):
            try:
                prof[key] = float(v)
            except (TypeError, ValueError):
                pass
        else:
            prof[key] = v
    if isinstance(raw.get("profile_version"), str):
        prof["profile_version"] = raw["profile_version"]
    if isinstance(raw.get("extensions"), dict):
        prof.setdefault("extensions", {}).update(raw["extensions"])


def _load_roles_map(base: Path) -> dict:
    path = base / "roles.json"
    if not path.exists():
        return {}
    try:
        raw = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return {}
    if isinstance(raw, dict):
        roles = raw.get("roles") if isinstance(raw.get("roles"), dict) else raw
        return roles if isinstance(roles, dict) else {}
    return {}


def load_sessions_dir(path: str | Path, *, gyro_sign=(1.0, -1.0, -1.0)) -> list[dict]:
    """Load all sessions under a directory (multi-segment folders expanded).

    Optional ``roles.json`` maps session ids (or folder names for one-segment
    sessions, or ``<folder>#s<index>``) to train/validation/holdout.
    """
    base = Path(path)
    if not base.exists():
        raise SessionError(f"sessions dir not found: {base}")
    roles_map = _load_roles_map(base)
    dirs = sorted([p for p in base.iterdir() if p.is_dir() and (
        (p / "meta.json").exists() or (p / "flight.bbl").exists() or (p / "flight.csv").exists())],
        key=lambda p: p.name)
    sessions: list[dict] = []
    for p in dirs:
        segments = load_session_segments(p, gyro_sign=gyro_sign)
        for s in segments:
            role = None
            source = None
            keys = [s["id"], f"{p.name}#s{s['segment_index']}"]
            if s["segment_count"] == 1:
                keys.append(p.name)
            for key in keys:
                r = roles_map.get(key)
                if r in VALID_ROLES:
                    role, source = r, "roles.json"
                    break
            if role is None and s.get("role") in VALID_ROLES:
                role, source = s["role"], s.get("role_source") or "meta"
            s["role"] = role
            s["role_source"] = source
            sessions.append(s)
    if not sessions:
        raise SessionError(f"no sessions found under {base}")
    return sessions
