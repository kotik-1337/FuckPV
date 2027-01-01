#!/usr/bin/env python3
"""Compute audio parameters for the 5 drone presets from repo JSON + physics model.

Hover RPM is estimated with the preset's C_T(J) polynomial and momentum-theory
inflow; values marked estimate in the report. Full-throttle RPM uses preset
notes where explicitly stated, otherwise a class estimate.
"""
import os, sys, json, math

import numpy as np


def find_repo_root(start):
    p = os.path.abspath(start)
    for _ in range(8):
        if os.path.exists(os.path.join(p, 'presets', 'drone_5_freestyle.json')):
            return p
        p = os.path.dirname(p)
    raise SystemExit('repo root not found')


def hover_rpm(mass_kg, D, ct_coeffs, rho=1.225):
    T_per = mass_kg * 9.80665 / 4.0
    A = math.pi * (D / 2.0) ** 2
    v_i = math.sqrt(T_per / (2.0 * rho * A))
    n = 200.0
    for _ in range(40):
        J = v_i / max(n * D, 1e-6)
        Jc = min(max(J, -0.6), 0.75)
        ct = ct_coeffs[0] + ct_coeffs[1] * Jc + ct_coeffs[2] * Jc * Jc
        if ct <= 1e-4:
            ct = 1e-4
        n = math.sqrt(T_per / (ct * rho * D ** 4))
        v_i = (0.5 * (math.sqrt(2.0 * T_per / (rho * A)) + 0.0))  # static inflow approx
    return n * 60.0, T_per


def main():
    root = find_repo_root(os.path.dirname(os.path.abspath(__file__)))
    files = [
        ('3_cinewhoop', 'presets/drone_3_cinewhoop.json', 47000.0, 'note ~47 тыс. об/мин (оценка класса)', True),
        ('5_freestyle', 'presets/drone_5_freestyle.json', 28050.0, 'note 28 050 об/мин (контрольная точка 6S/51466)', True),
        ('5_racing', 'presets/drone_5_racing.json', 31000.0, 'оценка: 1980KV vs 1750KV (×1.13) от 5F', False),
        ('7_longrange', 'presets/drone_7_longrange.json', 14000.0, 'note ~14 тыс. об/мин', True),
        ('7_racing', 'presets/drone_7_racing.json', 22000.0, 'оценка: 1500KV vs 1000KV, винт 7x4x3', False),
    ]
    out = {}
    for key, rel, rpm_full, rpm_full_src, full_verified in files:
        with open(os.path.join(root, rel), encoding='utf-8') as f:
            j = json.load(f)
        body = j['body']
        pt = j['powertrain']
        mass = body['dry_mass_kg'] + body['battery_mass_kg']
        prop = pt['prop'][0]
        motor = pt['motor'][0]
        esc = pt['esc'][0]
        D = prop['diameter_m']
        pitch = prop['pitch_m']
        blades = prop['blades']
        p = motor['pole_pairs']
        kv = motor['kv']
        cells = pt['battery']['cells_series']
        v_nom = 3.7 * cells
        rpm_h, T_per = hover_rpm(mass, D, prop['ct'])
        f_m_h = rpm_h / 60.0
        f_mp_h = f_m_h * p
        def row(rpm):
            fm = rpm / 60.0
            return dict(
                rpm=round(rpm, 0), f_m_hz=round(fm, 1),
                bpf_hz=round(fm * blades, 1),
                f_e_hz=round(fm * p, 1),
                f_comm_hz=round(6 * fm * p, 1),
                f_cog_hz=round(84 * fm, 1),
                tip_speed_m_s=round(math.pi * D * fm, 1),
                tip_mach=round(math.pi * D * fm / 343.0, 3),
                j_60ms=round(60.0 / max(fm * D, 1e-6), 2),
            )
        out[key] = dict(
            file=rel, name=j['name'], mass_kg=round(mass, 3),
            D_m=D, pitch_m=pitch, blades=blades, pole_pairs=p, kv=kv, cells=cells,
            v_nom=round(v_nom, 1), ct=prop['ct'], ct0=prop['ct'][0],
            thrust_hover_per_motor_n=round(T_per, 2),
            pwm_khz=esc['pwm_khz'], esc_timing=esc['timing'],
            hover=row(rpm_h),
            full=dict(row(rpm_full), rpm_source=rpm_full_src, rpm_verified=full_verified),
        )
    print(json.dumps(out, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    main()
