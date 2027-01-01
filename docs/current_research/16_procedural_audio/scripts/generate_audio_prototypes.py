#!/usr/bin/env python3
"""Generate listenable WAV prototypes for research 16 (research artifact only).

These files are ILLUSTRATIVE synthesized examples of the simplified Python
prototype with estimated coefficients. They are NOT calibrated to real
hardware and must NOT be used as the only source of truth during
implementation. Source of truth = physics model / RPM telemetry / presets /
real recordings / tests and calibration.

Outputs: PCM 48 kHz, 16-bit, mono WAV files (peak <= -1.5 dBFS) and manifest.json
in the prototypes/ directory (default: ../prototypes relative to this script).

Usage (from repo root):
  python docs/current_research/16_procedural_audio/scripts/generate_audio_prototypes.py
"""
import os
import sys
import json
import math
import wave
import hashlib
import argparse
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import prototype_synth as ps

SR = ps.SR


# --------------------------------------------------------------------------
# Vectorized time-varying rotor voice (smooth RPM/throttle, no parameter clicks)
# --------------------------------------------------------------------------
def _shape(n, seed, shape_fn):
    return ps.shaped_noise(n, seed, shape_fn)


def synth_rotor_var(dur, rpm_fn, cmd_fn, blades=3, D=0.12954, pole_pairs=7,
                    pwm_khz=48, airspeed_fn=None, seed=1, tone_gain=0.32,
                    include_aero=True, include_bldc=True, include_broadband=True,
                    include_wind=True):
    n = int(round(dur * SR))
    t = np.arange(n, dtype=np.float64) / SR
    rpm = np.maximum(np.asarray(rpm_fn(t), dtype=np.float64), 0.0)
    cmd = np.clip(np.asarray(cmd_fn(t), dtype=np.float64), 0.0, 1.0)
    f_m = rpm / 60.0
    f_bp = f_m * blades
    f_e = f_m * pole_pairs
    out = np.zeros(n)

    A = (cmd ** 1.2) * (0.3 + 0.7 * np.minimum(rpm / 45000.0, 1.0))

    def phase_of(freq_arr):
        return 2.0 * math.pi * np.cumsum(freq_arr) / SR

    if include_aero:
        weights = ps.BLADE_HARMONICS.get(int(blades), ps.BLADE_HARMONICS[3])
        ph_bp = phase_of(f_bp)
        for k, w in enumerate(weights, start=1):
            fk = k * f_bp
            mask = (fk > 10.0) & (fk < 0.45 * SR)
            if not np.any(mask):
                continue
            out += np.where(mask, tone_gain * A * w * np.sin(k * ph_bp + 0.37 * k * k), 0.0)

    if include_broadband:
        bb_gain = ps.BLADE_BROADBAND.get(int(blades), 1.0)
        noise = _shape(n, seed ^ 0x9E3779B9, ps.aero_broadband_env)
        am = 1.0 + 0.15 * ps.slow_noise(n, seed ^ 0x7F4A7C15, 30.0)
        out += 0.13 * bb_gain * A * noise * am

    if include_wind and airspeed_fn is not None:
        v = np.maximum(np.asarray(airspeed_fn(t), dtype=np.float64), 0.0)
        if float(np.max(v)) > 0.0:
            nz = _shape(n, seed ^ 0x85EBCA6B, ps.wind_env)
            g = 0.10 * np.minimum(v * v / 900.0, 1.0)
            am = 1.0 + 0.12 * ps.slow_noise(n, seed ^ 0x165667B1, 8.0)
            out += g * nz * am

    if include_bldc:
        mot = 0.075 * (cmd ** 0.8)
        ph_e = phase_of(f_e)
        out += mot * np.sin(ph_e + 0.11)
        out += np.where((2.0 * f_e) < 0.45 * SR, 0.35 * mot * np.sin(2.0 * ph_e + 0.23), 0.0)
        out += np.where((6.0 * f_e) < 0.45 * SR, 0.045 * mot * np.sin(6.0 * ph_e + 0.31), 0.0)
        ph_cog = phase_of(84.0 * f_m)
        out += np.where((84.0 * f_m) < 0.45 * SR, 0.010 * (cmd ** 0.5) * np.sin(ph_cog + 0.41), 0.0)

    if pwm_khz > 0:
        f_pwm = pwm_khz * 1000.0
        w_pwm = {24: 1.0, 48: 0.6, 96: 0.3}.get(int(pwm_khz), 0.5)
        N = np.maximum(1, np.round(f_pwm / np.maximum(f_e, 200.0)))
        f_esc = np.abs(N * f_e - f_pwm)
        mask = (f_esc > 60.0) & (f_esc < 0.45 * SR)
        if np.any(mask):
            ph_esc = phase_of(f_esc)
            out += np.where(mask, 0.05 * w_pwm * (cmd ** 2) * np.sin(ph_esc + 0.5), 0.0)
    return out


