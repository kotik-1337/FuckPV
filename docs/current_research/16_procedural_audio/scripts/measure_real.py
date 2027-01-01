#!/usr/bin/env python3
"""Measure spectral features of real test-stand recordings (research artifact).

Input directory: WAV files downloaded from
https://github.com/grigoriev-vladimir/drone-audio-dataset (MIT) and
https://github.com/saraalemadi/DroneAudioDataset (license unclear; see report).
Output: JSON with per-file peaks, harmonic comb estimate of BPF, band energy.
"""
import sys, os, json, glob
import numpy as np
import audio_analyze as aa


def comb_estimate(seg, sr, fmin=35.0, fmax=400.0, nharm=8):
    n = len(seg)
    nfft = 1 << (int(np.ceil(np.log2(max(n, 8192)))))
    w = np.hanning(n)
    X = np.abs(np.fft.rfft(seg * w, n=nfft)) / (w.sum() / 2.0)
    f = np.fft.rfftfreq(nfft, 1.0 / sr)
    best = (0.0, 0.0)
    # coarse grid, then refine
    grid = np.arange(fmin, fmax, 0.5)
    for f0 in grid:
        s = 0.0
        for k in range(1, nharm + 1):
            fk = k * f0
            if fk > 6000:
                break
            m = (f > fk - 3.0) & (f < fk + 3.0)
            s += float(np.max(X[m])) if m.any() else 0.0
        if s > best[0]:
            best = (s, float(f0))
    # refine around best
    b = best[1]
    for f0 in np.arange(max(fmin, b - 2.0), b + 2.0 + 1e-9, 0.05):
        s = 0.0
        for k in range(1, nharm + 1):
            fk = k * f0
            if fk > 6000:
                break
            m = (f > fk - 3.0) & (f < fk + 3.0)
            s += float(np.max(X[m])) if m.any() else 0.0
        if s > best[0]:
            best = (s, float(f0))
    f0 = best[1]
    harm = []
    for k in range(1, nharm + 1):
        fk = k * f0
        m = (f > fk - 3.0) & (f < fk + 3.0)
        harm.append(float(np.max(X[m])) if m.any() else 0.0)
    ref = harm[0] if harm[0] > 0 else 1e-9
    return f0, [round(20 * np.log10(max(h, 1e-9) / ref), 1) for h in harm]


def analyze_file(path, t0=0.4, t1=1.7):
    sr, x, ch, sw = aa.read_wav(path)
    a, b = int(t0 * sr), min(int(t1 * sr), len(x))
    seg = x[a:b]
    rms = float(np.sqrt(np.mean(seg * seg)))
    peaks, X, f = aa.find_peaks(seg, sr, fmax=min(16000, sr / 2), top=12, min_sep_hz=25)
    def band(lo, hi):
        m = (f >= lo) & (f < hi)
        return float(np.sum(X[m] ** 2))
    tot = band(20, min(16000, sr / 2))
    bands = {f'{lo}-{hi}': round(100 * band(lo, hi) / tot, 1)
             for lo, hi in [(20, 200), (200, 1000), (1000, 4000), (4000, 8000), (8000, 16000)]}
    f0, harm = comb_estimate(seg, sr)
    # energy at ~8 kHz line
    line8 = float(np.max(X[(f > 7950) & (f < 8060)]))
    return dict(file=os.path.basename(path), sr=sr, dur=round(len(x) / sr, 3), rms=round(rms, 4),
                peaks=[[round(p[0], 1), round(p[1], 1)] for p in peaks],
                comb_bpf_hz=round(f0, 2), harmonics_db=harm, band_pct=bands,
                line_8k_db=round(20 * np.log10(max(line8, 1e-12)), 1))


def main():
    d = sys.argv[1]
    out = sys.argv[2]
    res = []
    for p in sorted(glob.glob(os.path.join(d, 'clips_*.wav'))):
        res.append(analyze_file(p))
    for p in sorted(glob.glob(os.path.join(d, 'sara_*.wav'))):
        res.append(analyze_file(p, 0.05, min(0.95, 1.0)))
    with open(out, 'w', encoding='utf-8') as f:
        json.dump(res, f, ensure_ascii=False, indent=2)
    for r in res:
        print(r['file'], 'BPF~', r['comb_bpf_hz'], 'Harm', r['harmonics_db'][:6], 'rms', r['rms'], '8k', r['line_8k_db'])


if __name__ == '__main__':
    main()
