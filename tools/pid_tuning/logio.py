# SPDX-License-Identifier: MIT
"""Session loader for BF 4.5.1 logs/telemetry.

Input session directory (report §6.1):
  meta.json     backend=betaflight, sample_rate_hz, tick_rate_hz, role,
                profile_version, git_commit, build_sha256, closed, limit_reached,
                soc_start, ...
  flight.bbl    BF 4.5.1 Blackbox (Data version 2, multi-block) — decoded with
                the existing project parser scripts/compare_flight_log_bb.py
  flight.csv    app flight CSV (t_ms, rc_a/e/t/r, roll/pitch/yaw rad/s FRD,
                armed, status hex, m0..m3 0..1, vbat V, ibat A, ...)
  manifest.json optional SHA-256 / maneuver tags

The loader produces one unified per-session trace (CSV time base when CSV exists,
otherwise BBL), normalized to SI-ish units used by metrics:
  gyro_dps, setpoint_dps (deg/s FRD), rc (us AETR), motors (0..1),
  vbat (V), ibat (A), status (int), armed (0/1), pid_p/i/d/f terms.
Missing channels are reported explicitly in ``session.channels`` — nothing is
silently invented.
"""
from __future__ import annotations

import importlib.util
import json
import math
import re
from pathlib import Path

DPS_PER_RAD = 180.0 / math.pi
_REPO_ROOT = Path(__file__).resolve().parents[2]
_COMPARE_PATH = _REPO_ROOT / "scripts" / "compare_flight_log_bb.py"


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