def mix_quad_var(dur, rpm_fn, cmd_fn, blades=3, D=0.12954, pole_pairs=7, pwm_khz=48,
                 airspeed_fn=None, seed0=1, rpm_offsets=(1.000, 1.004, 0.997, 1.002),
                 include_aero=True, include_bldc=True, include_broadband=True,
                 include_wind=True):
    n = int(round(dur * SR))
    mix = np.zeros(n)
    for i in range(4):
        off = rpm_offsets[i % len(rpm_offsets)]
        s = synth_rotor_var(
            dur,
            lambda t, o=off: rpm_fn(t) * o,
            cmd_fn, blades=blades, D=D, pole_pairs=pole_pairs, pwm_khz=pwm_khz,
            airspeed_fn=airspeed_fn, seed=seed0 + i * 101, tone_gain=0.32,
            include_aero=include_aero, include_bldc=include_bldc,
            include_broadband=include_broadband, include_wind=include_wind)
        mix += s
    return mix / 4.0


def constant(v):
    return lambda t: np.full_like(t, float(v), dtype=np.float64)


def fade_edges(x, ms=15.0):
    n = len(x)
    k = min(int(round(ms * 1e-3 * SR)), n // 2)
    if k > 0:
        ramp = np.linspace(0.0, 1.0, k)
        x[:k] *= ramp
        x[-k:] *= ramp[::-1]
    return x


def cosine_ramp(t, t0, t1, v0, v1):
    """Smooth cosine interpolation between v0 and v1, clamped outside [t0,t1]."""
    u = np.clip((t - t0) / max(t1 - t0, 1e-9), 0.0, 1.0)
    s = 0.5 - 0.5 * np.cos(math.pi * u)
    return v0 + (v1 - v0) * s


def sweep_rpm(t):
    # 6000 -> 10735 (0..0.4) -> 28050 (0.4..2.4) -> 10735 (2.4..3.6) -> hold
    r = cosine_ramp(t, 0.0, 0.4, 6000.0, 10735.0)
    r = np.where(t > 0.4, cosine_ramp(t, 0.4, 2.4, 10735.0, 28050.0), r)
    r = np.where(t > 2.4, cosine_ramp(t, 2.4, 3.6, 28050.0, 10735.0), r)
    return r


def sweep_cmd(t):
    rpm = sweep_rpm(t)
    # simple monotone map rpm -> throttle-like command (illustrative)
    return np.clip(0.05 + 0.95 * (rpm / 28050.0) ** 1.2, 0.0, 1.0)


def sweep_airspeed(t):
    return cosine_ramp(t, 0.4, 2.4, 2.0, 25.0) * np.where(t > 2.4, cosine_ramp(t, 2.4, 3.6, 1.0, 0.25), 1.0)


def crossfade_join(a, b, ms=30.0):
    k = min(int(round(ms * 1e-3 * SR)), len(a), len(b))
    if k <= 0:
        return np.concatenate([a, b])
    u = np.linspace(0.0, 1.0, k)
    # equal-power crossfade
    out = np.concatenate([a[:-k], a[-k:] * np.cos(u * math.pi / 2.0) + b[:k] * np.sin(u * math.pi / 2.0), b[k:]])
    return out


def normalize_and_write(path, x, target_peak_dbfs=-1.5):
    x = np.asarray(x, dtype=np.float64)
    if x.ndim > 1:
        x = x.mean(axis=1)
    peak = float(np.max(np.abs(x))) if len(x) else 0.0
    if peak <= 0.0:
        raise ValueError("silent signal: %s" % path)
    target_lin = 10.0 ** (target_peak_dbfs / 20.0)
    y = x * (target_lin / peak)
    # quantize to int16; scale 32767 keeps full-scale symmetric and no overflow
    pcm = np.rint(np.clip(y, -1.0, 1.0) * 32767.0).astype('<i2')
    max_abs = int(np.max(np.abs(pcm.astype(np.int32)))) if len(pcm) else 0
    if max_abs > 32767:
        pcm = np.clip(pcm, -32767, 32767)
    w = wave.open(path, 'wb')
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes(pcm.tobytes())
    w.close()
    # stats from stored PCM relative to 32768 FS
    arr = pcm.astype(np.float64)
    peak_dbfs = 20.0 * math.log10(max(float(np.max(np.abs(arr))) / 32768.0, 1e-12))
    rms_dbfs = 20.0 * math.log10(max(float(np.sqrt(np.mean(arr * arr))) / 32768.0, 1e-12))
    return dict(frames=int(len(pcm)), duration_s=round(len(pcm) / SR, 6),
                peak_dbfs=round(peak_dbfs, 2), rms_dbfs=round(rms_dbfs, 2))


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(65536), b''):
            h.update(chunk)
    return h.hexdigest()


