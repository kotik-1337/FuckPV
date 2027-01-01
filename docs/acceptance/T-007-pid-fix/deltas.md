# T-007-pid-fix — дельты профилей (baseline -> кандидат v2.4)

Кандидаты offline (multi-window v2.4), не подтверждены SITL-улучшением на обоих сценариях; интеграция — T-002-pid-fix.

| Дрон | Параметр | Baseline | Кандидат | Δ |
|---|---|---:|---:|---:|
| drone_3_cinewhoop | `d_min[1]` | 58.0 | 60.9 | +2.9 |
| drone_3_cinewhoop | `pid_d[0]` | 64.0 | 54.4 | -9.6 |
| drone_3_cinewhoop | `pid_d[1]` | 70.0 | 59.5 | -10.5 |
| drone_3_cinewhoop | `pid_i[2]` | 14.0 | 12.6 | -1.4 |
| drone_3_cinewhoop | `pid_p[1]` | 48.0 | 55.2 | +7.2 |
| drone_3_cinewhoop | `pid_p[2]` | 74.0 | 62.9 | -11.1 |
| drone_5_freestyle | `anti_gravity_gain` | 60.0 | 51.0 | -9.0 |
| drone_5_freestyle | `d_min[1]` | 46.0 | 51.75 | +5.75 |
| drone_5_freestyle | `pid_d[0]` | 50.0 | 42.5 | -7.5 |
| drone_5_freestyle | `pid_d[1]` | 56.0 | 64.4 | +8.4 |
| drone_5_freestyle | `pid_i[1]` | 70.0 | 63.0 | -7.0 |
| drone_5_freestyle | `pid_i[2]` | 16.0 | 14.4 | -1.6 |
| drone_5_freestyle | `pid_p[0]` | 36.0 | 41.4 | +5.4 |
| drone_5_freestyle | `tpa_rate_pct` | 24.0 | 23.0 | -1.0 |
| drone_7_longrange | `d_min[1]` | 42.0 | 47.25 | +5.25 |
| drone_7_longrange | `pid_d[0]` | 48.0 | 55.2 | +7.2 |
| drone_7_longrange | `pid_d[2]` | 54.0 | 62.1 | +8.1 |
| drone_7_longrange | `pid_ff[0]` | 130.0 | 110.5 | -19.5 |
| drone_7_longrange | `pid_ff[2]` | 136.0 | 156.4 | +20.4 |
| drone_7_longrange | `pid_i[2]` | 18.0 | 16.2 | -1.8 |
| drone_7_longrange | `pid_p[0]` | 50.0 | 46.25 | -3.75 |
| drone_7_longrange | `pid_p[1]` | 52.0 | 59.8 | +7.8 |
| drone_5_racing | `anti_gravity_gain` | 55.0 | 63.25 | +8.25 |
| drone_5_racing | `dterm_lpf1_max_hz` | 150.0 | 142.5 | -7.5 |
| drone_5_racing | `pid_i[2]` | 14.0 | 12.6 | -1.4 |
| drone_5_racing | `pid_p[0]` | 34.0 | 39.1 | +5.1 |
| drone_7_racing | `d_min[1]` | 46.0 | 47.15 | +1.15 |
| drone_7_racing | `pid_d[2]` | 54.0 | 62.1 | +8.1 |
| drone_7_racing | `pid_ff[2]` | 136.0 | 115.6 | -20.4 |
| drone_7_racing | `pid_i[1]` | 82.0 | 73.8 | -8.2 |
| drone_7_racing | `pid_p[1]` | 49.0 | 41.65 | -7.35 |
