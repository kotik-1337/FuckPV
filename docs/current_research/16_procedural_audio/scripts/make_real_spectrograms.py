#!/usr/bin/env python3
"""Generate spectrogram SVG images for real recordings (research artifact).

Usage:
  python make_real_spectrograms.py <audio_dir> <out_dir>

<audio_dir> must contain WAV files downloaded from
  https://github.com/grigoriev-vladimir/drone-audio-dataset (clips_*.wav)
  https://github.com/saraalemadi/DroneAudioDataset (sara_*.wav)
Raw audio is NOT committed (large); only processed SVGs and measurements are.
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import audio_analyze as aa


def main():
    audio_dir = sys.argv[1]
    out_dir = sys.argv[2]
    os.makedirs(out_dir, exist_ok=True)
    jobs = [
        ('clips_no-prop_m1_motor_m1_no_prop_50pct_000.wav',
         'real_noprop_50pct.svg',
         'Реальная запись: BLDC N2830 1300KV без винта, 50% газа (стенд, смартфон)',
         dict(fmin=0, fmax=8000, n_fft=4096, hop=512, db_floor=-100, t0=0.4, t1=1.7)),
        ('clips_no-prop_m1_motor_m1_no_prop_80pct_000.wav',
         'real_noprop_80pct.svg',
         'Реальная запись: BLDC N2830 1300KV без винта, 80% газа',
         dict(fmin=0, fmax=8000, n_fft=4096, hop=512, db_floor=-100, t0=0.4, t1=1.7)),
        ('clips_prop_m1_motor_m1_prop_50pct_000.wav',
         'real_prop_50pct.svg',
         'Реальная запись: N2830 1300KV с винтом, 50% газа (BPF ~197 Гц, линия ~8 кГц)',
         dict(fmin=0, fmax=8000, n_fft=4096, hop=512, db_floor=-95, t0=0.5, t1=1.7)),
        ('clips_prop_m1_motor_m1_prop_50pct_000.wav',
         'real_prop_50pct_logf.svg',
         'Реальная запись: N2830 1300KV с винтом, 50% газа (лог. шкала частоты)',
         dict(fmin=40, fmax=16000, n_fft=4096, hop=512, db_floor=-95, t0=0.5, t1=1.7, logf=True)),
        ('clips_prop_m1_motor_m1_prop_60pct_000.wav',
         'real_prop_60pct.svg',
         'Реальная запись: N2830 1300KV с винтом, 60% газа (BPF ~241 Гц)',
         dict(fmin=0, fmax=8000, n_fft=4096, hop=512, db_floor=-90, t0=0.5, t1=1.7)),
        ('sara_Binary_Drone_Audio_yes_drone_B_S2_D1_067-bebop_000_.wav',
         'real_drone_bebop.svg',
         'Реальная запись: квадрокоптер DJI Bebop (DroneAudioDataset), 16 кГц',
         dict(fmin=0, fmax=8000, n_fft=2048, hop=256, db_floor=-100, t0=0.0, t1=None)),
    ]
    for fn, svg, title, kw in jobs:
        p = os.path.join(audio_dir, fn)
        if not os.path.exists(p):
            print('MISS', p)
            continue
        sr, x, ch, sw = aa.read_wav(p)
        meta = aa.spectrogram_svg(x, sr, os.path.join(out_dir, svg), title, **kw)
        print(svg, meta)


if __name__ == '__main__':
    main()
