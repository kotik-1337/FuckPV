# T-225-pid-fix — дельты профилей (baseline → кандидат)

Кандидаты не подтверждены повторным полётом (вердикты `inconclusive`); интеграция — T-002-pid-fix.

| Дрон | Параметр | Baseline | Кандидат | Δ |
|---|---|---:|---:|---:|
| drone_3_cinewhoop | `d_min[1]` | 58.0 | 56.55 | -1.45 |
| drone_3_cinewhoop | `pid_d[1]` | 70.0 | 59.5 | -10.5 |
| drone_3_cinewhoop | `pid_i[1]` | 64.0 | 70.4 | +6.4 |
| drone_3_cinewhoop | `pid_i[2]` | 14.0 | 12.6 | -1.4 |
| drone_3_cinewhoop | `pid_p[0]` | 45.0 | 51.75 | +6.75 |
| drone_3_cinewhoop | `pid_p[1]` | 48.0 | 55.2 | +7.2 |
| drone_5_freestyle | `anti_gravity_gain` | 60.0 | 51.0 | -9.0 |
| drone_5_freestyle | `d_min[0]` | 42.0 | 46.2 | +4.2 |
| drone_5_freestyle | `pid_ff[0]` | 104.0 | 119.6 | +15.6 |
| drone_5_freestyle | `pid_i[0]` | 66.0 | 59.4 | -6.6 |
| drone_5_freestyle | `pid_p[0]` | 36.0 | 41.4 | +5.4 |
| drone_5_freestyle | `pid_p[1]` | 38.0 | 38.95 | +0.95 |
| drone_7_longrange | `anti_gravity_gain` | 65.0 | 55.25 | -9.75 |
| drone_7_longrange | `d_min[0]` | 37.0 | 36.075 | -0.925 |
| drone_7_longrange | `pid_ff[0]` | 130.0 | 110.5 | -19.5 |
| drone_7_longrange | `pid_i[0]` | 90.0 | 81.0 | -9.0 |
| drone_7_longrange | `pid_p[0]` | 50.0 | 57.5 | +7.5 |
| drone_7_longrange | `pid_p[1]` | 52.0 | 59.8 | +7.8 |
| drone_7_longrange | `tpa_rate_pct` | 32.0 | 32.5 | +0.5 |
| drone_5_racing | `anti_gravity_gain` | 55.0 | 63.25 | +8.25 |
| drone_5_racing | `dterm_lpf1_max_hz` | 150.0 | 135.0 | -15.0 |
| drone_5_racing | `gyro_lpf1_max_hz` | 500.0 | 400.0 | -100.0 |
| drone_5_racing | `pid_d[0]` | 56.0 | 47.6 | -8.4 |
| drone_5_racing | `pid_ff[0]` | 100.0 | 85.0 | -15.0 |
| drone_5_racing | `pid_i[0]` | 62.0 | 68.2 | +6.2 |
| drone_5_racing | `pid_p[0]` | 34.0 | 36.55 | +2.55 |
| drone_5_racing | `pid_p[1]` | 36.0 | 41.4 | +5.4 |
| drone_5_racing | `pid_p[2]` | 56.0 | 64.4 | +8.4 |
| drone_7_racing | `anti_gravity_gain` | 45.0 | 51.75 | +6.75 |
| drone_7_racing | `d_min[1]` | 46.0 | 42.55 | -3.45 |
| drone_7_racing | `pid_d[1]` | 60.0 | 51.0 | -9.0 |
| drone_7_racing | `pid_ff[0]` | 108.0 | 124.2 | +16.2 |
| drone_7_racing | `pid_ff[1]` | 112.0 | 128.8 | +16.8 |
| drone_7_racing | `pid_i[1]` | 82.0 | 90.2 | +8.2 |
| drone_7_racing | `pid_i[2]` | 18.0 | 16.2 | -1.8 |
| drone_7_racing | `pid_p[0]` | 47.0 | 48.175 | +1.175 |
| drone_7_racing | `pid_p[1]` | 49.0 | 56.35 | +7.35 |
