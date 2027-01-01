#!/usr/bin/env python3
"""Research-only spectral analysis (pure numpy + stdlib). No project deps."""
import sys, os, json, math, wave, zlib, struct, base64

import numpy as np


def read_wav(path):
    w = wave.open(path, 'rb')
    sr = w.getframerate()
    ch = w.getnchannels()
    sw = w.getsampwidth()
    n = w.getnframes()
    raw = w.readframes(n)
    w.close()
    if sw == 2:
        x = np.frombuffer(raw, dtype='<i2').astype(np.float64) / 32768.0
    elif sw == 4:
        x = np.frombuffer(raw, dtype='<i4').astype(np.float64) / 2147483648.0
    elif sw == 1:
        x = (np.frombuffer(raw, dtype=np.uint8).astype(np.float64) - 128.0) / 128.0
    else:
        raise ValueError('unsupported sampwidth %d' % sw)
    if ch > 1:
        x = x.reshape(-1, ch).mean(axis=1)
    return sr, x, ch, sw


def stft_mag(x, n_fft=2048, hop=512, win='hann'):
    if win == 'hann':
        w = np.hanning(n_fft)
    elif win == 'hamming':
        w = np.hamming(n_fft)
    else:
        w = np.ones(n_fft)
    n_frames = 1 + (len(x) - n_fft) // hop if len(x) >= n_fft else 0
    if n_frames <= 0:
        x = np.pad(x, (0, n_fft - len(x)))
        n_frames = 1
    idx = np.arange(n_fft)[None, :] + hop * np.arange(n_frames)[:, None]
    frames = x[idx] * w[None, :]
    mag = np.abs(np.fft.rfft(frames, axis=1)) / (w.sum() / 2.0)
    return mag, n_frames


def to_db(mag, floor=-120.0):
    db = 20.0 * np.log10(np.maximum(mag, 1e-12))
    return np.maximum(db, floor)


def png_encode(rgb):
    """rgb: HxWx3 uint8 -> PNG bytes (pure python)."""
    h, w, _ = rgb.shape
    raw = b''.join(b'\x00' + rgb[y].tobytes() for y in range(h))

    def chunk(tag, data):
        c = tag + data
        return struct.pack('>I', len(data)) + c + struct.pack('>I', zlib.crc32(c) & 0xffffffff)

    return (b'\x89PNG\r\n\x1a\n' +
            chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(raw, 6)) +
            chunk(b'IEND', b''))


def colormap(v):
    """v in [0,1] -> rgb uint8 (approximate magma)."""
    v = np.clip(v, 0.0, 1.0)
    # piecewise linear stops (magma-like)
    stops = np.array([
        [0.0, 0.0, 4.0], [28, 16, 68], [79, 18, 123], [129, 37, 129],
        [181, 54, 122], [229, 80, 100], [251, 135, 97], [254, 194, 135], [252, 253, 191]
    ]) / 255.0
    n = len(stops) - 1
    pos = v * n
    i = np.clip(np.floor(pos).astype(int), 0, n - 1)
    f = (pos - i)[..., None]
    c = stops[i] * (1 - f) + stops[i + 1] * f
    return (c * 255.0).astype(np.uint8)