WARNING = ("Сгенерированные аудио-прототипы — иллюстративные исследовательские артефакты "
           "упрощённой Python-модели с оценочными коэффициентами, не откалиброваны по реальному "
           "железу. Во время реализации НЕЛЬЗЯ брать их за единственный источник истины: "
           "источник истины — физическая модель/телеметрия RPM/нагрузки, реальные записи/измерения, "
           "пресеты и тесты/калибровка. Прототипы нужны для прослушивания и качественной сверки "
           "направления звука и не являются эталонными записями. Реальной записи стартовых писков "
           "ESC всё ещё нет: питч Bluejay откалиброван по формуле bird-sanctuary/bluejay-rtttl-parse, "
           "питч BLHeli_S — расчёт по таймингам CIP-51 (нужна запись на железе).")


# --------------------------------------------------------------------------
# Lightweight deterministic post-processing chain (research illustration)
# --------------------------------------------------------------------------
def _rbj_params(kind, f0, gain_db=0.0, q=0.7071, sr=SR):
    w0 = 2.0 * math.pi * f0 / sr
    cw = math.cos(w0)
    sw = math.sin(w0)
    alpha = sw / (2.0 * q)
    A = 10.0 ** (gain_db / 40.0)
    if kind == 'hpf':
        b0 = (1.0 + cw) / 2.0
        b1 = -(1.0 + cw)
        b2 = (1.0 + cw) / 2.0
        a0 = 1.0 + alpha
        a1 = -2.0 * cw
        a2 = 1.0 - alpha
    elif kind == 'low_shelf':
        s = 0.7071
        alpha = sw / 2.0 * math.sqrt((A + 1.0 / A) * (1.0 / s - 1.0) + 2.0)
        sq = math.sqrt(A)
        b0 = A * ((A + 1.0) - (A - 1.0) * cw + 2.0 * sq * alpha)
        b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw)
        b2 = A * ((A + 1.0) - (A - 1.0) * cw - 2.0 * sq * alpha)
        a0 = (A + 1.0) + (A - 1.0) * cw + 2.0 * sq * alpha
        a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw)
        a2 = (A + 1.0) + (A - 1.0) * cw - 2.0 * sq * alpha
    elif kind == 'high_shelf':
        s = 0.7071
        alpha = sw / 2.0 * math.sqrt((A + 1.0 / A) * (1.0 / s - 1.0) + 2.0)
        sq = math.sqrt(A)
        b0 = A * ((A + 1.0) + (A - 1.0) * cw + 2.0 * sq * alpha)
        b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw)
        b2 = A * ((A + 1.0) + (A - 1.0) * cw - 2.0 * sq * alpha)
        a0 = (A + 1.0) - (A - 1.0) * cw + 2.0 * sq * alpha
        a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw)
        a2 = (A + 1.0) - (A - 1.0) * cw - 2.0 * sq * alpha
    else:  # peaking
        b0 = 1.0 + alpha * A
        b1 = -2.0 * cw
        b2 = 1.0 - alpha * A
        a0 = 1.0 + alpha / A
        a1 = -2.0 * cw
        a2 = 1.0 - alpha / A
    return (b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0)


def _biquad(x, coeffs):
    b0, b1, b2, a1, a2 = coeffs
    y = np.empty_like(x)
    x1 = x2 = y1 = y2 = 0.0
    for i in range(len(x)):
        xi = float(x[i])
        yi = b0 * xi + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2 = x1
        x1 = xi
        y2 = y1
        y1 = yi
        y[i] = yi
    return y


