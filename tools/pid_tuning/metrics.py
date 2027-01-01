# SPDX-License-Identifier: MIT
"""Deterministic log metrics for the universal PID tuning pipeline (T-223).

All metric definitions are drone-agnostic (report §5.3): detector parameters
are versioned algorithm constants, never class thresholds.  Provides:
  * segmentation (armed/clean segments, crash/respawn windows, overflow and
    anomaly episode exclusion, edge trim);
  * automatic gyro↔setpoint sign verification;
  * step / release / rebound events with overshoot, t90, settle, latency,
    zero crossings and bootstrap 95 % CI;
  * tracking error metrics; motor saturation; I-term / PID-sum near-limit;
  * battery current/sag metrics;
  * Welch PSD (Hann, 50 % overlap, pure-Python radix-2 FFT), bands as fractions
    of Nyquist, own noise floor, narrow-band peak detection, hf second difference.
"""
from __future__ import annotations

import cmath
import math
from . import DETECTOR_VERSION

AXES = ("roll", "pitch", "yaw")
AXIS_INDEX = {"roll": 0, "pitch": 1, "yaw": 2}


class DeterministicRng:
    """Small splitmix64-based PRNG (version-stable bootstrap/PRNG)."""

    def __init__(self, seed: int):
        self.state = (int(seed) & 0xFFFFFFFFFFFFFFFF) or 0x9E3779B97F4A7C15

    def next_u64(self) -> int:
        self.state = (self.state + 0x9E3779B97F4A7C15) & 0xFFFFFFFFFFFFFFFF
        z = self.state
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & 0xFFFFFFFFFFFFFFFF
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & 0xFFFFFFFFFFFFFFFF
        return (z ^ (z >> 31)) & 0xFFFFFFFFFFFFFFFF

    def random(self) -> float:
        return self.next_u64() / float(1 << 64)

    def randrange(self, n: int) -> int:
        if n <= 0:
            return 0
        return self.next_u64() % n


def mean(vals) -> float:
    vals = list(vals)
    if not vals:
        return 0.0
    return sum(vals) / len(vals)


