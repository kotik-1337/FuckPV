# T-008-pid-fix — pass 4: детерминированный SITL-поиск на race_ring

**Дата:** 2027-01-02  

**Ветка:** `task/T-008-pid-fix-tuning-pass4` (worktree `C:\Temp\fpv-wt-pid-T008`), PR #304, база `pid-fix` `944a25e`; SITL-оценщик — коммит `aed3a00`.  

**Статус:** SITL-поиск pass 4–6 выполнен на чистом детерминированном сценарии `race_ring` для всех 5 дронов. Для 3"/5F/5R/7LR получены `acceptable=True`-кандидаты без новых/выросших hard-fail; для 7R допустимого кандидата нет. **Полного PASS с нулём hard-fail нет**: у baseline остаются унаследованные `H2_iterm_near_limit` (и `H3_pidsum_near_limit` на 7R clean 1060); пороги не ослаблялись. Кандидаты — основа для T-002-pid-fix с обязательным сравнением/parity-тестом перед интеграцией.

**Ограничения:** сырые SITL-логи и 406-МБ build-копия в git не коммитятся; `src/fc_sitl/fc_parity*`, `presets/*`, golden/MSP-фикстуры, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, `main`/`pid-fix` не менялись. Пороги/`delta_improve=0.02`/`holdout_j_factor=1.0` не ослаблялись.


## 1. Сценарии и baseline

Уровень: `levels/race_ring/race_ring.mtlvl`; сценарии `autotest-axes` (1900 кадров) и `autotest-acro` (3000 кадров), окно 640×360, `--autotest --input synthetic --start-flight --no-save --vsync 0`. Все прогоны — с BBL-проверкой применённого профиля (`sitl_eval`): `all_bbl_matched=True`.

Подобранный газ: 3" — 1300, 5F — 1240, 5R — 1160, 7LR — 1200. Для 7R выбран чистый сценарий 1020 (overflow 0/0, краши 0/1; axes без hard-fail) и отдельный holdout `autotest-axes` 1160 (baseline J 4.400, `H2_iterm_near_limit`, overflow 0).

| Дрон | Газ | Baseline axes J / hard-fail | Baseline acro J / hard-fail | Overflow (axes/acro) |
|---|---:|---|---|---|
| drone_3_cinewhoop | 1300 | 4.4 / H2_iterm_near_limit | 6.013004 / нет | 0/0 |
| drone_5_freestyle | 1240 | 4.4 / H2_iterm_near_limit | 6.1 / H2_iterm_near_limit | 0/0 |
| drone_5_racing | 1160 | 4.4 / H2_iterm_near_limit | 6.1 / H2_iterm_near_limit | 0/0 |
| drone_7_longrange | 1200 | 5.1 / H2_iterm_near_limit | 5.91898 / H2_iterm_near_limit | 0/0 |
| drone_7_racing (clean 1020) | 1020 | 3.235192 / нет | 5.404757 / H2_iterm_near_limit | 0/0 |
| drone_7_racing (holdout axes 1160) | 1160 | 4.400 / H2_iterm_near_limit | — | 0 |

## 2. Лучшие допустимые кандидаты и SITL-метрики

| Дрон | Кандидат (дельта) | J axes base→cand | J acro base→cand | `acceptable` | Hard-fail (axes / acro) |
|---|---|---:|---:|---|---|
| drone_3_cinewhoop | `tpa_up2_dterm_down7p5` (TPA +2; `dterm_lpf1_max_hz` 150→139 (−7.5%)) | 4.4→4.390026 (+0.2267%) | 6.013004→5.570033 (+7.3669%) | **True** | axes: H2_iterm_near_limit(->0.510694); acro: нет |
| drone_5_freestyle | `i_down15_tpa_up1` (`pid_i` [66,70,16]→[56,60,14] (−15%); TPA 24→25 (+1)) | 4.4→4.3998 (+0.0045%) | 6.1→5.070879 (+16.8708%) | **True** | axes: H2_iterm_near_limit(->0.351469); acro: нет |
| drone_5_racing | `tpa_up2_dterm_down10` (TPA 22→24 (+2); `dterm_lpf1_max_hz` 150→135 (−10%)) | 4.4→4.34362 (+1.2814%) | 6.1→5.944458 (+2.5499%) | **True** | axes: H2_iterm_near_limit(->0.357308); acro: H2_iterm_near_limit(->0.187259) |
| drone_7_longrange | `i_down1` (`pid_i` [90,95,18]→[89,94,17] (−1%)) | 5.1→4.868066 (+4.5477%) | 5.91898→5.144577 (+13.0834%) | **True** | axes: H2_iterm_near_limit(->0.353068); acro: H2_iterm_near_limit(->0.050552) |

