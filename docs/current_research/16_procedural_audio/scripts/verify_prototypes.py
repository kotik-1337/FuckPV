#!/usr/bin/env python3
"""Verify WAV prototypes/manifest and measure key FFT peaks (research artifact).

Usage:
  python docs/current_research/16_procedural_audio/scripts/verify_prototypes.py [--out report.json]
"""
import os, sys, json, wave, hashlib, math, argparse
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
PROTO = os.path.normpath(os.path.join(HERE, '..', 'prototypes'))


def read_wav(path):
    w = wave.open(path, 'rb')
    sr = w.getframerate()
    ch = w.getnchannels()
    sw = w.getsampwidth()
    n = w.getnframes()
    raw = w.readframes(n)
    w.close()
    x = np.frombuffer(raw, dtype='<i2').astype(np.float64) / 32768.0
    if ch > 1:
        x = x.reshape(-1, ch).mean(axis=1)
    return sr, ch, sw, n, x


def peak_near(x, sr, f0, rel_tol=0.08):
    if len(x) < 256:
        return 0.0, 1e9
    n = 1 << int(np.ceil(np.log2(max(len(x), 4096))))
    win = np.hanning(len(x))
    X = np.abs(np.fft.rfft(x * win, n=n)) / (win.sum() / 2.0)
    f = np.fft.rfftfreq(n, 1.0 / sr)
    lo = f0 * (1.0 - rel_tol)
    hi = f0 * (1.0 + rel_tol)
    m = (f >= lo) & (f <= hi)
    if not np.any(m):
        return 0.0, 1e9
    idx = np.where(m)[0][int(np.argmax(X[m]))]
    return float(f[idx]), abs(float(f[idx]) - f0) / f0 * 100.0


def segment(x, sr, t_s, dur_s):
    i0 = int(round(t_s * sr))
    i1 = min(len(x), i0 + int(round(dur_s * sr)))
    return x[i0:i1]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default=os.path.join(PROTO, 'verification_report.json'))
    args = ap.parse_args()
    man = json.load(open(os.path.join(PROTO, 'manifest.json'), encoding='utf-8'))
    results = []
    all_ok = True
    for e in man['files']:
        p = os.path.join(PROTO, e['file'])
        sr, ch, sw, n, x = read_wav(p)
        peak = float(np.max(np.abs(x)))
        peak_dbfs = 20 * math.log10(max(peak, 1e-12))
        rms = math.sqrt(float(np.mean(x * x)))
        rms_dbfs = 20 * math.log10(max(rms, 1e-12))
        sha = hashlib.sha256(open(p, 'rb').read()).hexdigest()
        dur = n / sr
        checks = dict(
            exists=os.path.exists(p),
            sr_48000=(sr == 48000),
            bits_16=(sw == 2),
            mono=(ch == 1),
            duration_2_6=(2.0 <= dur <= 6.0),
            peak_le_minus1=(peak_dbfs <= -1.0),
            frames_match=(n == e['frames']),
            sha_match=(sha == e['sha256']),
            peak_match=(abs(peak_dbfs - e['peak_dbfs']) <= 0.05),
        )
        ok = all(checks.values())
        all_ok = all_ok and ok
        results.append(dict(file=e['file'], duration_s=round(dur, 3), frames=n,
                            peak_dbfs=round(peak_dbfs, 2), rms_dbfs=round(rms_dbfs, 2),
                            sha256=sha, checks=checks, ok=ok))
    tone_checks = []
    # Expected physical/calculated frequencies (Hz)
    expectations = {
        '01_flight_5in_freestyle_hover.wav': [('BPF', 3 * 10735.0 / 60.0)],
        '03_flight_3in_cinewhoop_hover.wav': [('BPF', 3 * 22693.0 / 60.0)],
        '04_flight_7in_longrange_hover.wav': [('BPF', 3 * 7305.0 / 60.0)],
        '05_blades_2_30000rpm.wav': [('BPF', 2 * 500.0)],
        '06_blades_3_30000rpm.wav': [('BPF', 3 * 500.0)],
        '07_blades_4_30000rpm.wav': [('BPF', 4 * 500.0)],
        '10_layers_aero_vs_bldc_5in_hover.wav': [('BPF', 3 * 10735.0 / 60.0)],
    }
    for fn, items in expectations.items():
        p = os.path.join(PROTO, fn)
        sr, ch, sw, n, x = read_wav(p)
        for label, f0 in items:
            seg = x[int(0.2 * sr):min(len(x), int(1.8 * sr))]
            f, err = peak_near(seg, sr, f0, rel_tol=0.05)
            ok = err <= 1.5
            all_ok = all_ok and ok
            tone_checks.append(dict(file=fn, label=label, expected_hz=round(f0, 2),
                                    measured_hz=round(f, 2), error_pct=round(err, 3), ok=ok))
    # Beep checks from manifest segments (first occurrence per tag; melody notes all)
    for fn in ('08_esc_blheli_s_startup.wav', '09_esc_bluejay_startup.wav'):
        entry = next(e for e in man['files'] if e['file'] == fn)
        sr, ch, sw, n, x = read_wav(os.path.join(PROTO, fn))
        segs = entry.get('beep_plan_segments', [])
        if fn.startswith('08'):
            seen = set()
            chosen = []
            for s in segs:
                if s['tag'] not in seen:
                    seen.add(s['tag'])
                    chosen.append(s)
        else:
            chosen = segs
        for s in chosen:
            f0 = s['freq_hz']
            seg = segment(x, sr, s['t_s'], s['dur_ms'] / 1000.0)
            f, err = peak_near(seg, sr, f0, rel_tol=0.06)
            ok = err <= 2.5
            all_ok = all_ok and ok
            tone_checks.append(dict(file=fn, label=s['tag'], t_s=s['t_s'],
                                    expected_hz=f0, measured_hz=round(f, 2),
                                    error_pct=round(err, 3), ok=ok))
    report = dict(all_pass=all_ok, file_count=len(results), files=results,
                  tone_checks=tone_checks)
    with open(args.out, 'w', encoding='utf-8') as f:
        json.dump(report, f, ensure_ascii=False, indent=2)
        f.write('\n')
    print('files:', len(results), 'ALL_OK', all_ok)
    for r in results:
        print('%s dur=%.2f peak=%.2f dBFS ok=%s' % (r['file'], r['duration_s'], r['peak_dbfs'], r['ok']))
    print('tone checks:', len(tone_checks), 'ok=', sum(1 for t in tone_checks if t['ok']))
    for t in tone_checks:
        print('  %s %-6s exp=%.1f meas=%.1f err=%.2f%% ok=%s' % (
            t['file'][:2], t['label'], t['expected_hz'], t['measured_hz'], t['error_pct'], t['ok']))


if __name__ == '__main__':
    main()