def median(vals) -> float:
    vals = sorted(vals)
    n = len(vals)
    if n == 0:
        return 0.0
    if n % 2 == 1:
        return float(vals[n // 2])
    return 0.5 * (vals[n // 2 - 1] + vals[n // 2])


def quantile(vals, p: float) -> float:
    vals = sorted(vals)
    n = len(vals)
    if n == 0:
        return 0.0
    if n == 1:
        return float(vals[0])
    pos = max(0.0, min(1.0, p)) * (n - 1)
    lo = int(math.floor(pos))
    hi = int(math.ceil(pos))
    if lo == hi:
        return float(vals[lo])
    a = pos - lo
    return vals[lo] * (1.0 - a) + vals[hi] * a


def rms(vals) -> float:
    vals = list(vals)
    if not vals:
        return 0.0
    return math.sqrt(sum(v * v for v in vals) / len(vals))


def pearson(xs, ys) -> float | None:
    n = len(xs)
    if n < 3:
        return None
    mx = sum(xs) / n
    my = sum(ys) / n
    sx = 0.0
    sy = 0.0
    cov = 0.0
    for x, y in zip(xs, ys):
        dx = x - mx
        dy = y - my
        sx += dx * dx
        sy += dy * dy
        cov += dx * dy
    if sx <= 0.0 or sy <= 0.0:
        return None
    return cov / math.sqrt(sx * sy)


def stat_block(vals, *, ci_level: float, samples: int, seed: int, min_events: int) -> dict:
    vals = [float(v) for v in vals if v is not None and not math.isnan(float(v))]
    n = len(vals)
    out = {
        "n": n,
        "mean": round(mean(vals), 6),
        "median": round(median(vals), 6),
        "p90": round(quantile(vals, 0.90), 6),
        "max": round(max(vals), 6) if vals else 0.0,
        "ci95": None,
        "low_sample": n < min_events,
    }
    if n > 0 and samples > 0:
        rng = DeterministicRng(seed)
        means = []
        for _ in range(samples):
            s = 0.0
            for _ in range(n):
                s += vals[rng.randrange(n)]
            means.append(s / n)
        lo_p = (1.0 - ci_level) / 2.0
        hi_p = 1.0 - lo_p
        out["ci95"] = [round(quantile(means, lo_p), 6), round(quantile(means, hi_p), 6)]
    return out


# --------------------------------------------------------------------------
# Welch PSD (pure stdlib radix-2 FFT)
# --------------------------------------------------------------------------
def _next_pow2(n: int) -> int:
    p = 1
    while p < n:
        p <<= 1
    return p


def _fft(a: list[complex], invert: bool = False) -> list[complex]:
    n = len(a)
    if n <= 1:
        return list(a)
    j = 0
    for i in range(1, n):
        bit = n >> 1
        while j & bit:
            j ^= bit
            bit >>= 1
        j ^= bit
        if i < j:
            a[i], a[j] = a[j], a[i]
    length = 2
    while length <= n:
        ang = 2.0 * math.pi / length * (1.0 if invert else -1.0)
        wlen = complex(math.cos(ang), math.sin(ang))
        for i in range(0, n, length):
            w = 1.0 + 0.0j
            half = length // 2
            for k in range(half):
                u = a[i + k]
                v = a[i + k + half] * w
                a[i + k] = u + v
                a[i + k + half] = u - v
                w *= wlen
        length <<= 1
    if invert:
        for i in range(n):
            a[i] /= n
    return a


def welch_psd(signals: list[list[float]], fs: float, window_s: float,
              overlap: float) -> tuple[list[float], list[float], int]:
    """Averaged one-sided Welch PSD over a list of clean segment signals."""
    nper_target = _next_pow2(max(8, int(round(fs * window_s))))
    # choose the closest power of two not exceeding the longest segment
    max_len = max((len(s) for s in signals), default=0)
    nper = nper_target
    while nper > max_len and nper > 64:
        nper >>= 1
    if nper < 16 or max_len < 16:
        return [], [], 0
    # choose power of two closest to target but <= max_len; if target*0.75 <= max_len use target
    if nper_target <= max_len:
        nper = nper_target
    step = max(1, int(round(nper * (1.0 - overlap))))
    win = [0.5 - 0.5 * math.cos(2.0 * math.pi * i / (nper - 1)) for i in range(nper)]
    win_energy = sum(w * w for w in win)
    psd = [0.0] * (nper // 2 + 1)
    nwin = 0
    for sig in signals:
        n = len(sig)
        if n < nper:
            # zero-pad short segment only when it is at least half window
            if n < max(16, nper // 2):
                continue
            seg = list(sig) + [0.0] * (nper - n)
            frames = [seg]
        else:
            frames = []
            start = 0
            while start + nper <= n:
                frames.append(sig[start:start + nper])
                start += step
        for fr in frames:
            mu = sum(fr) / len(fr)
            arr = [complex((fr[i] - mu) * win[i], 0.0) for i in range(nper)]
            spec = _fft(arr, invert=False)
            # scale: single-sided periodogram = |X|^2 / (fs * sum(w^2))
            for k in range(nper // 2 + 1):
                val = (spec[k].real * spec[k].real + spec[k].imag * spec[k].imag)
                val /= (fs * win_energy)
                if 0 < k < nper // 2:
                    val *= 2.0
                psd[k] += val
            nwin += 1
    if nwin == 0:
        return [], [], 0
    psd = [v / nwin for v in psd]
    freqs = [k * fs / nper for k in range(nper // 2 + 1)]
    return freqs, psd, nper


def band_rms(freqs: list[float], psd: list[float], f_lo: float, f_hi: float) -> float:
    if len(freqs) < 2:
        return 0.0
    df = freqs[1] - freqs[0]
    total = 0.0
    for k, f in enumerate(freqs):
        if k == 0:
            continue
        if f_lo <= f <= f_hi if f_hi >= freqs[-1] else f_lo <= f < f_hi:
            total += psd[k] * df
    return math.sqrt(max(0.0, total))


def detect_peaks(freqs: list[float], psd: list[float], noise_floor: float,
                 min_hz: float, ratio: float, prominence_ratio: float) -> list[dict]:
    if len(freqs) < 5 or noise_floor <= 0.0:
        return []
    df = freqs[1] - freqs[0]
    peaks: list[dict] = []
    for k in range(1, len(freqs) - 1):
        f = freqs[k]
        if f < min_hz:
            continue
        if not (psd[k] >= psd[k - 1] and psd[k] >= psd[k + 1]):
            continue
        if psd[k] <= ratio * noise_floor:
            continue
        # local prominence over +-25 Hz excluding +-3 bins around peak
        span = max(3, int(round(25.0 / df)))
        local = []
        for j in range(max(1, k - span), min(len(freqs), k + span + 1)):
            if abs(j - k) <= 3:
                continue
            local.append(psd[j])
        loc_med = median(local) if local else noise_floor
        prom = psd[k] / max(loc_med, noise_floor)
        if prom < prominence_ratio:
            continue
        peaks.append({
            "freq_hz": round(f, 3),
            "psd_ratio": round(psd[k] / max(noise_floor, 1e-30), 3),
            "prominence": round(prom, 3),
        })
    peaks.sort(key=lambda p: (-p["psd_ratio"], p["freq_hz"]))
    # merge peaks closer than 10 Hz keeping the stronger
    merged: list[dict] = []
    for p in peaks:
        if any(abs(p["freq_hz"] - q["freq_hz"]) < 10.0 for q in merged):
            continue
        merged.append(p)
        if len(merged) >= 3:
            break
    return merged


# --------------------------------------------------------------------------
# Segmentation and per-session metrics
# --------------------------------------------------------------------------
def _collect_excluded_intervals(session: dict, cfg: dict) -> list[tuple[float, float]]:
    det = cfg["detector"]
    intervals: list[tuple[float, float]] = []
    pre = det["crash_pre_ms"] / 1000.0
    post = det["crash_post_ms"] / 1000.0
    crash_ts: list[float] = []
    for ev in session.get("events", []):
        txt = str(ev.get("text", ""))
        t = ev.get("t_s")
        if t is None:
            continue
        low = txt.lower()
        if "crash" in low or "respawn" in low or "restart" in low:
            intervals.append((t - pre, t + post))
            if "crash" in low:
                crash_ts.append(t)
    return intervals


def _in_intervals(t: float, intervals: list[tuple[float, float]]) -> bool:
    for a, b in intervals:
        if a <= t <= b:
            return True
    return False


def _make_clean_segments(session: dict, ex_intervals: list[tuple[float, float]],
                         anomaly_intervals: list[tuple[float, float]],
                         det: dict, gyro_limit_dps: float) -> tuple[list[dict], dict]:
    t = session["t"]
    n = len(t)
    gyro = session["gyro_dps"]
    sp = session["setpoint_dps"]
    rc = session["rc"]
    motors = session["motors"]
    vbat = session["vbat_v"]
    ibat = session["ibat_a"]
    status = session.get("status")
    armed = session.get("armed") or [1] * n
    pid_p = session.get("pid_p") or [[math.nan] * 3 for _ in range(n)]
    pid_i = session.get("pid_i") or [[math.nan] * 3 for _ in range(n)]
    pid_d = session.get("pid_d") or [[math.nan] * 3 for _ in range(n)]
    pid_f = session.get("pid_f") or [[math.nan] * 3 for _ in range(n)]
    soc = session.get("soc") or [math.nan] * n
    cell_v_min = session.get("cell_v_min_v") or [math.nan] * n
    check_sp = bool(session.get("has_setpoint", False))
    overflow_bit = det["overflow_status_bit"]
    overflow_rows = 0
    anomaly_rows = 0
    nan_setpoint_rows = 0
    clean_mask = [True] * n
    for i in range(n):
        if armed is not None and not armed[i]:
            clean_mask[i] = False
            continue
        if _in_intervals(t[i], ex_intervals) or _in_intervals(t[i], anomaly_intervals):
            clean_mask[i] = False
            continue
        if status is not None and (int(status[i]) & overflow_bit):
            overflow_rows += 1
            clean_mask[i] = False
            continue
        if check_sp:
            spv = sp[i]
            if spv is None or any(v is None or v != v for v in spv):
                nan_setpoint_rows += 1
                clean_mask[i] = False
                continue
        g = gyro[i]
        if max(abs(g[0]), abs(g[1]), abs(g[2])) >= gyro_limit_dps:
            anomaly_rows += 1
            clean_mask[i] = False
            continue
    # segments: contiguous clean runs, split on time gaps > max(0.1 s, 5*median dt)
    dt_med = _median_dt(t) or 0.001
    gap = max(0.1, 5.0 * dt_med)
    segments: list[dict] = []
    i = 0
    trim_s = det["edge_trim_ms"] / 1000.0
    min_len_s = det["min_segment_ms"] / 1000.0
    while i < n:
        if not clean_mask[i]:
            i += 1
            continue
        j = i
        while j + 1 < n and clean_mask[j + 1] and (t[j + 1] - t[j]) <= gap:
            j += 1
        t0, t1 = t[i], t[j]
        # trim edges
        ts = i
        while ts <= j and (t[ts] - t0) < trim_s:
            ts += 1
        te = j
        while te >= ts and (t1 - t[te]) < trim_s:
            te -= 1
        if te > ts and (t[te] - t[ts]) >= min_len_s:
            seg = {
                "t": [t[k] - t[ts] for k in range(ts, te + 1)],
                "gyro": [gyro[k] for k in range(ts, te + 1)],
                "sp": [sp[k] for k in range(ts, te + 1)],
                "rc": [rc[k] for k in range(ts, te + 1)],
                "motors": [motors[k] for k in range(ts, te + 1)],
                "vbat": [vbat[k] for k in range(ts, te + 1)],
                "ibat": [ibat[k] for k in range(ts, te + 1)],
                "status": [status[k] for k in range(ts, te + 1)] if status is not None else None,
                "pid_p": [pid_p[k] for k in range(ts, te + 1)],
                "pid_i": [pid_i[k] for k in range(ts, te + 1)],
                "pid_d": [pid_d[k] for k in range(ts, te + 1)],
                "pid_f": [pid_f[k] for k in range(ts, te + 1)],
                "soc": [soc[k] for k in range(ts, te + 1)],
                "cell_v_min": [cell_v_min[k] for k in range(ts, te + 1)],
            }
            segments.append(seg)
        i = j + 1
    info = {
        "overflow_rows": overflow_rows,
        "anomaly_gyro_rows": anomaly_rows,
        "nan_setpoint_rows": nan_setpoint_rows,
        "excluded_rows": sum(1 for v in clean_mask if not v),
    }
    return segments, info


def _median_dt(t: list[float]) -> float:
    if len(t) < 2:
        return 0.0
    diffs = [t[i + 1] - t[i] for i in range(len(t) - 1) if t[i + 1] > t[i]]
    if not diffs:
        return 0.0
    diffs.sort()
    return diffs[len(diffs) // 2]


def _flatten(segments: list[dict], key: str, axis: int | None = None):
    out = []
    for seg in segments:
        if axis is None:
            out.extend(seg[key])
        else:
            out.extend(row[axis] for row in seg[key])
    return out


def _sign_correct(segments: list[dict], det: dict) -> list[int]:
    signs = [1, 1, 1]
    for a in range(3):
        xs = _flatten(segments, "sp", a)
        ys = _flatten(segments, "gyro", a)
        pairs = [(x, y) for x, y in zip(xs, ys)
                 if x is not None and y is not None and not math.isnan(x) and not math.isnan(y)
                 and abs(x) >= det["step_min_dps"]]
        if len(pairs) < 10:
            continue
        c = pearson([p[0] for p in pairs], [p[1] for p in pairs])
        if c is not None and c <= -det["sign_corr_min_abs"]:
            signs[a] = -1
            for seg in segments:
                for row in seg["gyro"]:
                    row[a] = -row[a]
    return signs


def _detect_step_events(segments: list[dict], det: dict) -> list[dict]:
    events: list[dict] = []
    plateau_s = det["step_plateau_ms"] / 1000.0
    min_amp = det["step_min_dps"]
    rel_tol = det["step_plateau_rel_tol"]
    abs_tol = det["step_plateau_abs_tol_dps"]
    for si, seg in enumerate(segments):
        t = seg["t"]
        n = len(t)
        if n < 4:
            continue
        dt = _median_dt(t)
        if dt <= 0:
            continue
        for a in range(3):
            sp = [row[a] for row in seg["sp"]]
            gy = [row[a] for row in seg["gyro"]]
            i = 0
            while i < n:
                val = sp[i]
                if val is None or math.isnan(val) or abs(val) < min_amp:
                    i += 1
                    continue
                sgn = 1.0 if val > 0 else -1.0
                # grow a plateau: same sign, |sp|>=min_amp, within tolerance of start amplitude
                ref = val
                tol = max(abs_tol, rel_tol * abs(ref))
                j = i
                while j + 1 < n:
                    nv = sp[j + 1]
                    if nv is None or math.isnan(nv) or (nv > 0) != (ref > 0):
                        break
                    if abs(nv) < min_amp:
                        break
                    if abs(nv - ref) > tol:
                        # allow if the plateau re-centers gradually (mean shift)
                        if abs(nv - sp[j]) > tol:
                            break
                        ref = 0.5 * (ref + nv)
                        tol = max(abs_tol, rel_tol * abs(ref))
                    j += 1
                dur = t[j] - t[i]
                if dur < plateau_s:
                    i = j + 1
                    continue
                sp_abs = abs(sum(sp[k] for k in range(i, j + 1)) / (j - i + 1))
                # response window: until 250 ms after plateau end
                tend = t[j] + 0.250
                k_end = j
                while k_end + 1 < n and t[k_end + 1] <= tend:
                    k_end += 1
                gdir = [gy[k] * sgn for k in range(i, k_end + 1)]
                peak = max(gdir) if gdir else 0.0
                os_pct = max(0.0, (peak - sp_abs) / sp_abs * 100.0)
                # t90 / latency
                t90 = None
                latency = None
                for k in range(i, k_end + 1):
                    gv = gy[k] * sgn
                    if latency is None and gv >= 0.10 * sp_abs:
                        latency = (t[k] - t[i]) * 1000.0
                    if t90 is None and gv >= 0.90 * sp_abs:
                        t90 = (t[k] - t[i]) * 1000.0
                        break
                # settle ±tol: earliest sample from which error stays within tol
                def settle_time(tol_frac: float):
                    within = [abs(gy[k] * sgn - sp_abs) <= tol_frac * sp_abs
                              for k in range(i, k_end + 1)]
                    last_out = -1
                    for idx, ok in enumerate(within):
                        if not ok:
                            last_out = idx
                    if last_out == len(within) - 1:
                        return (t[k_end] - t[i]) * 1000.0
                    idx = last_out + 1
                    return (t[i + idx] - t[i]) * 1000.0
                settle = settle_time(det["step_settle_tol"])
                settle5 = settle_time(det["step_settle_fine_tol"])
                # zero crossings of error around sp_abs after response begins
                zc = 0
                prev_side = None
                for k in range(i, k_end + 1):
                    e = gy[k] * sgn - sp_abs
                    side = 1 if e > 0 else (-1 if e < 0 else 0)
                    if side != 0 and prev_side is not None and side != prev_side:
                        zc += 1
                    if side != 0:
                        prev_side = side
                events.append({
                    "t": round(t[i], 6),
                    "seg": si,
                    "axis": AXES[a],
                    "sp_dps": round(sp_abs, 4),
                    "direction": int(sgn),
                    "os_pct": round(os_pct, 4),
                    "peak_dps": round(peak, 4),
                    "t90_ms": round(t90, 4) if t90 is not None else None,
                    "latency_ms": round(latency, 4) if latency is not None else None,
                    "settle_ms": round(settle, 4),
                    "settle5_ms": round(settle5, 4),
                    "zero_crossings": zc,
                })
                i = k_end + 1 if k_end > j else j + 1
    return events


def _detect_release_events(segments: list[dict], det: dict) -> list[dict]:
    events: list[dict] = []
    defl = det["release_deflection_us"]
    pre_s = det["release_pre_ms"] / 1000.0
    post_s = det["release_post_ms"] / 1000.0
    rc_axes = {0: "roll", 1: "pitch", 3: "yaw"}  # rc: [a(roll), e(pitch), t, r(yaw)]
    for si, seg in enumerate(segments):
        t = seg["t"]
        n = len(t)
        if n < 4:
            continue
        dt = _median_dt(t)
        if dt <= 0:
            continue
        for rc_col, ax_name in rc_axes.items():
            a = AXIS_INDEX[ax_name]
            gy = [row[a] for row in seg["gyro"]]
            rcvals = [row[rc_col] - 1500.0 for row in seg["rc"]]
            prev_deflected = False
            prev_sign = 0.0
            i = 1
            while i < n:
                v = rcvals[i]
                deflected = abs(v) >= defl
                if prev_deflected and not deflected:
                    # find t0: first sample where stick crosses center (sign change)
                    # or enters deadband after deflection
                    t0_idx = i
                    # look backwards for zero crossing between i-1 and i
                    if (v == 0 or (v > 0) != (rcvals[i - 1] > 0)):
                        t0_idx = i
                    sgn = 1.0 if prev_sign >= 0 else -1.0
                    t0 = t[t0_idx]
                    k0 = max(0, i - 1)
                    while k0 > 0 and t[t0_idx] - t[k0] < pre_s:
                        k0 -= 1
                    k1 = min(n - 1, t0_idx)
                    while k1 + 1 < n and t[k1 + 1] - t0 <= post_s:
                        k1 += 1
                    vref = max((abs(gy[k]) for k in range(k0, t0_idx + 1)), default=0.0)
                    rebound = max((-sgn * gy[k] for k in range(t0_idx, k1 + 1)), default=0.0)
                    rebound = max(0.0, rebound)
                    ratio = (rebound / vref * 100.0) if vref > 0 else 0.0
                    settle12 = (t[k1] - t0) * 1000.0
                    for k in range(t0_idx, k1 + 1):
                        if abs(gy[k]) <= 0.12 * vref:
                            settle12 = (t[k] - t0) * 1000.0
                            break
                    zc = 0
                    prev_side = None
                    for k in range(t0_idx, k1 + 1):
                        gv = gy[k]
                        side = 1 if gv > 0 else (-1 if gv < 0 else 0)
                        if side != 0 and prev_side is not None and side != prev_side:
                            zc += 1
                        if side != 0:
                            prev_side = side
                    events.append({
                        "t": round(t0, 6),
                        "seg": si,
                        "axis": ax_name,
                        "stick_before_us": round(abs(prev_sign), 3),
                        "vref_dps": round(vref, 4),
                        "rebound_dps": round(rebound, 4),
                        "rebound_ratio_pct": round(ratio, 4),
                        "settle12_ms": round(settle12, 4),
                        "zero_crossings": zc,
                    })
                    prev_deflected = False
                if deflected:
                    prev_deflected = True
                    prev_sign = v
                i += 1
    return events


def _tracking_metrics(segments: list[dict], det: dict) -> dict:
    out: dict = {}
    all_e = []
    for a, ax in enumerate(AXES):
        es = []
        gs = []
        sps = []
        for seg in segments:
            dt = _median_dt(seg["t"]) or 0.001
            for k in range(len(seg["t"])):
                spv = seg["sp"][k][a]
                if spv is None or math.isnan(spv):
                    continue
                gv = seg["gyro"][k][a]
                e = gv - spv
                es.append(e)
                gs.append(gv)
                sps.append(spv)
        if not es:
            out[ax] = {"available": False, "n": 0}
            continue
        all_e.extend(es)
        dt = _median_dt(segments[0]["t"]) if segments else 0.001
        out[ax] = {
            "available": True,
            "n": len(es),
            "rms_dps": round(rms(es), 6),
            "median_abs_dps": round(median([abs(e) for e in es]), 6),
            "p95_abs_dps": round(quantile([abs(e) for e in es], 0.95), 6),
            "max_abs_dps": round(max(abs(e) for e in es), 6),
            "iae_dps_s": round(sum(abs(e) for e in es) * dt, 6),
            "corr": round(pearson(gs, sps), 6) if pearson(gs, sps) is not None else None,
        }
    out["overall_rms_dps"] = round(rms(all_e), 6) if all_e else 0.0
    # per throttle bands (fractions of the throttle range)
    bands = []
    thr_min = det["throttle_min_us"]
    thr_max = det["throttle_max_us"]
    span = max(1e-9, thr_max - thr_min)
    for lo, hi in det["throttle_bands"]:
        band_vals = []
        for seg in segments:
            for k in range(len(seg["t"])):
                thr = seg["rc"][k][2]
                frac = (thr - thr_min) / span
                if lo <= frac < hi:
                    for a in range(3):
                        spv = seg["sp"][k][a]
                        if spv is None or math.isnan(spv):
                            continue
                        band_vals.append(abs(seg["gyro"][k][a] - spv))
        bands.append({
            "band": [lo, hi],
            "n": len(band_vals),
            "rms_abs_err_dps": round(rms(band_vals), 6),
            "p95_abs_err_dps": round(quantile(band_vals, 0.95), 6),
        })
    out["throttle_bands"] = bands
    return out


def _saturation_metrics(segments: list[dict], det: dict) -> dict:
    top_thr = det["motor_top_thr"]
    bot_thr = det["motor_bottom_thr"]
    thr_min = det["throttle_min_us"]
    thr_max = det["throttle_max_us"]
    thr_high = thr_min + det["throttle_high_frac"] * (thr_max - thr_min)
    n = 0
    top = 0
    bottom = 0
    n_high = 0
    top_high = 0
    for seg in segments:
        for k in range(len(seg["t"])):
            m = seg["motors"][k]
            if not m:
                continue
            n += 1
            if max(m) >= top_thr:
                top += 1
            if min(m) <= bot_thr:
                bottom += 1
            if seg["rc"][k][2] >= thr_high:
                n_high += 1
                if max(m) >= top_thr:
                    top_high += 1
    return {
        "rows": n,
        "thr_high_us": round(thr_high, 3),
        "high_thr_rows": n_high,
        "top_sat_frac": round(top / n, 6) if n else 0.0,
        "top_sat_high_frac": round(top_high / n_high, 6) if n_high else 0.0,
        "bottom_sat_frac": round(bottom / n, 6) if n else 0.0,
    }


def _pid_sum_metrics(segments: list[dict], profile: dict, det: dict,
                     event_intervals: list[tuple[int, float, float]] | None = None) -> dict:
    iterm_limit = float(profile.get("iterm_limit", 400.0) or 400.0)
    pidsum_limit = float(profile.get("pid_sum_limit", 500.0) or 500.0)
    pidsum_yaw_limit = float(profile.get("pid_sum_limit_yaw", 400.0) or 400.0)
    near_i = [0, 0, 0]
    near_sum = [0, 0, 0]
    near_sum_settle = [0, 0, 0]
    counts = [0, 0, 0]
    counts_settle = [0, 0, 0]
    intervals = event_intervals or []
    for si, seg in enumerate(segments):
        si_intervals = [(a, b) for (seg_i, a, b) in intervals if seg_i == si]
        for k in range(len(seg["t"])):
            sp = seg["sp"][k]
            pid_i = seg["pid_i"][k]
            pid_p = seg["pid_p"][k]
            pid_d = seg["pid_d"][k]
            pid_f = seg["pid_f"][k]
            if any(v is None or math.isnan(v) for v in pid_i):
                continue
            if any(v is None or math.isnan(v) for v in pid_p):
                pid_p = [0.0, 0.0, 0.0]
            if any(v is None or math.isnan(v) for v in pid_d):
                pid_d = [0.0, 0.0, 0.0]
            if any(v is None or math.isnan(v) for v in pid_f):
                pid_f = [0.0, 0.0, 0.0]
            tk = seg["t"][k]
            in_event = any(a <= tk <= b for a, b in si_intervals)
            settled = (not in_event) and all(
                sp[a] is not None and not math.isnan(sp[a])
                and abs(sp[a]) < det["pid_sum_settle_dps"] for a in range(3))
            for a in range(3):
                counts[a] += 1
                if abs(pid_i[a]) >= det["iterm_near_frac"] * iterm_limit:
                    near_i[a] += 1
                s = (pid_p[a] if not math.isnan(pid_p[a]) else 0.0) + pid_i[a]
                s += (pid_d[a] if not math.isnan(pid_d[a]) else 0.0)
                s += (pid_f[a] if not math.isnan(pid_f[a]) else 0.0)
                lim = pidsum_yaw_limit if a == 2 else pidsum_limit
                if abs(s) >= det["pid_sum_near_frac"] * lim:
                    near_sum[a] += 1
                if settled:
                    counts_settle[a] += 1
                    if abs(s) >= det["pid_sum_near_frac"] * lim:
                        near_sum_settle[a] += 1
    any_pid = any(c > 0 for c in counts)
    frac_i = {AXES[a]: round(near_i[a] / counts[a], 6) if counts[a] else 0.0 for a in range(3)}
    frac_s = {AXES[a]: round(near_sum[a] / counts[a], 6) if counts[a] else 0.0 for a in range(3)}
    frac_ss = {AXES[a]: round(near_sum_settle[a] / counts_settle[a], 6)
               if counts_settle[a] else 0.0 for a in range(3)}
    return {
        "available": any_pid,
        "iterm_limit": iterm_limit,
        "pid_sum_limit": pidsum_limit,
        "pid_sum_limit_yaw": pidsum_yaw_limit,
        "near_frac": frac_i,
        "near_frac_max": round(max(frac_i.values()), 6) if any_pid else 0.0,
        "pidsum_near_frac": frac_s,
        "pidsum_near_frac_max": round(max(frac_s.values()), 6) if any_pid else 0.0,
        "pidsum_near_settle_frac": frac_ss,
        "pidsum_near_settle_frac_max": round(max(frac_ss.values()), 6) if any_pid else 0.0,
        "n_rows": sum(counts),
    }


def _ocv_cell_at_soc(battery: dict, soc: float) -> float | None:
    """Interpolate the descriptor OCV curve (if present) at the given SoC."""
    if not isinstance(battery, dict):
        return None
    ocv = battery.get("ocv_v")
    if not isinstance(ocv, list):
        return None
    vals = []
    for x in ocv:
        try:
            f = float(x)
        except (TypeError, ValueError):
            continue
        if f > 0 and f == f:
            vals.append(f)
    if len(vals) < 2 or soc is None or soc != soc:
        return None
    s = max(0.0, min(1.0, float(soc)))
    pos = s * (len(vals) - 1)
    lo = int(math.floor(pos))
    hi = min(len(vals) - 1, lo + 1)
    a = pos - lo
    return vals[lo] * (1.0 - a) + vals[hi] * a


def _battery_metrics(segments: list[dict], descriptor: dict, det: dict) -> dict:
    ibats, vbats = [], []
    ocv_residuals = []
    ocv_pairs = []
    soc_vals = []
    bat_desc = descriptor.get("battery") if isinstance(descriptor.get("battery"), dict) else {}
    cells = None
    try:
        cells = int(bat_desc.get("cells_series"))
    except (TypeError, ValueError):
        cells = None
    for seg in segments:
        seg_soc = seg.get("soc") or []
        for i, v in enumerate(seg["ibat"]):
            if v is not None and not math.isnan(v):
                ibats.append(v)
        for i, v in enumerate(seg["vbat"]):
            if v is None or math.isnan(v):
                continue
            vbats.append(v)
            s = seg_soc[i] if i < len(seg_soc) else None
            if s is not None and s == s:
                soc_vals.append(float(s))
                ocv_cell = _ocv_cell_at_soc(bat_desc, float(s))
                if ocv_cell is not None and cells:
                    res_v = ocv_cell * cells - float(v)
                    ocv_residuals.append(res_v)
                    cur = seg["ibat"][i] if i < len(seg["ibat"]) else None
                    if cur is not None and cur == cur:
                        ocv_pairs.append((res_v, float(cur)))
    out = {
        "has_ibat": bool(ibats),
        "has_vbat": bool(vbats),
    }
    if ibats:
        out["ibat_peak_a"] = round(max(ibats), 6)
        out["ibat_p99_a"] = round(quantile(ibats, 0.99), 6)
        out["ibat_mean_a"] = round(mean(ibats), 6)
    else:
        out["ibat_peak_a"] = None
        out["ibat_p99_a"] = None
        out["ibat_mean_a"] = None
    if vbats:
        out["vbat_min_v"] = round(min(vbats), 6)
        out["vbat_max_v"] = round(max(vbats), 6)
        out["cell_v_min_v"] = round(min(vbats) / cells, 6) if cells else None
        out["soc_min"] = round(min(soc_vals), 6) if soc_vals else None
        out["soc_max"] = round(max(soc_vals), 6) if soc_vals else None
        # Sag reference: OCV(SoC) is physically correct (does not mix IR sag
        # with SoC depletion); fall back to the session max voltage when the
        # fields are inconsistent/absent (e.g. synthetic fixtures with fixed
        # SoC or BBL-only sessions without SoC).
        use_ocv = False
        if ocv_residuals and len(ocv_residuals) >= max(10, len(vbats) // 4):
            q99 = quantile(ocv_residuals, 0.99)
            med = median(ocv_residuals)
            low_ok = True
            if ocv_pairs:
                cur_vals = sorted(p[1] for p in ocv_pairs)
                q25 = cur_vals[int(0.25 * (len(cur_vals) - 1))]
                low_res = [p[0] for p in ocv_pairs if p[1] <= q25]
                if low_res:
                    low_ok = abs(median(low_res)) <= 0.25
            if q99 > 0.0 and med > -0.25 and low_ok:
                use_ocv = True
        if use_ocv:
            out["sag_reference"] = "ocv_soc"
            out["sag_p99_v"] = round(quantile([max(0.0, r) for r in ocv_residuals], 0.99), 6)
        else:
            out["sag_reference"] = "session_max"
            vref = max(vbats)
            out["sag_p99_v"] = round(quantile([vref - v for v in vbats], 0.99), 6)
        vref = max(vbats)
        out["sag_p99_sessionmax_v"] = round(quantile([vref - v for v in vbats], 0.99), 6)
    else:
        out["vbat_min_v"] = None
        out["vbat_max_v"] = None
        out["cell_v_min_v"] = None
        out["sag_p99_v"] = None
        out["sag_reference"] = None
        out["soc_min"] = None
        out["soc_max"] = None
    return out


def _psd_metrics(segments: list[dict], det: dict) -> dict:
    fs_list = []
    for seg in segments:
        dt = _median_dt(seg["t"])
        if dt > 0:
            fs_list.append(1.0 / dt)
    fs = median(fs_list) if fs_list else 0.0
    out: dict = {"fs_hz": round(fs, 6), "axes": {}, "summary": {}}
    if fs <= 0.0:
        out["summary"] = {"available": False}
        return out
    f_nyq = fs / 2.0
    noise_lo = det["noise_floor_nyq_lo"] * f_nyq
    noise_hi = det["noise_floor_nyq_hi"] * f_nyq
    max_hf = 0.0
    max_noise = 0.0
    any_peak = False
    max_peak_ratio = 1.0
    # Quiet windows (all axes |setpoint| < step_min_dps and outside events) are
    # preferred for spectral analysis: command transients are finite-energy
    # broadband events and would otherwise masquerade as narrow peaks.
    quiet_runs: list[list[int]] | None = None
    for a, ax in enumerate(AXES):
        sigs = [[row[a] for row in seg["gyro"]] for seg in segments]
        quiet_sigs = []
        for si, seg in enumerate(segments):
            run = []
            for k in range(len(seg["t"])):
                calm = True
                for ax_i in range(3):
                    spv = seg["sp"][k][ax_i]
                    if spv is None or spv != spv or abs(spv) >= det["step_min_dps"]:
                        calm = False
                        break
                if calm:
                    run.append(seg["gyro"][k][a])
                else:
                    if len(run) >= 128:
                        quiet_sigs.append(run)
                    run = []
            if len(run) >= 128:
                quiet_sigs.append(run)
        use_sigs = quiet_sigs if quiet_sigs else sigs
        window_source = "quiet_setpoint" if quiet_sigs else "clean_segments"
        freqs, psd, nper = welch_psd(use_sigs, fs, det["psd_window_s"], det["psd_overlap"])
        if not freqs:
            out["axes"][ax] = {"available": False}
            continue
        in_floor = [psd[k] for k, f in enumerate(freqs) if noise_lo <= f <= noise_hi]
        floor = median(in_floor) if in_floor else 0.0
        bands = {}
        for lo, hi in det["psd_bands_nyq"]:
            key = f"{lo:g}-{hi:g}nyq"
            bands[key] = round(band_rms(freqs, psd, lo * f_nyq, min(hi, 1.0) * f_nyq), 6)
        # hf second difference RMS
        d2 = []
        for seg in segments:
            g = [row[a] for row in seg["gyro"]]
            for k in range(2, len(g)):
                d2.append(g[k] - 2.0 * g[k - 1] + g[k - 2])
        hf_d2 = rms(d2) if d2 else 0.0
        peaks = detect_peaks(freqs, psd, floor, det["psd_peak_min_hz"],
                             det["psd_peak_ratio"], det["psd_peak_prominence_ratio"])
        # top band rms (0.3..1.0 Nyquist) as hf rms
        hf_bands = [b for key, b in bands.items()
                    if _band_lo(key) >= 0.30]
        hf_rms = rms(hf_bands) if hf_bands else 0.0
        noise_bands = [b for key, b in bands.items() if _band_lo(key) >= det["noise_floor_nyq_lo"]]
        noise_rms = rms(noise_bands) if noise_bands else 0.0
        out["axes"][ax] = {
            "available": True,
            "window_source": window_source,
            "nper": nper,
            "noise_floor_dps2_per_hz": round(floor, 9),
            "bands_rms_dps": bands,
            "hf_d2_rms_dps": round(hf_d2, 6),
            "hf_rms_dps": round(hf_rms, 6),
            "noise_rms_dps": round(noise_rms, 6),
            "peaks": peaks,
            "has_peak": bool(peaks),
        }
        max_hf = max(max_hf, hf_rms)
        max_noise = max(max_noise, noise_rms)
        if peaks:
            any_peak = True
            max_peak_ratio = max(max_peak_ratio, peaks[0]["psd_ratio"])
    out["summary"] = {
        "available": True,
        "hf_rms_dps": round(max_hf, 6),
        "noise_rms_dps": round(max_noise, 6),
        "has_peak": any_peak,
        "max_peak_ratio": round(max_peak_ratio, 3),
    }
    return out


def _band_lo(key: str) -> float:
    try:
        return float(key.split("-")[0])
    except ValueError:
        return 0.0


def analyze_session(session: dict, descriptor: dict, profile: dict, cfg: dict) -> dict:
    """Compute all metrics for one session.  Deterministic."""
    det = cfg["detector"]
    n_total = len(session["t"])
    ex_intervals = _collect_excluded_intervals(session, cfg)
    # anomaly episode intervals: overflow rows, extreme gyro, extreme PID terms
    max_rate_dps = None
    mr = descriptor.get("max_rate_rad_s")
    if isinstance(mr, (int, float)) and mr > 0:
        max_rate_dps = mr * 180.0 / math.pi
    gyro_limit = det["gyro_abs_max_dps"]
    if max_rate_dps:
        gyro_limit = min(gyro_limit, det["gyro_abs_max_frac_of_max_rate"] * max_rate_dps)
    anomaly_intervals: list[tuple[float, float]] = []
    overflow_rows_total = 0
    status = session.get("status")
    if status is not None:
        bit = det["overflow_status_bit"]
        for i, st in enumerate(status):
            if int(st) & bit:
                overflow_rows_total += 1
                anomaly_intervals.append((session["t"][i] - 0.05, session["t"][i] + 0.05))
    # extreme gyro rows
    tg = session["t"]
    gyro = session["gyro_dps"]
    for i in range(n_total):
        g = gyro[i]
        if max(abs(g[0]), abs(g[1]), abs(g[2])) >= gyro_limit:
            anomaly_intervals.append((tg[i] - 0.05, tg[i] + 0.05))
    # extreme D terms vs pid_sum limit (anomaly detector, config-relative)
    pidd = session.get("pid_d") or []
    if pidd:
        plim = float(profile.get("pid_sum_limit", 500.0) or 500.0)
        d_vals = []
        for row in pidd:
            for v in row:
                if v is not None and not math.isnan(v):
                    d_vals.append(abs(v))
        if d_vals:
            b_p99 = quantile(d_vals, 0.99)
            thr = max(det["anomaly_d_baseline_ratio"] * b_p99, det["anomaly_d_pid_sum_frac"] * plim)
            for i, row in enumerate(pidd):
                if any(v is not None and not math.isnan(v) and abs(v) > thr for v in row):
                    anomaly_intervals.append((tg[i] - 0.05, tg[i] + 0.05))
    anomaly_episode = (overflow_rows_total / n_total) > det["overflow_rate_max"] if n_total else False
    segments, info = _make_clean_segments(session, ex_intervals, anomaly_intervals, det, gyro_limit)
    anomaly_reasons = []
    if overflow_rows_total > 0:
        anomaly_reasons.append("overflow_rows")
    if overflow_rows_total / n_total > det["overflow_rate_max"] if n_total else False:
        anomaly_reasons.append("overflow_rate")
    if info["anomaly_gyro_rows"] > 0:
        anomaly_reasons.append("gyro_limit")
    if bool(anomaly_intervals):
        anomaly_reasons.append("anomaly_episode_excluded")
    if not segments:
        return {
            "available": False,
            "reason": "no_clean_segments",
            "clean_rows": 0,
            "clean_segments": 0,
            "duration_s": 0.0,
            "anomalies": sorted(set(anomaly_reasons)),
            "anomaly_episode": anomaly_episode,
            "overflow": {"available": status is not None, "rows": overflow_rows_total,
                         "rate": round(overflow_rows_total / n_total, 6) if n_total else 0.0},
            "excluded": info,
        }
    signs = _sign_correct(segments, det)
    step_events = _detect_step_events(segments, det)
    release_events = _detect_release_events(segments, det)
    tracking = _tracking_metrics(segments, det)
    saturation = _saturation_metrics(segments, det)
    event_intervals = [(e.get("seg", 0), e["t"], e["t"] + 0.05) for e in step_events]
    event_intervals += [(e.get("seg", 0), e["t"], e["t"] + 0.35) for e in release_events]
    pidsum = _pid_sum_metrics(segments, profile, det, event_intervals)
    battery = _battery_metrics(segments, descriptor, det)
    psd = _psd_metrics(segments, det)
    # aggregate stats with bootstrap
    seed = int(cfg["seed"])
    n_boot = det["bootstrap_samples"]
    ci = det["ci_level"]
    min_ev = det["min_events"]
    step_stats = {
        "os_pct": stat_block([e["os_pct"] for e in step_events], ci_level=ci, samples=n_boot,
                             seed=seed + 11, min_events=min_ev),
        "t90_ms": stat_block([e["t90_ms"] for e in step_events if e["t90_ms"] is not None],
                             ci_level=ci, samples=n_boot, seed=seed + 12, min_events=min_ev),
        "settle_ms": stat_block([e["settle_ms"] for e in step_events], ci_level=ci,
                                samples=n_boot, seed=seed + 13, min_events=min_ev),
        "latency_ms": stat_block([e["latency_ms"] for e in step_events if e["latency_ms"] is not None],
                                 ci_level=ci, samples=n_boot, seed=seed + 14, min_events=min_ev),
    }
    release_stats = {
        "rebound_ratio_pct": stat_block([e["rebound_ratio_pct"] for e in release_events],
                                        ci_level=ci, samples=n_boot, seed=seed + 21,
                                        min_events=min_ev),
        "rebound_dps": stat_block([e["rebound_dps"] for e in release_events],
                                  ci_level=ci, samples=n_boot, seed=seed + 22, min_events=min_ev),
        "settle12_ms": stat_block([e["settle12_ms"] for e in release_events],
                                  ci_level=ci, samples=n_boot, seed=seed + 23, min_events=min_ev),
    }
    clean_rows = sum(len(s["t"]) for s in segments)
    duration = sum(max(0.0, (s["t"][-1] - s["t"][0])) for s in segments)
    return {
        "available": True,
        "clean_rows": clean_rows,
        "clean_segments": len(segments),
        "duration_s": round(duration, 6),
        "fs_hz": psd.get("fs_hz", 0.0),
        "sign_correction": signs,
        "anomalies": sorted(set(anomaly_reasons)),
        "anomaly_episode": anomaly_episode,
        "excluded": info,
        "overflow": {
            "available": status is not None,
            "rows": overflow_rows_total,
            "rate": round(overflow_rows_total / n_total, 6) if n_total else 0.0,
        },
        "tracking": tracking,
        "step": {"events": step_events, "stats": step_stats},
        "release": {"events": release_events, "stats": release_stats},
        "saturation": saturation,
        "iterm": {
            "available": pidsum["available"],
            "limit": pidsum["iterm_limit"],
            "near_frac": pidsum["near_frac"],
            "near_frac_max": pidsum["near_frac_max"],
        },
        "pidsum": {
            "available": pidsum["available"],
            "limit": pidsum["pid_sum_limit"],
            "limit_yaw": pidsum["pid_sum_limit_yaw"],
            "near_frac": pidsum["pidsum_near_frac"],
            "near_frac_max": pidsum["pidsum_near_frac_max"],
            "near_settle_frac": pidsum["pidsum_near_settle_frac"],
            "near_settle_frac_max": pidsum["pidsum_near_settle_frac_max"],
        },
        "battery": battery,
        "psd": psd,
    }


def combine_metrics(metrics_list: list[dict], cfg: dict) -> dict:
    """Aggregate per-session metrics into one model-level metrics block."""
    valid = [m for m in metrics_list if m.get("available")]
    det = cfg["detector"]
    if not valid:
        return {
            "available": False,
            "reason": "no_valid_metrics",
            "n_sessions": 0,
            "clean_rows": 0,
            "step_events": [],
            "release_events": [],
            "step": {"events": [], "stats": {}},
            "release": {"events": [], "stats": {}},
            "tracking": {"overall_rms_dps": 0.0},
            "saturation": {"top_sat_frac": 0.0, "top_sat_high_frac": 0.0,
                           "bottom_sat_frac": 0.0},
            "iterm": {"near_frac_max": 0.0, "near_frac": {}},
            "pidsum": {"near_frac_max": 0.0, "near_settle_frac_max": 0.0},
            "battery": {},
            "psd": {"axes": {}, "summary": {"available": False}},
            "overflow": {"available": False, "rows": 0, "rate": 0.0},
            "anomalies": [],
        }
    step_events = []
    release_events = []
    for m in valid:
        step_events.extend(m["step"]["events"])
        release_events.extend(m["release"]["events"])
    step_events.sort(key=lambda e: (e["axis"], e["t"], e["sp_dps"]))
    release_events.sort(key=lambda e: (e["axis"], e["t"]))
    seed = int(cfg["seed"]) + 100
    n_boot = det["bootstrap_samples"]
    ci = det["ci_level"]
    min_ev = det["min_events"]
    step_stats = {
        "os_pct": stat_block([e["os_pct"] for e in step_events], ci_level=ci, samples=n_boot,
                             seed=seed + 1, min_events=min_ev),
        "t90_ms": stat_block([e["t90_ms"] for e in step_events if e["t90_ms"] is not None],
                             ci_level=ci, samples=n_boot, seed=seed + 2, min_events=min_ev),
        "settle_ms": stat_block([e["settle_ms"] for e in step_events], ci_level=ci,
                                samples=n_boot, seed=seed + 3, min_events=min_ev),
        "latency_ms": stat_block([e["latency_ms"] for e in step_events if e["latency_ms"] is not None],
                                 ci_level=ci, samples=n_boot, seed=seed + 4, min_events=min_ev),
    }
    release_stats = {
        "rebound_ratio_pct": stat_block([e["rebound_ratio_pct"] for e in release_events],
                                        ci_level=ci, samples=n_boot, seed=seed + 5, min_events=min_ev),
        "rebound_dps": stat_block([e["rebound_dps"] for e in release_events],
                                  ci_level=ci, samples=n_boot, seed=seed + 6, min_events=min_ev),
        "settle12_ms": stat_block([e["settle12_ms"] for e in release_events],
                                  ci_level=ci, samples=n_boot, seed=seed + 7, min_events=min_ev),
    }

    def weighted_avg(getter):
        num = 0.0
        den = 0.0
        for m in valid:
            w = max(1, m.get("clean_rows", 1))
            num += getter(m) * w
            den += w
        return num / den if den else 0.0

    tracking = {
        "available": True,
        "overall_rms_dps": round(weighted_avg(lambda m: m["tracking"].get("overall_rms_dps", 0.0)), 6),
        "axes": {},
    }
    for ax in AXES:
        vals = [m["tracking"][ax] for m in valid if m["tracking"].get(ax, {}).get("available")]
        if vals:
            tracking["axes"][ax] = {
                "rms_dps": round(weighted_avg(lambda m: m["tracking"][ax].get("rms_dps", 0.0)), 6),
                "p95_abs_dps": round(weighted_avg(lambda m: m["tracking"][ax].get("p95_abs_dps", 0.0)), 6),
                "corr": round(median([v["corr"] for v in vals if v.get("corr") is not None]), 6)
                if any(v.get("corr") is not None for v in vals) else None,
            }
    saturation = {
        "top_sat_frac": round(weighted_avg(lambda m: m["saturation"]["top_sat_frac"]), 6),
        "top_sat_high_frac": round(weighted_avg(lambda m: m["saturation"]["top_sat_high_frac"]), 6),
        "bottom_sat_frac": round(weighted_avg(lambda m: m["saturation"]["bottom_sat_frac"]), 6),
    }
    iterm = {
        "available": any(m["iterm"].get("available") for m in valid),
        "near_frac_max": round(max(m["iterm"].get("near_frac_max", 0.0) for m in valid), 6),
        "near_frac": {ax: round(max(m["iterm"].get("near_frac", {}).get(ax, 0.0) for m in valid), 6)
                      for ax in AXES},
    }
    pidsum = {
        "available": any(m["pidsum"].get("available") for m in valid),
        "near_frac_max": round(max(m["pidsum"].get("near_frac_max", 0.0) for m in valid), 6),
        "near_settle_frac_max": round(max(m["pidsum"].get("near_settle_frac_max", 0.0) for m in valid), 6),
        "near_frac": {ax: round(max(m["pidsum"].get("near_frac", {}).get(ax, 0.0) for m in valid), 6)
                      for ax in AXES},
    }
    # battery: worst-case across sessions
    ibat_peaks = [m["battery"].get("ibat_peak_a") for m in valid if m["battery"].get("ibat_peak_a") is not None]
    ibat_p99s = [m["battery"].get("ibat_p99_a") for m in valid if m["battery"].get("ibat_p99_a") is not None]
    vb_min = [m["battery"].get("vbat_min_v") for m in valid if m["battery"].get("vbat_min_v") is not None]
    sag_p99 = [m["battery"].get("sag_p99_v") for m in valid if m["battery"].get("sag_p99_v") is not None]
    sag_refs = [m["battery"].get("sag_reference") for m in valid
                if m["battery"].get("sag_reference") is not None]
    battery = {
        "has_ibat": bool(ibat_peaks),
        "has_vbat": bool(vb_min),
        "ibat_peak_a": round(max(ibat_peaks), 6) if ibat_peaks else None,
        "ibat_p99_a": round(max(ibat_p99s), 6) if ibat_p99s else None,
        "vbat_min_v": round(min(vb_min), 6) if vb_min else None,
        "sag_p99_v": round(max(sag_p99), 6) if sag_p99 else None,
        "sag_reference": ("ocv_soc" if "ocv_soc" in sag_refs else
                          (sag_refs[0] if sag_refs else None)),
    }
    psd_axes = {}
    max_hf = 0.0
    max_noise = 0.0
    any_peak = False
    max_ratio = 1.0
    for ax in AXES:
        axes = [m["psd"]["axes"].get(ax) for m in valid if m["psd"].get("axes", {}).get(ax, {}).get("available")]
        if not axes:
            continue
        bands_keys = list(axes[0]["bands_rms_dps"].keys())
        bands = {}
        for k in bands_keys:
            bands[k] = round(max(a["bands_rms_dps"].get(k, 0.0) for a in axes), 6)
        peaks = []
        for a in axes:
            peaks.extend(a.get("peaks", []))
        peaks.sort(key=lambda p: (-p["psd_ratio"], p["freq_hz"]))
        hf = max(a["hf_rms_dps"] for a in axes)
        noise = max(a["noise_rms_dps"] for a in axes)
        psd_axes[ax] = {
            "available": True,
            "bands_rms_dps": bands,
            "hf_rms_dps": round(hf, 6),
            "noise_rms_dps": round(noise, 6),
            "hf_d2_rms_dps": round(max(a.get("hf_d2_rms_dps", 0.0) for a in axes), 6),
            "noise_floor_dps2_per_hz": round(max(a["noise_floor_dps2_per_hz"] for a in axes), 9),
            "peaks": peaks[:3],
            "has_peak": any(a.get("has_peak") for a in axes),
        }
        max_hf = max(max_hf, hf)
        max_noise = max(max_noise, noise)
        if psd_axes[ax]["has_peak"]:
            any_peak = True
            max_ratio = max(max_ratio, max((p["psd_ratio"] for p in peaks), default=1.0))
    overflows = [m["overflow"] for m in valid]
    overflow = {
        "available": all(o.get("available") for o in overflows),
        "rows": sum(o.get("rows", 0) for o in overflows),
        "rate": round(weighted_avg(lambda m: m["overflow"].get("rate", 0.0)), 6),
    }
    anomalies = sorted({a for m in valid for a in m.get("anomalies", [])})
    clean_rows = sum(m.get("clean_rows", 0) for m in valid)
    duration_s = sum(m.get("duration_s", 0.0) for m in valid)
    return {
        "available": True,
        "n_sessions": len(valid),
        "clean_rows": clean_rows,
        "duration_s": round(duration_s, 6),
        "fs_hz": valid[0].get("fs_hz", 0.0),
        "step_events": step_events,
        "release_events": release_events,
        "step": {"events": step_events, "stats": step_stats},
        "release": {"events": release_events, "stats": release_stats},
        "tracking": tracking,
        "saturation": saturation,
        "iterm": iterm,
        "pidsum": pidsum,
        "battery": battery,
        "psd": {"axes": psd_axes,
                "summary": {"available": bool(psd_axes), "hf_rms_dps": round(max_hf, 6),
                            "noise_rms_dps": round(max_noise, 6),
                            "has_peak": any_peak, "max_peak_ratio": round(max_ratio, 3)}},
        "overflow": overflow,
        "anomalies": anomalies,
    }


def metric_summary(metrics: dict) -> dict:
    """Flat numeric metric keys used by J and hard constraints."""
    if not metrics or not metrics.get("available"):
        return {
            "available": False,
            "step_os_pct": 0.0, "rebound_ratio_pct": 0.0, "settle_ms": 0.0,
            "tracking_rms_dps": 0.0, "noise_hf_rms_dps": 0.0,
            "top_sat_high_frac": 0.0, "top_sat_frac": 0.0,
            "iterm_near_frac": 0.0, "pidsum_near_frac": 0.0,
            "current_peak_a": None, "sag_p99_v": None,
            "overflow_rate": 0.0, "overflow_rows": 0,
            "has_peak": False, "max_peak_ratio": 1.0,
            "tracking_corr_min": None,
            "low_sample": True,
        }
    step = metrics["step"]["stats"]
    rel = metrics["release"]["stats"]
    psd_sum = metrics.get("psd", {}).get("summary", {})
    bat = metrics.get("battery", {})
    corrs = [v.get("corr") for v in metrics.get("tracking", {}).get("axes", {}).values()
             if isinstance(v, dict) and v.get("corr") is not None]
    return {
        "available": True,
        "step_os_pct": step["os_pct"]["median"],
        "rebound_ratio_pct": rel["rebound_ratio_pct"]["median"],
        "settle_ms": step["settle_ms"]["median"],
        "tracking_rms_dps": metrics["tracking"].get("overall_rms_dps", 0.0),
        "noise_hf_rms_dps": psd_sum.get("hf_rms_dps", 0.0),
        "top_sat_high_frac": metrics["saturation"].get("top_sat_high_frac", 0.0),
        "top_sat_frac": metrics["saturation"].get("top_sat_frac", 0.0),
        "bottom_sat_frac": metrics["saturation"].get("bottom_sat_frac", 0.0),
        "iterm_near_frac": metrics["iterm"].get("near_frac_max", 0.0),
        "pidsum_near_frac": metrics["pidsum"].get("near_frac_max", 0.0),
        "pidsum_near_settle_frac": metrics["pidsum"].get("near_settle_frac_max", 0.0),
        "current_peak_a": bat.get("ibat_peak_a"),
        "current_p99_a": bat.get("ibat_p99_a"),
        "sag_p99_v": bat.get("sag_p99_v"),
        "vbat_min_v": bat.get("vbat_min_v"),
        "overflow_rate": metrics.get("overflow", {}).get("rate", 0.0),
        "overflow_rows": metrics.get("overflow", {}).get("rows", 0),
        "has_peak": bool(psd_sum.get("has_peak")),
        "max_peak_ratio": psd_sum.get("max_peak_ratio", 1.0),
        "tracking_corr_min": min(corrs) if corrs else None,
        "low_sample": bool(step["os_pct"].get("low_sample")
                           and rel["rebound_ratio_pct"].get("low_sample")),
    }