**3" — выбор:** лучший по среднему J — `tpa_up2_dterm_down7p5` (среднее +3.7968%); альтернатива `tpa_up2_dterm_down10` (TPA +2, `dterm_lpf1_max_hz` 150→135, −10%): axes 4.400→4.386754 (+0.3010%), acro 6.013004→5.989809 (+0.3857%), `acceptable=True`, hard-fail axes унаследованный `H2` (iterm 0.509782 против 0.512031 — улучшен), acro чисто; в `candidates/drone_3_cinewhoop.json` сохранён выбранный `tpa_up2_dterm_down7p5`.


**5F:** `i_down15_tpa_up1` — axes J остаётся неотрицательным (+0.0045%), acro +16.8708%; `H2` на acro устранён (iterm 0.184055→0.003553), на axes унаследованный `H2` улучшен (0.355099→0.351469).


### drone_3_cinewhoop — `tpa_up2_dterm_down7p5`

| Метрика | axes base→cand | acro base→cand |
|---|---:|---:|
| `tracking_rms_dps` | 31.621744→31.611937 | 294.907→294.896 |
| `rebound_ratio_pct` | 0→0 | 62.10925→57.2363 |
| `settle_ms` | 1615→1615 | 1999→1999 |
| `step_os_pct` | 0→0 | 0→0 |
| `iterm_near_frac` | 0.512031→0.510694 | 0.001824→0.001128 |
| `pidsum_near_frac` | 0→0 | 0.308279→0.308152 |
| `overflow_rows` | 0→0 | 0→0 |
| `current_peak_a` | 20.52→20.5 | 47.14→47 |
| `sag_p99_v` | 0.432→0.432 | 0.8176→0.8176 |
| `noise_hf_rms_dps` | 0.442302→0.438487 | 0.175144→0.181126 |

- `acceptable=True`, `all_bbl_matched=True`; профиль: `candidates/drone_3_cinewhoop.json`.


### drone_5_freestyle — `i_down15_tpa_up1`

| Метрика | axes base→cand | acro base→cand |
|---|---:|---:|
| `tracking_rms_dps` | 34.23699→34.230008 | 326.274→327.372 |
| `rebound_ratio_pct` | 0→0 | 54.3102→52.05815 |
| `settle_ms` | 1664.5→1664.5 | 1999→1999 |
| `step_os_pct` | 0→0 | 0→0 |
| `iterm_near_frac` | 0.355099→0.351469 | 0.184055→0.003553 |
| `pidsum_near_frac` | 0→0 | 0.285844→0.285017 |
| `overflow_rows` | 0→0 | 0→0 |
| `current_peak_a` | 58.49→58.48 | 94.7→95.43 |
| `sag_p99_v` | 0.848→0.85 | 1.2308→1.230368 |
| `noise_hf_rms_dps` | 0.582019→0.589627 | 0.202639→0.198097 |

- `acceptable=True`, `all_bbl_matched=True`; профиль: `candidates/drone_5_freestyle.json`.


### drone_5_racing — `tpa_up2_dterm_down10`

| Метрика | axes base→cand | acro base→cand |
|---|---:|---:|
| `tracking_rms_dps` | 34.524833→34.507243 | 328.414→328.411 |
| `rebound_ratio_pct` | 0→0 | 58.1001→49.67925 |
| `settle_ms` | 1664→1664 | 1999→1999 |
| `step_os_pct` | 0→0 | 0→0 |
| `iterm_near_frac` | 0.390614→0.357308 | 0.187264→0.187259 |
| `pidsum_near_frac` | 0→0 | 0.288359→0.2884 |
| `overflow_rows` | 0→0 | 0→0 |
| `current_peak_a` | 53.92→53.78 | 95.43→95.27 |
| `sag_p99_v` | 0.792→0.79 | 1.253→1.253 |
| `noise_hf_rms_dps` | 0.625822→0.655789 | 0.211881→0.209259 |

- `acceptable=True`, `all_bbl_matched=True`; профиль: `candidates/drone_5_racing.json`.


### drone_7_longrange — `i_down1`

| Метрика | axes base→cand | acro base→cand |
|---|---:|---:|
| `tracking_rms_dps` | 31.073909→31.056036 | 284.579→284.57 |
| `rebound_ratio_pct` | 0→0 | 60.31165→56.4523 |
| `settle_ms` | 1590→1590 | 1999→1999 |
| `step_os_pct` | 0→0 | 0→0 |
| `iterm_near_frac` | 0.353334→0.353068 | 0.189563→0.050552 |
| `pidsum_near_frac` | 0.001555→0.001479 | 0.305125→0.304993 |
| `overflow_rows` | 0→0 | 0→0 |
| `current_peak_a` | 52.02→44.52 | 59.83→59.84 |
| `sag_p99_v` | 3.17→3.13 | 4.17→4.16 |
| `noise_hf_rms_dps` | 0.371059→0.361856 | 0.14828→0.155202 |

- `acceptable=True`, `all_bbl_matched=True`; профиль: `candidates/drone_7_longrange.json`.


