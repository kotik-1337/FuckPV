# T-005-pid-fix — дельты профилей (baseline -> кандидат)

Кандидаты offline (multi-window v2.3), не подтверждены повторным полётом; интеграция — T-002-pid-fix.

| Дрон | Параметр | Baseline | Кандидат | Δ |
|---|---|---:|---:|---:|
| drone_3_cinewhoop | `pid_d[0]` | 64.0 | 54.4 | -9.6 |
| drone_3_cinewhoop | `pid_d[1]` | 70.0 | 59.5 | -10.5 |
| drone_3_cinewhoop | `pid_d[2]` | 60.0 | 69.0 | +9.0 |
| drone_3_cinewhoop | `pid_i[2]` | 14.0 | 12.6 | -1.4 |
| drone_3_cinewhoop | `pid_p[1]` | 48.0 | 55.2 | +7.2 |
| drone_3_cinewhoop | `tpa_rate_pct` | 28.0 | 32.0 | +4.0 |
| drone_5_freestyle | `d_min[0]` | 42.0 | 40.95 | -1.05 |
| drone_5_freestyle | `d_min[1]` | 46.0 | 47.15 | +1.15 |
| drone_5_freestyle | `pid_d[0]` | 50.0 | 42.5 | -7.5 |
| drone_5_freestyle | `pid_ff[1]` | 108.0 | 124.2 | +16.2 |
| drone_5_freestyle | `pid_p[0]` | 36.0 | 41.4 | +5.4 |
| drone_7_longrange | `anti_gravity_gain` | 65.0 | 55.25 | -9.75 |
| drone_7_longrange | `d_min[1]` | 42.0 | 45.15 | +3.15 |
| drone_7_longrange | `pid_d[2]` | 54.0 | 62.1 | +8.1 |
| drone_7_longrange | `pid_ff[0]` | 130.0 | 110.5 | -19.5 |
| drone_7_longrange | `pid_i[1]` | 95.0 | 85.5 | -9.5 |
| drone_7_longrange | `pid_i[2]` | 18.0 | 16.2 | -1.8 |
| drone_7_longrange | `pid_p[0]` | 50.0 | 42.5 | -7.5 |
| drone_7_longrange | `pid_p[1]` | 52.0 | 59.8 | +7.8 |
| drone_7_longrange | `tpa_rate_pct` | 32.0 | 31.5 | -0.5 |
| drone_5_racing | `pid_d[2]` | 58.0 | 49.3 | -8.7 |
| drone_5_racing | `pid_ff[2]` | 116.0 | 133.4 | +17.4 |
| drone_5_racing | `pid_i[2]` | 14.0 | 12.6 | -1.4 |
| drone_5_racing | `pid_p[1]` | 36.0 | 40.5 | +4.5 |
| drone_5_racing | `pid_p[2]` | 56.0 | 64.4 | +8.4 |
| drone_7_racing | `d_min[0]` | 42.0 | 40.95 | -1.05 |
| drone_7_racing | `d_min[1]` | 46.0 | 48.3 | +2.3 |
| drone_7_racing | `pid_d[1]` | 60.0 | 51.0 | -9.0 |
| drone_7_racing | `pid_d[2]` | 54.0 | 62.1 | +8.1 |
| drone_7_racing | `pid_ff[1]` | 112.0 | 128.8 | +16.8 |
| drone_7_racing | `pid_ff[2]` | 136.0 | 115.6 | -20.4 |
| drone_7_racing | `pid_i[2]` | 18.0 | 16.2 | -1.8 |
| drone_7_racing | `pid_p[0]` | 47.0 | 48.175 | +1.175 |
| drone_7_racing | `pid_p[1]` | 49.0 | 56.35 | +7.35 |