def _compressor(x, threshold_db=-18.0, ratio=2.0, attack_ms=5.0, release_ms=80.0, makeup_db=0.0):
    thr = 10.0 ** (threshold_db / 20.0)
    att = math.exp(-1.0 / (attack_ms * 1e-3 * SR))
    rel = math.exp(-1.0 / (release_ms * 1e-3 * SR))
    makeup = 10.0 ** (makeup_db / 20.0)
    env = 0.0
    y = np.empty_like(x)
    for i in range(len(x)):
        xi = float(x[i])
        a = abs(xi)
        env = (att * env + (1.0 - att) * a) if a > env else (rel * env + (1.0 - rel) * a)
        if env > thr:
            target = (thr + (env - thr) / ratio) / env
        else:
            target = 1.0
        y[i] = xi * target * makeup
    return y


def postfx_chain(x):
    """Illustrative deterministic post-processing chain (research prototype).

    HPF 25 Hz -> low shelf +2 dB @120 Hz -> peak +1.5 dB @1.2 kHz Q=0.9 ->
    high shelf -3 dB @6 kHz -> gentle tanh saturation (drive 1.15) ->
    compressor -18 dBFS 2:1 (attack 5 ms, release 80 ms) ->
    soft limiter ceiling -1.0 dBFS (tanh).  Not a calibrated mastering chain.
    """
    y = _biquad(np.asarray(x, dtype=np.float64), _rbj_params('hpf', 25.0))
    y = _biquad(y, _rbj_params('low_shelf', 120.0, gain_db=2.0))
    y = _biquad(y, _rbj_params('peaking', 1200.0, gain_db=1.5, q=0.9))
    y = _biquad(y, _rbj_params('high_shelf', 6000.0, gain_db=-3.0))
    y = np.tanh(1.15 * y) / 1.15
    y = _compressor(y, threshold_db=-18.0, ratio=2.0, attack_ms=5.0, release_ms=80.0)
    ceiling = 10.0 ** (-1.0 / 20.0)
    y = ceiling * np.tanh(y / ceiling)
    return y