## 3. 7R racing — допустимого кандидата нет

Проверено: pass 6 — 30 кандидатов на clean 1020 + 30 на holdout axes 1160; pass 5 — 28 на clean 1060 + 28 на holdout axes 1160; pass 4 — 26 на clean 1160. Итого 84 конфигурации / 226 сценарных прогонов (с учётом holdout), все с BBL-проверкой. Допустимого (`acceptable=True` на clean-паре) кандидата нет.

| Этап | Кандидат | J axes | J acro | accept | Основные блокеры |
|---|---|---:|---:|---|---|
| pass 5 clean 1060 | `ff_down2_i_down2` | -0.2835% | +16.2835% | False | axes: H2_iterm_near_limit, H3_pidsum_near_limit; acro: H2_iterm_near_limit |
| pass 5 holdout 1160 | `ff_down3_i_down1` | +1.0424% | — | True | axes: H2_iterm_near_limit; acro: — |
| pass 6 clean 1020 | `i_down2` | +1.3981% | -0.3802% | False | axes: —; acro: H1_overflow, H1_overflow_rate, H2_iterm_near_limit, H8_peak_growth |
| pass 6 holdout 1160 (i_down2) | `i_down2` | +1.3939% | — | False | axes: H2_iterm_near_limit; acro: — |
| pass 6 holdout 1160 (i_down1_d_down1) | `i_down1_d_down1` | +2.1979% | — | False | axes: H2_iterm_near_limit, H9_tracking_corr; acro: — |

Ключевые блокеры 7R: на clean 1060 baseline `H3_pidsum_near_limit` 0.001845→0.001919 (лимит 0.001) у `ff_down2_i_down2`/`i_down2`; на clean 1020 у `i_down2` acro overflow 0→50 (`H1_overflow`, `H1_overflow_rate`), а также `H2` и `H8_peak_growth` 1255.46→1323.703; на holdout axes 1160 лучший сырой `i_down1_d_down1` (+2.1979%) отклонён из-за `H9_tracking_corr` (0.06243→0.026529) и ухудшения `H2` (0.357822→0.362081); `i_down2` (+1.3939%) — `H2` 0.357822→0.360732. Pass 5 holdout `ff_down3_i_down1` был `acceptable=True` (+1.0424%), но clean-пара у него rejected (axes −0.6796%, acro +1.6087%, `H3` 0.001993 + `H9_tracking_corr` axes, `H8_new_peak` acro). В `candidates/drone_7_racing.json` сохранён baseline без изменений с пометкой `status: unconfirmed/no acceptable`.


## 4. Ограничения PASS и передача в T-002

- Полного PASS с нулём hard-fail нет: baseline имеет унаследованный `H2_iterm_near_limit` (3" axes; 5F axes+acro; 5R axes+acro; 7LR axes+acro; 7R acro clean) и `H3_pidsum_near_limit` (7R clean 1060). `acceptable=True` означает отсутствие новых/выросших hard-fail по `_fails_acceptable`, а не нулевой hard-fail. Пороги не ослаблялись.

- Кандидаты являются входом для T-002-pid-fix; перед любой интеграцией обязательно сравнение/parity-тест (включая A-001: `r5_step_yaw_0.4` settle ≤560 мс) и проверка на реальных логах/повторном SITL. В `presets/*`, `src/fc_sitl/fc_parity*`, golden/MSP ничего не менялось.

- 3" и 5R не достигли целевого улучшения axes ≥2% (3" +0.23%, 5R +1.28%); 5F имеет минимальный неотрицательный axes (+0.0045%) при сильном acro (+16.87%); 7LR — лучший результат (+4.55% axes, +13.08% acro); 7R — допустимого кандидата нет.


## 5. Артефакты, воспроизводимость и проверки

- Отчёт: `docs/acceptance/T-008-pid-fix.md`; артефакты: `docs/acceptance/T-008-pid-fix/{summary.json,sitl_results.json,deltas.json,deltas.md,candidates/<drone>.json}`.

- SITL: `sitl_eval` `pid_sitl_eval_v1.0`, build `01802dea1bbe` в temp; `mt_app.exe --start-flight --autotest --input synthetic --scenario autotest-axes|autotest-acro --throttle-us <gas> --level levels/race_ring/race_ring.mtlvl --preset ... --flight-log=... --data-dir <clean temp>`; baseline и candidate на одинаковых сценариях, BBL-сверка обязательна. Сырые логи/build не в git; временные результаты поиска — вне репозитория.

- Проверки: `python tests/tooling/test_pid_tuning.py --repo-root . --tool tools/pid_tune.py` → `PID_TUNING_TEST checks=195 fails=0`; `python scripts/check_mojibake.py --root .` → OK; `git diff --check` → OK.

- Обновлены `docs/handoff/pid_tuning.md` и `docs/perf/pid_tuning.md` (T-008).
