#!/usr/bin/env python3
"""Research prototype: procedural FPV audio layers + startup beeps.

Pure numpy + stdlib. This is a RESEARCH artifact, not project code:
it demonstrates the layer math and generates comparison spectrograms.
Deterministic: fixed seeds, pure functions, no wall clock.
"""
import os, sys, math, json, wave
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import audio_analyze as aa

SR = 48000


# --------------------------------------------------------------------------
# Deterministic noise (xorshift32, same family as audio_design.md §3.5)
# --------------------------------------------------------------------------
def xorshift32(n, seed):
    x = seed & 0xFFFFFFFF
    out = np.empty(n, dtype=np.float64)
    for i in range(n):
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        out[i] = x * (2.0 / 4294967296.0) - 1.0
    return out


def shaped_noise(n, seed, shape_fn):
    """White noise shaped in frequency domain (offline prototype only)."""
    w = xorshift32(n, seed)
    W = np.fft.rfft(w)
    f = np.fft.rfftfreq(n, 1.0 / SR)
    env = shape_fn(f)
    y = np.fft.irfft(W * env, n=n)
    rms = np.sqrt(np.mean(y * y))
    return y / rms if rms > 1e-12 else y


def slow_noise(n, seed, fc=30.0):
    w = xorshift32(n, seed)
    W = np.fft.rfft(w)
    f = np.fft.rfftfreq(n, 1.0 / SR)
    env = 1.0 / (1.0 + (f / fc) ** 2)
    y = np.fft.irfft(W * env, n=n)
    rms = np.sqrt(np.mean(y * y))
    return y / rms if rms > 1e-12 else y


def aero_broadband_env(f):
    # Band-limited broadband hump, peak ~1.2 kHz, rolloff above 3.5 kHz
    lo = (f / 180.0) ** 2 / (1.0 + (f / 180.0) ** 2)
    hi = 1.0 / (1.0 + (f / 3200.0) ** 2.5)
    hump = 1.0 + 1.6 * np.exp(-0.5 * (np.log(np.maximum(f, 1.0) / 1200.0) / 0.75) ** 2)
    return lo * hi * hump


def wind_env(f):
    lo = (f / 80.0) ** 2 / (1.0 + (f / 80.0) ** 2)
    hi = 1.0 / (1.0 + (f / 1800.0) ** 1.5)
    return lo * hi


# --------------------------------------------------------------------------
# Rotor voice: aero tonal + broadband + BLDC + ESC
# --------------------------------------------------------------------------
BLADE_HARMONICS = {
    2: [1.0, 0.34, 0.16, 0.08, 0.04, 0.02],
    3: [1.0, 0.45, 0.24, 0.13, 0.07, 0.04],
    4: [1.0, 0.55, 0.31, 0.18, 0.10, 0.06],
}
BLADE_BROADBAND = {2: 0.80, 3: 1.00, 4: 1.20}


