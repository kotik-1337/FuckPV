# T-008-pid-fix — дельты профилей (baseline → candidate)

Кандидаты — offline/control-профили после SITL-поиска на `race_ring`;
полного PASS с нулём hard-fail нет (унаследованные baseline `H2_iterm_near_limit`/`H3`),
пороги не ослаблялись; кандидаты — основа для T-002 с обязательным parity-сравнением.

| Дрон | Параметр | Baseline | Кандидат | Δ |
|---|---|---:|---:|---:|
| drone_3_cinewhoop | `dterm_lpf1_max_hz` | 150 | 139 | -11 |
| drone_3_cinewhoop | `tpa_rate_pct` | 28 | 30 | 2 |
| drone_5_freestyle | `pid_i[0]` | 66 | 56 | -10 |
| drone_5_freestyle | `pid_i[1]` | 70 | 60 | -10 |
| drone_5_freestyle | `pid_i[2]` | 16 | 14 | -2 |
| drone_5_freestyle | `tpa_rate_pct` | 24 | 25 | 1 |
| drone_5_racing | `dterm_lpf1_max_hz` | 150 | 135 | -15 |
| drone_5_racing | `tpa_rate_pct` | 22 | 24 | 2 |
| drone_7_longrange | `pid_i[0]` | 90 | 89 | -1 |
| drone_7_longrange | `pid_i[1]` | 95 | 94 | -1 |
| drone_7_longrange | `pid_i[2]` | 18 | 17 | -1 |
| drone_7_racing | — (baseline без изменений) | — | — | — |

## SITL J/accepted

| Дрон | Кандидат | J axes base→cand, % | J acro base→cand, % | acceptable | hard-fail |
|---|---|---:|---:|---|---|
| drone_3_cinewhoop | `tpa_up2_dterm_down7p5` | 4.4→4.390026 (+0.2267%) | 6.013004→5.570033 (+7.3669%) | True | axes: H2_iterm_near_limit; acro: — |
| drone_5_freestyle | `i_down15_tpa_up1` | 4.4→4.3998 (+0.0045%) | 6.1→5.070879 (+16.8708%) | True | axes: H2_iterm_near_limit; acro: — |
| drone_5_racing | `tpa_up2_dterm_down10` | 4.4→4.34362 (+1.2814%) | 6.1→5.944458 (+2.5499%) | True | axes: H2_iterm_near_limit; acro: H2_iterm_near_limit |
| drone_7_longrange | `i_down1` | 5.1→4.868066 (+4.5477%) | 5.91898→5.144577 (+13.0834%) | True | axes: H2_iterm_near_limit; acro: H2_iterm_near_limit |
| drone_7_racing | нет допустимого | — | — | False | baseline без изменений; см. отчёт |