def spectrogram_svg(x, sr, out_svg, title, fmin=0.0, fmax=None, n_fft=2048, hop=512,
                    db_floor=-100.0, db_ceil=None, width=1000, height=460, logf=False,
                    window='hann', t0=0.0, t1=None):
    if t1 is not None:
        x = x[int(t0 * sr):int(t1 * sr)]
        t0_abs = t0
    else:
        t0_abs = 0.0
    if fmax is None:
        fmax = sr / 2.0
    mag, n_frames = stft_mag(x, n_fft, hop, window)
    db = to_db(mag, floor=-160.0)
    if db_ceil is None:
        db_ceil = float(db.max())
    freqs = np.fft.rfftfreq(n_fft, 1.0 / sr)
    times = t0_abs + (np.arange(n_frames) * hop + n_fft / 2.0) / sr
    # map pixels
    W = width
    H = int(height)
    img = np.zeros((H, W, 3), dtype=np.uint8)
    if logf:
        fmin_eff = max(fmin, 20.0)
        f_edges = np.geomspace(fmin_eff, fmax, H + 1)
    else:
        f_edges = np.linspace(fmin, fmax, H + 1)
    # global time extent
    tt = times
    t_edges = np.linspace(tt[0], max(tt[-1], tt[0] + 1e-6), W + 1)
    frame_idx = np.clip(np.searchsorted(tt, (t_edges[:-1] + t_edges[1:]) / 2), 0, n_frames - 1)
    freq_idx_lo = np.searchsorted(freqs, f_edges[:-1])
    freq_idx_hi = np.maximum(np.searchsorted(freqs, f_edges[1:]), freq_idx_lo + 1)
    freq_idx_hi = np.clip(freq_idx_hi, 0, len(freqs))
    freq_idx_lo = np.clip(freq_idx_lo, 0, len(freqs) - 1)
    # build per-row representative (max within row band for visibility of tonal lines)
    for row in range(H):
        lo, hi = freq_idx_lo[row], freq_idx_hi[row]
        if hi <= lo:
            hi = min(lo + 1, db.shape[1])
        band = db[:, lo:hi].max(axis=1)
        vals = band[frame_idx]
        v = (vals - db_floor) / max(db_ceil - db_floor, 1e-6)
        img[H - 1 - row, :, :] = colormap(v)
    png = png_encode(img)
    b64 = base64.b64encode(png).decode('ascii')
    ml, mr, mt, mb = 70, 20, 42, 50
    IW, IH = W, H
    SW, SH = IW + ml + mr, IH + mt + mb
    # ticks
    def fx(v):
        if logf:
            fmin_eff = max(fmin, 20.0)
            return ml + (math.log(max(v, fmin_eff) / fmin_eff) / math.log(fmax / fmin_eff)) * IW
        return ml + ((v - fmin) / (fmax - fmin)) * IW

    def fy(v):
        if logf:
            fmin_eff = max(fmin, 20.0)
            return mt + IH - (math.log(max(v, fmin_eff) / fmin_eff) / math.log(fmax / fmin_eff)) * IH
        return mt + IH - ((v - fmin) / (fmax - fmin)) * IH

    parts = []
    parts.append(f'<svg xmlns="http://www.w3.org/2000/svg" width="{SW}" height="{SH}" viewBox="0 0 {SW} {SH}" font-family="Arial, sans-serif" font-size="11">')
    parts.append(f'<rect x="0" y="0" width="{SW}" height="{SH}" fill="white"/>')
    parts.append(f'<text x="{ml}" y="20" font-size="14" font-weight="bold">{title}</text>')
    parts.append(f'<image x="{ml}" y="{mt}" width="{IW}" height="{IH}" image-rendering="pixelated" href="data:image/png;base64,{b64}"/>')
    # frequency ticks
    if logf:
        fmin_eff = max(fmin, 20.0)
        cand = [20, 30, 50, 100, 150, 200, 300, 500, 800, 1000, 2000, 3000, 5000, 8000, 10000, 16000, 20000]
        ticks = [f for f in cand if fmin_eff <= f <= fmax]
    else:
        step = 500 if fmax <= 4000 else (1000 if fmax <= 12000 else 2000)
        ticks = list(range(int(fmin), int(fmax) + 1, step))
    for f in ticks:
        y = fy(f)
        parts.append(f'<line x1="{ml-4}" y1="{y:.1f}" x2="{ml}" y2="{y:.1f}" stroke="black"/>')
        parts.append(f'<text x="{ml-8}" y="{y+4:.1f}" text-anchor="end">{f}</text>')
    parts.append(f'<text x="16" y="{mt+IH/2}" transform="rotate(-90 16 {mt+IH/2})" text-anchor="middle">Частота, Гц</text>')
    # time ticks
    dur = tt[-1] - tt[0]
    n_ticks = 8
    for k in range(n_ticks + 1):
        t = tt[0] + dur * k / n_ticks
        px = ml + (k / n_ticks) * IW
        parts.append(f'<line x1="{px:.1f}" y1="{mt+IH}" x2="{px:.1f}" y2="{mt+IH+4}" stroke="black"/>')
        parts.append(f'<text x="{px:.1f}" y="{mt+IH+18}" text-anchor="middle">{t:.2f}</text>')
    parts.append(f'<text x="{ml+IW/2}" y="{SH-12}" text-anchor="middle">Время, с</text>')
    # colorbar (dB rel to full scale)
    cbx = ml + IW + 6
    cbw = 10
    for y in range(IH):
        v = 1.0 - y / max(IH - 1, 1)
        c = colormap(np.array([v]))[0]
        parts.append(f'<rect x="{cbx}" y="{mt+y}" width="{cbw}" height="1" fill="rgb({c[0]},{c[1]},{c[2]})"/>')
    parts.append(f'<text x="{cbx+cbw+4}" y="{mt+8}" font-size="9">{db_ceil:.0f} dBFS</text>')
    parts.append(f'<text x="{cbx+cbw+4}" y="{mt+IH}" font-size="9">{db_floor:.0f}</text>')
    parts.append(f'<text x="{ml}" y="{SH-2}" font-size="9" fill="#555">STFT n_fft={n_fft}, hop={hop}, окно {window}, fs={sr} Гц, канал=моно (среднее)</text>')
    parts.append('</svg>')
    with open(out_svg, 'w', encoding='utf-8') as f:
        f.write('\n'.join(parts))
    return dict(sr=sr, duration=len(x) / sr, n_frames=n_frames, n_fft=n_fft, hop=hop,
                freq_res_hz=sr / n_fft, time_res_s=hop / sr, win=window)