def main():
    ap = argparse.ArgumentParser(description="Generate research 16 audio prototypes (WAV + manifest)")
    here = os.path.dirname(os.path.abspath(__file__))
    default_out = os.path.normpath(os.path.join(here, '..', 'prototypes'))
    ap.add_argument('--out', default=default_out, help='output directory (default: ../prototypes)')
    args = ap.parse_args()
    out_dir = args.out
    os.makedirs(out_dir, exist_ok=True)

    GEN_CMD = "python docs/current_research/16_procedural_audio/scripts/generate_audio_prototypes.py"
    entries = []

    def add(file_name, description, signal, preset, rpm_desc, throttle_desc, blades,
            layers, notes="", extra=None):
        path = os.path.join(out_dir, file_name)
        stats = normalize_and_write(path, signal, target_peak_dbfs=-1.5)
        entry = dict(
            file=file_name,
            description=description,
            preset=preset,
            rpm=rpm_desc,
            throttle=throttle_desc,
            blades=blades,
            layers=layers,
            sample_rate=SR,
            bits=16,
            channels=1,
            frames=stats['frames'],
            duration_s=stats['duration_s'],
            peak_dbfs=stats['peak_dbfs'],
            rms_dbfs=stats['rms_dbfs'],
            sha256=sha256_file(path),
            generate_command=GEN_CMD,
            warning="Иллюстративный исследовательский артефакт; не единственный источник истины.",
            notes=notes,
        )
        if extra:
            entry.update(extra)
        entries.append(entry)
        print("%s  %dB  dur=%.2fs  peak=%.2f dBFS  rms=%.2f dBFS  sha256=%s" % (
            file_name, os.path.getsize(path), stats['duration_s'], stats['peak_dbfs'],
            stats['rms_dbfs'], entry['sha256'][:16]))

    # 01: 5" freestyle hover
    rpm_h = 10735.0
    sig = mix_quad_var(3.0, constant(rpm_h), constant(0.38), blades=3, D=0.12954,
                       pole_pairs=7, pwm_khz=48, airspeed_fn=constant(2.0),
                       seed0=1601, include_aero=True, include_bldc=True,
                       include_broadband=True, include_wind=True)
    fade_edges(sig, 15.0)
    add('01_flight_5in_freestyle_hover.wav',
        '5" freestyle на висении: аэро тональный + широкополосный + BLDC/ESC + ветер',
        sig, '5" freestyle (2306 1750KV, 6S, 51466)', '10 735 об/мин (висение, оценка)',
        '0.38 (висение)', 3,
        ['aero_tonal', 'aero_broadband', 'bldc', 'esc_alias', 'wind'],
        notes='4 ротора с малой расстройкой RPM (±0.4 %), моно-микс; слои и амплитуды — прототип.')

    # 02: 5" freestyle throttle sweep (smooth RPM transitions)
    sig = mix_quad_var(4.0, sweep_rpm, sweep_cmd, blades=3, D=0.12954,
                       pole_pairs=7, pwm_khz=48, airspeed_fn=sweep_airspeed,
                       seed0=1602, include_aero=True, include_bldc=True,
                       include_broadband=True, include_wind=True)
    fade_edges(sig, 25.0)
    add('02_flight_5in_freestyle_throttle_sweep.wav',
        '5" freestyle, плавный throttle sweep 6 000 → 10 735 → 28 050 → 10 735 об/мин (без кликов)',
        sig, '5" freestyle (2306 1750KV, 6S, 51466)', '6 000 → 10 735 → 28 050 → 10 735 об/мин',
        'плавно 0.05 → 1.0 → 0.38', 3,
        ['aero_tonal', 'aero_broadband', 'bldc', 'esc_alias', 'wind'],
        notes='Непрерывные фазы (cumsum), косинусные рампы; иллюстрация плавности перестройки, не реальный профиль газа.')

    # 03: 3" cinewhoop hover
    rpm3 = 22693.0
    sig = mix_quad_var(3.0, constant(rpm3), constant(0.40), blades=3, D=0.0762,
                       pole_pairs=7, pwm_khz=48, airspeed_fn=constant(1.5),
                       seed0=1603, include_aero=True, include_bldc=True,
                       include_broadband=True, include_wind=True)
    fade_edges(sig, 15.0)
    add('03_flight_3in_cinewhoop_hover.wav',
        '3" cinewhoop на висении: аэро + BLDC/ESC + ветер',
        sig, '3" cinewhoop (GEPRC Cinelog30 class, 4S)', '22 693 об/мин (висение, оценка)',
        '0.40 (висение)', 3,
        ['aero_tonal', 'aero_broadband', 'bldc', 'esc_alias', 'wind'],
        notes='D=0.0762 м; шаг/защиты не моделируются отдельно (прототип).')

    # 04: 7" longrange hover
    rpm7 = 7305.0
    sig = mix_quad_var(3.0, constant(rpm7), constant(0.35), blades=3, D=0.1778,
                       pole_pairs=7, pwm_khz=48, airspeed_fn=constant(2.0),
                       seed0=1604, include_aero=True, include_bldc=True,
                       include_broadband=True, include_wind=True)
    fade_edges(sig, 15.0)
    add('04_flight_7in_longrange_hover.wav',
        '7" long-range на висении: аэро + BLDC/ESC + ветер',
        sig, '7" long-range (2807 1000KV, 6S Li-Ion, 7x3.5x3)', '7 305 об/мин (висение, оценка)',
        '0.35 (висение)', 3,
        ['aero_tonal', 'aero_broadband', 'bldc', 'esc_alias', 'wind'],
        notes='D=0.1778 м; пониженные обороты и низкий BPF (≈365 Гц).')

    # 05-07: blade count comparison at same RPM (single rotor, equal parameters)
    for idx, blades in enumerate((2, 3, 4), start=5):
        sig, info = ps.synth_rotor(2.0, 30000.0, blades=blades, D=0.12954,
                                   pole_pairs=7, pwm_khz=48, cmd=0.8, airspeed=0.0,
                                   seed=3100 + blades, tone_gain=0.32)
        fade_edges(sig, 15.0)
        add('%02d_blades_%d_30000rpm.wav' % (idx, blades),
            'Сравнение числа лопастей: %d лопасти, 30 000 об/мин, 1 ротор (равные прочие параметры)' % blades,
            sig, '5" класс (D=0.12954 м, 14P, Bluejay 48 кГц)',
            '30 000 об/мин (фиксировано)', '0.8', blades,
            ['aero_tonal', 'aero_broadband', 'bldc', 'esc_alias'],
            notes='BPF ≈ %.0f Гц (f_bp = B·f_m); 1 ротор для чистого сравнения тембра и гармоник.' % (500.0 * blades))

    # 08: BLHeli_S startup sequence (source-derived timing, pitch-calibrated)
    plan, total = ps.beep_plan_blheli_s()
    y = ps.synth_beep_sequence(plan, total)
    target_len_08 = int(round(max(2.0, math.ceil(total * 10.0) / 10.0) * SR))
    if len(y) < target_len_08:
        y = np.concatenate([y, np.zeros(target_len_08 - len(y))])
    else:
        y = y[:target_len_08]
    add('08_esc_blheli_s_startup.wav',
        'Стартовые писки BLHeli_S при подключении аккумулятора: f1→f2→f3, 3×f1 (сигнал), 3×f4 (arm), 4 ESC',
        y, 'BLHeli_S rev16.7-класс (расчёт по asm, 24.5 МГц)', 'ротор не вращается', '0 (armed)', 0,
        ['esc_startup_beeps'],
        notes='Питч исправлен 2027-01-01: f1/f2/f3/f4 = 835.6/972.0/1107.4/1220.9 Гц (было 1670.8/1943.2/2214.0/2440.7); длительности 143.6/144.0/162.5/163.8 мс; расчёт по BLHeli_S.asm + таймингам CIP-51 (24.5 МГц), не запись реального ESC; 4 ESC с расстройкой ±0.3–0.7 %.',
        extra={'beep_plan_segments': [
            {'t_s': round(t, 4), 'freq_hz': round(f, 1), 'dur_ms': round(d * 1000.0, 1), 'tag': tag}
            for (t, f, d, tag) in plan]})

    # 09: Bluejay default startup melody (calibrated Bluejay RTTTL formula)
    plan2, total2 = ps.beep_plan_bluejay()
    y2 = ps.synth_beep_sequence(plan2, total2)
    target_len = int(round(2.0 * SR))
    if len(y2) < target_len:
        y2 = np.concatenate([y2, np.zeros(target_len - len(y2))])
    else:
        y2 = y2[:target_len]
    add('09_esc_bluejay_startup.wav',
        'Стартовая мелодия Bluejay (по умолчанию) при подключении аккумулятора, 4 ESC с расстройкой',
        y2, 'Bluejay 0.21.x-класс (расчёт по asm, 24.5 МГц)', 'ротор не вращается', '0 (armed)', 0,
        ['esc_startup_melody'],
        notes='Питч исправлен 2027-01-01 по формуле bluejay-rtttl-parse: B4/E5/B4/F#5/E5/B5/B5 = 492.4/661.5/492.4/733.5/661.5/983.0/983.0 Гц (было 763.7/1044.1/1166.5/1605.8); длительности ≈105.6/104.3/105.6/106.3/104.3/211.6/52.9 мс (паузы 13/211 мс), мелодия ≈1.04 с; не запись реального ESC.',
        extra={'beep_plan_segments': [
            {'t_s': round(t, 4), 'freq_hz': round(f, 1), 'dur_ms': round(d * 1000.0, 1), 'tag': tag}
            for (t, f, d, tag) in plan2]})

    # 10: layer demo at 5" hover: aero-only then BLDC/ESC-only (30 ms crossfade)
    rpm_demo = 10735.0
    seg_a = mix_quad_var(2.0, constant(rpm_demo), constant(0.5), blades=3, D=0.12954,
                         pole_pairs=7, pwm_khz=0, airspeed_fn=None,
                         seed0=1610, include_aero=True, include_bldc=False,
                         include_broadband=True, include_wind=False)
    seg_b = mix_quad_var(2.0, constant(rpm_demo), constant(0.5), blades=3, D=0.12954,
                         pole_pairs=7, pwm_khz=48, airspeed_fn=None,
                         seed0=1611, include_aero=False, include_bldc=True,
                         include_broadband=False, include_wind=False)
    fade_seg = 20.0
    fade_edges(seg_a, fade_seg)
    fade_edges(seg_b, fade_seg)
    sig = crossfade_join(seg_a, seg_b, 30.0)
    add('10_layers_aero_vs_bldc_5in_hover.wav',
        'Демо слоёв 5" на висении: 0–2 с только аэро (тональный+широкополосный), 2–4 с только BLDC/ESC',
        sig, '5" freestyle (D=0.12954 м, 14P, Bluejay 48 кГц)', '10 735 об/мин (фиксировано)',
        '0.5', 3,
        ['aero_tonal', 'aero_broadband'] + ['bldc', 'esc_alias'],
        notes='Кроссфейд 30 мс в середине; демонстрирует раздельно аэродинамический и электрический вклады; уровни не калиброваны.')

    # 11/12: illustrative post-processing before/after demo (3.0 s, 5" hover + beep + impact)
    demo_dur = 3.0
    base = mix_quad_var(demo_dur, constant(10735.0), constant(0.38), blades=3, D=0.12954,
                        pole_pairs=7, pwm_khz=48, airspeed_fn=constant(2.0), seed0=1631,
                        include_aero=True, include_bldc=True, include_broadband=True,
                        include_wind=True)
    # short Bluejay f1 beep (4 ESC) at 0.7 s
    f_short, d_short = ps.bluejay_tone(66, 30)
    beep_seg = ps.tone_wave(f_short, d_short, amp=0.22)
    for k, (det, st) in enumerate(zip((0.996, 1.000, 1.005, 0.998), (0.0, 0.003, 0.006, 0.009))):
        seg = ps.tone_wave(f_short * det, d_short, amp=0.20)
        ps.place(base, seg, 0.70 + st)
    # synthetic impact thump at 1.7 s (illustrative only, not a calibrated crash model)
    n_imp = int(0.18 * SR)
    t_imp = np.arange(n_imp) / SR
    rng_noise = ps.shaped_noise(n_imp, 777, lambda f: 1.0 / (1.0 + (f / 900.0) ** 2))
    imp = (0.55 * np.exp(-t_imp / 0.035) * np.sin(2.0 * math.pi * 92.0 * t_imp)
           + 0.25 * np.exp(-t_imp / 0.025) * rng_noise)
    ps.place(base, imp, 1.70)
    fade_edges(base, 15.0)
    # scale for processing (peak -3 dBFS), run chain, then files are normalized to -1.5 dBFS
    scale = 10.0 ** (-3.0 / 20.0) / max(float(np.max(np.abs(base))), 1e-9)
    before = base * scale
    after = postfx_chain(before)
    add('11_postfx_demo_before.wav',
        'Демо постобработки «до»: 5" висение + короткий Bluejay-бип (0.7 с) + синтетический удар (1.7 с), без постобработки',
        before, '5" freestyle (D=0.12954 м, 14P, Bluejay 48 кГц)',
        '10 735 об/мин (фиксировано)', '0.38', 3,
        ['aero_tonal', 'aero_broadband', 'bldc', 'esc_alias', 'wind', 'startup_beep', 'impact_synthetic'],
        notes='Иллюстрация постобработки: вход масштабирован к peak −3 dBFS; файл нормализован к peak −1.5 dBFS; удар — синтетический thump, не модель краша.')
    add('12_postfx_demo_after.wav',
        'Демо постобработки «после»: та же смесь через HPF 25 Гц, low shelf +2 дБ @120 Гц, peak +1.5 дБ @1.2 кГц, high shelf −3 дБ @6 кГц, tanh 1.15, компрессор −18 дБ 2:1 (5/80 мс), soft limiter −1.0 dBFS',
        after, '5" freestyle (D=0.12954 м, 14P, Bluejay 48 кГц)',
        '10 735 об/мин (фиксировано)', '0.38', 3,
        ['aero_tonal', 'aero_broadband', 'bldc', 'esc_alias', 'wind', 'startup_beep', 'impact_synthetic', 'postfx_chain'],
        notes='Иллюстрация цепочки постобработки; уровни нормализованы к peak −1.5 dBFS для A/B-прослушивания; параметры не откалиброваны по железу.')

    manifest = dict(
        format_version=1,
        title='Аудио-прототипы исследования 16 (процедурная генерация звука FPV-дрона)',
        warning=WARNING,
        generated_by='docs/current_research/16_procedural_audio/scripts/generate_audio_prototypes.py',
        generate_command=GEN_CMD,
        sample_rate=SR,
        bits=16,
        channels=1,
        file_count=len(entries),
        total_bytes=sum(os.path.getsize(os.path.join(out_dir, e['file'])) for e in entries),
        files=entries,
    )
    with open(os.path.join(out_dir, 'manifest.json'), 'w', encoding='utf-8', newline='\n') as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2)
        f.write('\n')
    print('manifest.json written: %d files, total %d bytes' % (
        len(entries), manifest['total_bytes']))


if __name__ == '__main__':
    main()