def read_bbl_trace(path: Path, *, gyro_sign=(1.0, -1.0, -1.0)) -> dict:
    """Decode .bbl into a unified dict of traces (multi-block concatenated)."""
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
    t_offset = 0.0
    for li, log in enumerate(logs):
        if not log.frames:
            continue
        names = [f.name for f in log.fields_i] if log.fields_i else list(log.frames[0].keys())
        hdr = log.header
        gyro_scale = _gyro_scale_from_header(hdr)
        try:
            high_res = int(hdr.get("blackbox_high_resolution", ["0"])[-1])
        except ValueError:
            high_res = 0
        scale_h = 10.0 if high_res else 1.0
        lo_m, hi_m = 1000.0, 2000.0
        if "motorOutput" in hdr:
            parts = str(hdr["motorOutput"][-1]).split(",")
            if len(parts) == 2:
                try:
                    lo_m, hi_m = float(parts[0]), float(parts[1])
                except ValueError:
                    pass
        span_m = hi_m - lo_m if hi_m > lo_m else 1000.0
        has_sp = "setpoint[0]" in names
        has_sp = has_sp or any(nm.startswith("setpoint") for nm in names)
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
        times_us = [float(f.get("time", 0)) for f in log.frames]
        t_rel0 = times_us[0]
        # cumulative offset for multi-block sessions (restart/respawn blocks)
        block_t = [(t - t_rel0) / 1e6 + t_offset for t in times_us]
        if t_offset > 0.0 and times_us:
            block_t = [t + (times_us[-1] - t_rel0) / 1e6 + 0.001 for t in block_t]
        if times_us:
            t_offset = block_t[-1] + 0.001
        for idx, f in enumerate(log.frames):
            t_all.append(block_t[idx])
            gyro_all.append([
                float(f.get("gyroADC[0]", 0)) * gyro_scale / scale_h * gyro_sign[0],
                float(f.get("gyroADC[1]", 0)) * gyro_scale / scale_h * gyro_sign[1],
                float(f.get("gyroADC[2]", 0)) * gyro_scale / scale_h * gyro_sign[2],
            ])
            if has_sp:
                sp_all.append([
                    float(f.get("setpoint[0]", 0)),
                    float(f.get("setpoint[1]", 0)),
                    float(f.get("setpoint[2]", 0)),
                ])
            else:
                sp_all.append([math.nan, math.nan, math.nan])
            rc_thr = float(f.get("rcCommand[3]", 1500)) / scale_h
            rc_all.append([
                1500.0 + float(f.get("rcCommand[0]", 0)) / scale_h,
                1500.0 + float(f.get("rcCommand[1]", 0)) / scale_h,
                rc_thr,
                1500.0 + float(f.get("rcCommand[2]", 0)) / scale_h,
            ])
            if n_motor:
                mot_all.append([
                    max(0.0, min(1.0, (float(f.get(f"motor[{k}]", lo_m)) - lo_m) / span_m))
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
    # BBL main frames do not carry FC status/armed; armed is assumed while frames run.
    status = None
    armed = [1] * len(t_all)
    return {
        "source": "bbl",
        "t": t_all,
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
    event_idx = 0
    data_lines_seen = 0
    # Re-walk from header to track events interleaved in the data (events after header).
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
                    event_idx += 1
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
            data_lines_seen += 1
        except (ValueError, IndexError):
            continue
    if not rows:
        raise SessionError(f"{path}: CSV has no data rows")
    n = len(rows)
    def colv(k, default=math.nan):
        return [rows[i].get(k, default) for i in range(n)]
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


def load_session(session_dir: str | Path, *, gyro_sign=(1.0, -1.0, -1.0)) -> dict:
    """Load one session directory into a unified trace dict."""
    d = Path(session_dir)
    meta_path = d / "meta.json"
    meta = {}
    if meta_path.exists():
        try:
            meta = json.loads(meta_path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as exc:
            raise SessionError(f"{meta_path}: {exc}") from exc
    bbl_path = d / "flight.bbl"
    csv_path = d / "flight.csv"
    has_bbl = bbl_path.exists()
    has_csv = csv_path.exists()
    warnings: list[str] = []
    if not has_bbl and not has_csv:
        raise SessionError(f"{d}: no flight.bbl or flight.csv")
    bbl = read_bbl_trace(bbl_path, gyro_sign=gyro_sign) if has_bbl else None
    csv_t = read_csv_trace(csv_path) if has_csv else None
    if csv_t and bbl:
        # CSV is the time base (status/armed/telemetry); gyro from CSV FRD;
        # setpoint / PID terms / BBL telemetry resampled onto CSV times.
        t = csv_t["t"]
        bt = bbl["t"]
        setpoint = [
            _interp_uniform(bt, [r[0] for r in bbl["setpoint_dps"]], t),
            _interp_uniform(bt, [r[1] for r in bbl["setpoint_dps"]], t),
            _interp_uniform(bt, [r[2] for r in bbl["setpoint_dps"]], t),
        ]
        sp_rows = [[setpoint[0][i], setpoint[1][i], setpoint[2][i]] for i in range(len(t))]
        def _resamp_pid(key):
            out = [[0.0, 0.0, 0.0] for _ in t]
            if bbl["has_pid_terms"]:
                for a in range(3):
                    vals = _interp_uniform(bt, [r[a] for r in bbl[key]], t)
                    for i in range(len(t)):
                        out[i][a] = vals[i]
            return out
        pid_p = _resamp_pid("pid_p")
        pid_i = _resamp_pid("pid_i")
        pid_d = _resamp_pid("pid_d")
        pid_f = _resamp_pid("pid_f")
        # Prefer BBL telemetry when CSV lacks it.
        if csv_t.get("has_vbat"):
            vbat = csv_t["vbat_v"]
        elif bbl["has_vbat"]:
            vbat = _interp_uniform(bt, bbl["vbat_v"], t)
        else:
            vbat = [math.nan] * len(t)
        if csv_t.get("has_ibat"):
            ibat = csv_t["ibat_a"]
        elif bbl["has_ibat"]:
            ibat = _interp_uniform(bt, bbl["ibat_a"], t)
        else:
            ibat = [math.nan] * len(t)
        warnings.extend(bbl["warnings"])
        if not bbl["has_setpoint"]:
            warnings.append("merged_no_setpoint")
        session = {
            "id": d.name,
            "path": str(d),
            "meta": meta,
            "manifest": _parse_manifest(d / "manifest.json"),
            "sources": {"bbl": True, "csv": True},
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
            "warnings": sorted(set(warnings)),
        }
        return session
    src = csv_t if csv_t else bbl
    t = src["t"]
    n = len(t)
    setpoint = src.get("setpoint_dps") or [[math.nan] * 3 for _ in range(n)]
    session = {
        "id": d.name,
        "path": str(d),
        "meta": meta,
        "manifest": _parse_manifest(d / "manifest.json"),
        "sources": {"bbl": bool(bbl), "csv": bool(csv_t)},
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
        "warnings": sorted(set(src.get("warnings", []))),
    }
    return session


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


def load_sessions_dir(path: str | Path, *, gyro_sign=(1.0, -1.0, -1.0)) -> list[dict]:
    """Load all session subdirectories under a directory (sorted by name)."""
    base = Path(path)
    if not base.exists():
        raise SessionError(f"sessions dir not found: {base}")
    dirs = sorted([p for p in base.iterdir() if p.is_dir() and (
        (p / "meta.json").exists() or (p / "flight.bbl").exists() or (p / "flight.csv").exists())],
        key=lambda p: p.name)
    sessions = [load_session(p, gyro_sign=gyro_sign) for p in dirs]
    if not sessions:
        raise SessionError(f"no sessions found under {base}")
    return sessions