def synth_rotor(dur, rpm, blades=3, D=0.12954, pole_pairs=7, pwm_khz=48,
                cmd=0.5, airspeed=0.0, seed=1, tone_gain=0.32,
                include_aero=True, include_bldc=True, include_broadband=True,
                include_wind=True, generic_pwm_direct=False):
    n = int(dur * SR)
    t = np.arange(n) / SR
    f_m = rpm / 60.0
    f_bp = f_m * blades
    f_e = f_m * pole_pairs
    v_tip = math.pi * D * f_m
    out = np.zeros(n)

    def add_tone(freq, amp, phase=0.0):
        if freq <= 10.0 or freq >= 0.45 * SR or amp == 0.0:
            return
        out[:] += amp * np.sin(2 * math.pi * freq * t + phase)

    A = cmd ** 1.2 * (0.3 + 0.7 * min(rpm / 45000.0, 1.0))

    if include_aero:
        weights = BLADE_HARMONICS.get(int(blades), BLADE_HARMONICS[3])
        for k, w in enumerate(weights, start=1):
            fk = k * f_bp
            if fk >= 0.45 * SR:
                break
            # slight blade-dependent phase so harmonics do not align to one click
            add_tone(fk, tone_gain * A * w, phase=0.37 * k * k)

    if include_broadband:
        bb_gain = BLADE_BROADBAND.get(int(blades), 1.0)
        noise = shaped_noise(n, seed ^ 0x9E3779B9, aero_broadband_env)
        am = 1.0 + 0.15 * slow_noise(n, seed ^ 0x7F4A7C15, 30.0)
        out[:] += 0.13 * bb_gain * A * noise * am

    if include_wind and airspeed > 0.0:
        v = airspeed
        nz = shaped_noise(n, seed ^ 0x85EBCA6B, wind_env)
        g = 0.10 * min(v * v / 900.0, 1.0)
        am = 1.0 + 0.12 * slow_noise(n, seed ^ 0x165667B1, 8.0)
        out[:] += g * nz * am

    if include_bldc:
        # Magnetic/electrical tones: electrical frequency and 2nd harmonic
        mot = 0.075 * (cmd ** 0.8)
        add_tone(f_e, mot, phase=0.11)
        add_tone(2 * f_e, 0.35 * mot, phase=0.23)
        # 6-step commutation ripple: 6 * f_e
        add_tone(6 * f_e, 0.045 * mot, phase=0.31)
        # Cogging (12N14P: LCM(12,14)=84 per mechanical rev) - low, mostly masked
        add_tone(84 * f_m, 0.010 * (cmd ** 0.5), phase=0.41)

    # ESC / PWM audible product
    if pwm_khz > 0:
        f_pwm = pwm_khz * 1000.0
        w_pwm = {24: 1.0, 48: 0.6, 96: 0.3}.get(int(pwm_khz), 0.5)
        if generic_pwm_direct and f_pwm < 0.45 * SR:
            # e.g. generic 8 kHz ESC carrier is directly audible
            add_tone(f_pwm, 0.026 * w_pwm * (cmd ** 1.5), phase=0.0)
            add_tone(2 * f_pwm, 0.008 * w_pwm * (cmd ** 1.5), phase=0.2)
        else:
            N = max(1, int(round(f_pwm / max(f_e, 200.0))))
            f_esc = abs(N * f_e - f_pwm)
            if 60.0 < f_esc < 0.45 * SR:
                add_tone(f_esc, 0.05 * w_pwm * (cmd ** 2), phase=0.5)
    return out, dict(f_m=f_m, f_bp=f_bp, f_e=f_e, v_tip=v_tip)


def mix_quad(rpm_list, blades=3, D=0.12954, pole_pairs=7, pwm_khz=48,
             cmd_list=None, airspeed=0.0, dur=1.5, seed0=1,
             include_aero=True, include_bldc=True, include_broadband=True,
             include_wind=True, generic_pwm_direct=False):
    n = int(dur * SR)
    L = np.zeros(n)
    R = np.zeros(n)
    if cmd_list is None:
        cmd_list = [0.5] * 4
    pan = [-0.35, 0.35, -0.35, 0.35]  # FR, RL, FL, RR approximate left/right
    info = None
    for i in range(4):
        s, info = synth_rotor(dur, rpm_list[i], blades=blades, D=D,
                              pole_pairs=pole_pairs, pwm_khz=pwm_khz,
                              cmd=cmd_list[i], airspeed=airspeed, seed=seed0 + i * 101,
                              include_aero=include_aero, include_bldc=include_bldc,
                              include_broadband=include_broadband, include_wind=include_wind,
                              generic_pwm_direct=generic_pwm_direct)
        # equal-power pan (fixed)
        p = pan[i]
        th = (p + 1.0) * math.pi / 4.0
        L += s * math.cos(th)
        R += s * math.sin(th)
    return np.stack([L, R], axis=1), info


# --------------------------------------------------------------------------
# Startup beeps (pitch-calibrated 2027-01-01; see report §5.4)
# --------------------------------------------------------------------------
# Root cause of the earlier pitch error: the first prototype assumed 2 SYSCLK
# per DJNZ loop iteration. On EFM8 (CIP-51) the actual loop timing is ~4 SYSCLK
# per DJNZ ACC/self-loop iteration and the startup/arming beeps run at 24.5 MHz
# (HFOSC0).  For Bluejay the ecosystem parser (bird-sanctuary/bluejay-rtttl-parse)
# provides the calibrated formula
#     f = 1e6 / (24.72 * Temp3 + 399.3)  [Hz]
# which matches the default RTTTL melody notes B4/E5/F#5/B5 (~492.4/661.5/
# 733.5/983.0 Hz) and RTTTL note/pause durations (burst = 399.3 us).
BLUEJAY_TONE_SLOPE_US = 24.72
BLUEJAY_TONE_INTERCEPT_US = 399.3
BLHELI_BURST_US = 399.3