def find_peaks(x, sr, fmax=12000.0, top=12, min_sep_hz=20.0, n_fft=None):
    n = len(x)
    if n_fft is None:
        n_fft = 1
        while n_fft < n:
            n_fft <<= 1
    X = np.abs(np.fft.rfft(x * np.hanning(n), n=n_fft)) / (np.hanning(n).sum() / 2.0)
    f = np.fft.rfftfreq(n_fft, 1.0 / sr)
    X[f > fmax] = 0.0
    peaks = []
    order = np.argsort(X)[::-1]
    for i in order:
        if X[i] <= 0:
            break
        if all(abs(f[i] - p[0]) >= min_sep_hz for p in peaks):
            peaks.append((float(f[i]), float(20 * np.log10(max(X[i], 1e-12)))))
        if len(peaks) >= top:
            break
    return peaks, X, f


if __name__ == '__main__':
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument('--wav')
    ap.add_argument('--out')
    ap.add_argument('--title', default='')
    ap.add_argument('--fmax', type=float, default=12000.0)
    ap.add_argument('--fmin', type=float, default=0.0)
    ap.add_argument('--nfft', type=int, default=2048)
    ap.add_argument('--hop', type=int, default=512)
    ap.add_argument('--logf', action='store_true')
    ap.add_argument('--dbfloor', type=float, default=-100.0)
    a = ap.parse_args()
    sr, x, ch, sw = read_wav(a.wav)
    if a.out:
        print(json.dumps(spectrogram_svg(x, sr, a.out, a.title or os.path.basename(a.wav),
                                         fmin=a.fmin, fmax=a.fmax, n_fft=a.nfft, hop=a.hop,
                                         db_floor=a.dbfloor, logf=a.logf), ensure_ascii=False))
    else:
        print(json.dumps(dict(sr=sr, ch=ch, sampwidth=sw, dur=len(x) / sr, rms=float(np.sqrt(np.mean(x * x))))))