def blheli_s_tone(temp3, temp4, clock_hz=24.5e6, beep_strength=40):
    """BLHeli_S beep_f1..f4 frequency/duration from BLHeli_S.asm.

    Burst (beep_onoff, 2 phases, four 256-iteration ACC loops, Beep_Strength
    and 150 loops) is the same code as Bluejay: ~399.3 us at 24.5 MHz
    (calibrated via the Bluejay RTTTL formula).  BLHeli_S beep_off loops on
    ACC: Temp3 iterations in the first pass and 256 iterations in each of the
    following Temp3-1 passes (DJNZ ACC ~= 4 SYSCLK per iteration).  This is an
    estimate: uncertainty ~2-3 % (oscillator tolerance) + instruction timing,
    hardware recording still pending.
    """
    acc_iter = temp3 + max(temp3 - 1, 0) * 256
    period_us = BLHELI_BURST_US + acc_iter * (4.0 * 1e6 / clock_hz)
    freq = 1e6 / period_us
    dur = temp4 * period_us / 1e6
    return freq, dur


BLHELI_F = {
    'f1': (20, 120), 'f2': (16, 140), 'f3': (13, 180), 'f4': (11, 200),
}


def bluejay_tone(temp3, pulses, clock_hz=24.5e6, beep_strength=40):
    """Bluejay tone from calibrated Bluejay ecosystem formula (24.5 MHz).

    f = 1e6 / (24.72*Temp3 + 399.3) Hz; the period already includes the burst.
    """
    period_us = BLUEJAY_TONE_SLOPE_US * temp3 + BLUEJAY_TONE_INTERCEPT_US
    freq = 1e6 / period_us
    dur = pulses * period_us / 1e6
    return freq, dur


def tone_wave(freq, dur, harmonics=(1.0, 0.5, 0.33, 0.25, 0.2, 0.16, 0.12, 0.10),
              amp=0.25, attack=0.004, release=0.008):
    n = int(round(dur * SR))
    if n <= 0:
        return np.zeros(0)
    t = np.arange(n) / SR
    y = np.zeros(n)
    for k, h in enumerate(harmonics, start=1):
        if k * freq >= 0.48 * SR:
            break
        y += h * np.sin(2 * math.pi * k * freq * t + 0.17 * k)
    env = np.ones(n)
    a = min(int(attack * SR), n // 2)
    r = min(int(release * SR), n // 2)
    if a > 0:
        env[:a] = np.linspace(0.0, 1.0, a)
    if r > 0:
        env[-r:] = np.linspace(1.0, 0.0, r)
    return amp * y * env


def place(dst, seg, t0, amp=1.0):
    i0 = int(round(t0 * SR))
    i1 = min(len(dst), i0 + len(seg))
    if i0 < len(dst) and i1 > i0:
        dst[i0:i1] += amp * seg[:i1 - i0]


def beep_plan_blheli_s():
    """Power-on trio + signal detect triple f1 + arm-end triple f4 (BLHeli_S asm)."""
    segs = []
    t = 0.20
    for name in ('f1', 'f2', 'f3'):
        f, d = blheli_s_tone(*BLHELI_F[name])
        segs.append((t, f, d, name))
        t += d + 0.030
    t += 0.35
    for _ in range(3):
        f, d = blheli_s_tone(*BLHELI_F['f1'])
        segs.append((t, f, d, 'f1_sig'))
        t += d
    t += 0.20
    for _ in range(3):
        f, d = blheli_s_tone(*BLHELI_F['f4'])
        segs.append((t, f, d, 'f4_arm'))
        t += d
    total = t + 0.15
    return segs, total


def beep_plan_bluejay():
    """Default Bluejay startup melody (Eep_Pgm_Beep_Melody bytes in Bluejay.asm)."""
    data = [2, 58, 4, 32, 52, 66, 13, 0, 69, 45, 13, 0, 52, 66, 13, 0,
            78, 39, 211, 0, 69, 45, 208, 25, 52, 25, 0]
    pairs = data[4:]
    segs = []
    t = 0.10
    i = 0
    while i + 1 < len(pairs):
        item1, item2 = pairs[i], pairs[i + 1]
        i += 2
        if item1 == 0:
            break
        if item2 == 0:
            t += item1 / 1000.0
            continue
        f, d = bluejay_tone(item2, item1)
        segs.append((t, f, d, 'melody'))
        t += d
    total = t + 0.15
    return segs, total


def synth_beep_sequence(plan, total, esc_count=4, detune=(0.994, 1.000, 1.007, 0.998),
                        stagger_ms=(0, 4, 8, 12), gains=(0.9, 1.0, 0.85, 0.95)):
    n = int(total * SR)
    out = np.zeros(n)
    for e in range(esc_count):
        for (t0, freq, dur, _tag) in plan:
            f = freq * detune[e % len(detune)]
            seg = tone_wave(f, dur, amp=0.22 * gains[e % len(gains)])
            place(out, seg, t0 + stagger_ms[e % len(stagger_ms)] / 1000.0)
    return out


def write_wav(path, x):
    x = np.asarray(x, dtype=np.float64)
    if x.ndim == 1:
        x = x[:, None]
    pcm = np.clip(x, -1.0, 1.0)
    pcm = (pcm * 32767.0).astype('<i2')
    w = wave.open(path, 'wb')
    w.setnchannels(x.shape[1])
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes(pcm.tobytes())
    w.close()


# --------------------------------------------------------------------------
# Main: generate demo signals, WAV (temp) and spectrograms (report folder)
# --------------------------------------------------------------------------
def main():
    audio_dir = sys.argv[1]  # temp dir for WAV outputs (not committed)
    out_dir = sys.argv[2]    # report spectrograms dir
    os.makedirs(audio_dir, exist_ok=True)
    os.makedirs(out_dir, exist_ok=True)
    meta = {}

    # 5" freestyle hover / full throttle
    for name, rpm, cmd, title in [
        ('synth_5in_hover', 11200.0, 0.38,
         'Прототип: 5" freestyle (3 лопасти, 14P, Bluejay 48 кГц), висение ~11 200 об/мин'),
        ('synth_5in_full', 28050.0, 1.0,
         'Прототип: 5" freestyle, полный газ 28 050 об/мин (BPF 1403 Гц)'),
    ]:
        sig, info = mix_quad([rpm] * 4, blades=3, D=0.12954, pole_pairs=7, pwm_khz=48,
                             cmd_list=[cmd] * 4, airspeed=12.0 if 'hover' in name else 25.0,
                             dur=1.5, seed0=1100 + int(rpm),
                             include_aero=True, include_bldc=True,
                             include_broadband=True, include_wind=True)
        mono = sig.mean(axis=1)
        write_wav(os.path.join(audio_dir, name + '.wav'), sig)
        m = aa.spectrogram_svg(mono, SR, os.path.join(out_dir, name + '.svg'), title,
                               fmin=0, fmax=8000, n_fft=4096, hop=512,
                               db_floor=-100, t0=0.0, t1=1.5)
        m.update({k: round(v, 2) for k, v in info.items()})
        meta[name] = m

    # Replica of test-stand recording conditions (2-blade assumed, BPF=197 Hz, generic 8 kHz ESC)
    sig, info = mix_quad([5910.0] * 4, blades=2, D=0.1778, pole_pairs=7, pwm_khz=8,
                         cmd_list=[0.5] * 4, airspeed=0.0, dur=1.5, seed0=2024,
                         include_aero=True, include_bldc=True,
                         include_broadband=True, include_wind=False,
                         generic_pwm_direct=True)
    mono = sig.mean(axis=1)
    write_wav(os.path.join(audio_dir, 'synth_stand_repro_prop50.wav'), sig)
    m = aa.spectrogram_svg(mono, SR, os.path.join(out_dir, 'synth_stand_repro_prop50.svg'),
                           'Прототип: реплика условий стенда (BPF 197 Гц, 2 лопасти, ESC 8 кГц), 0–8 кГц',
                           fmin=0, fmax=8000, n_fft=4096, hop=512, db_floor=-95,
                           t0=0.2, t1=1.4)
    m.update({k: round(v, 2) for k, v in info.items()})
    meta['synth_stand_repro_prop50'] = m

    # BLHeli_S startup sequence
    plan, total = beep_plan_blheli_s()
    y = synth_beep_sequence(plan, total)
    write_wav(os.path.join(audio_dir, 'synth_blheli_s_startup.wav'), y)
    aa.spectrogram_svg(y, SR, os.path.join(out_dir, 'synth_blheli_s_startup.svg'),
                       'Прототип: BLHeli_S — 3 стартовых тона (f1,f2,f3), 3×f1 (сигнал), 3×f4 (arm), 4 ESC',
                       fmin=0, fmax=8000, n_fft=1024, hop=256, db_floor=-100, t0=0.0, t1=total)
    meta['synth_blheli_s_startup'] = dict(
        total_s=round(total, 3),
        segments=[dict(t=round(t, 4), f_hz=round(f, 1), dur_ms=round(d * 1000, 1), tag=tag)
                  for (t, f, d, tag) in plan])

    # Bluejay startup melody
    plan2, total2 = beep_plan_bluejay()
    y2 = synth_beep_sequence(plan2, total2)
    write_wav(os.path.join(audio_dir, 'synth_bluejay_startup.wav'), y2)
    aa.spectrogram_svg(y2, SR, os.path.join(out_dir, 'synth_bluejay_startup.svg'),
                       'Прототип: Bluejay — мелодия по умолчанию (763/1044/1167/1606 Гц), 4 ESC с расстройкой',
                       fmin=0, fmax=8000, n_fft=1024, hop=256, db_floor=-100, t0=0.0, t1=total2)
    meta['synth_bluejay_startup'] = dict(
        total_s=round(total2, 3),
        segments=[dict(t=round(t, 4), f_hz=round(f, 1), dur_ms=round(d * 1000, 1), tag=tag)
                  for (t, f, d, tag) in plan2])

    # Blade-count comparison: same RPM = 30000, 2/3/4 blades (179/269/359 Hz... no: 500*B)
    spectra = {}
    for blades in (2, 3, 4):
        s, info = synth_rotor(1.5, 30000.0, blades=blades, D=0.12954, pole_pairs=7,
                              pwm_khz=48, cmd=0.8, airspeed=0.0, seed=3100 + blades,
                              tone_gain=0.32)
        spectra[blades] = s
        write_wav(os.path.join(audio_dir, f'synth_blades_{blades}.wav'), s)
    meta['blade_compare'] = {str(b): {'bpf_hz': round(500.0 * b, 1)} for b in (2, 3, 4)}

    # Simple spectrum comparison SVG (2/3/4 blades, 0-4 kHz)
    write_blade_spectrum_svg(spectra, os.path.join(out_dir, 'synth_blades_compare_spectrum.svg'))

    with open(os.path.join(audio_dir, 'prototype_meta.json'), 'w', encoding='utf-8') as f:
        json.dump(meta, f, ensure_ascii=False, indent=2)
    print(json.dumps(meta, ensure_ascii=False, indent=2)[:2000])


def write_blade_spectrum_svg(spectra, out_path):
    n_fft = 1 << 17
    freqs = np.fft.rfftfreq(n_fft, 1.0 / SR)
    mask = freqs <= 4000
    W, H, ml, mr, mt, mb = 900, 420, 70, 20, 42, 50
    colors = {2: '#1f77b4', 3: '#d62728', 4: '#2ca02c'}
    parts = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" font-family="Arial" font-size="11">',
             f'<rect width="{W}" height="{H}" fill="white"/>',
             f'<text x="{ml}" y="22" font-size="14" font-weight="bold">Прототип: спектр 2/3/4 лопастей, 30 000 об/мин, без ветра (среднее 4 роторов, 0–4 кГц)</text>']
    curves = {}
    for b, s in spectra.items():
        win = np.hanning(len(s))
        X = np.abs(np.fft.rfft(s * win, n=n_fft)) / (win.sum() / 2.0)
        db = 20 * np.log10(np.maximum(X, 1e-9))
        curves[b] = db
    top = max(float(np.max(v[mask])) for v in curves.values())
    bottom = top - 70.0
    def px(f): return ml + f / 4000.0 * (W - ml - mr)
    def py(v): return mt + (top - v) / (top - bottom) * (H - mt - mb)
    for f in range(0, 4001, 500):
        x = px(f)
        parts.append(f'<line x1="{x:.1f}" y1="{mt}" x2="{x:.1f}" y2="{H-mb}" stroke="#ddd" stroke-width="1"/>')
        parts.append(f'<text x="{x:.1f}" y="{H-mb+16}" text-anchor="middle">{f}</text>')
    for dbv in range(int(bottom), int(top) + 1, 10):
        y = py(dbv)
        parts.append(f'<line x1="{ml}" y1="{y:.1f}" x2="{W-mr}" y2="{y:.1f}" stroke="#eee" stroke-width="1"/>')
        parts.append(f'<text x="{ml-6}" y="{y+4:.1f}" text-anchor="end">{dbv}</text>')
    fm = freqs[mask]
    for b, db in curves.items():
        d = db[mask]
        step = max(1, len(fm) // 1800)
        pts = ' '.join(f'{px(float(fm[i])):.1f},{py(float(d[i])):.1f}' for i in range(0, len(fm), step))
        parts.append(f'<polyline points="{pts}" fill="none" stroke="{colors[b]}" stroke-width="1.2" opacity="0.85"/>')
    parts.append(f'<text x="{ml}" y="{H-12}">Синий — 2 лопасти (BPF 1 кГц), красный — 3 (1.5 кГц), зелёный — 4 (2 кГц); гармоники и широкополосная составляющая</text>')
    parts.append('</svg>')
    with open(out_path, 'w', encoding='utf-8') as f:
        f.write('\n'.join(parts))


if __name__ == '__main__':
    main()
