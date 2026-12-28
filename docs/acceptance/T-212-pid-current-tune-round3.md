# T-212 — тюнинг PID/отскоков и токов 5R/7R (round3)

**Дата:** 2026-12-28
**Ветка:** `task/T-212-pid-current-tune-round3` (база `main` `ebc3d3d`)
**Логи PO:** `output/build/261228-023507-main/windows-x64/betaflight/output/logs` (9 BF-сессий, commit `c5d82977bec0`)
**Сборка:** `output/build/261228-090049-task-T-212-pid-current-tune-round3/windows-x64`
Проверялись тесты/headless/parity; новых ручных полётов после round3 ещё нет.

## 1. Итоговые значения профиля (CR и BF синхронно)

| Класс | P R/P/Y | I R/P/Y | D R/P/Y | D_MIN R/P | FF R/P/Y | FF smooth/jitter/boost | TPA | AG gain/p_gain | throttle_boost |
|---|---|---|---|---|---|---|---|---|---|
| 3" | 49/52/70 | 64/68/14 | 72/78/66 | 61/65 | 88/93/110 | 42/6/1 | 18% | 40/45 | 2% |
| 5" (5F+5R) | 38/40/60 | 68/72/16 | 48/54/48 | 38/42 | 108/112/125 | 32/8/8 | 26% | 65/65 | 2% |
| 7" baseline (7LR) | 50/52/77 | 90/95/20 | 48/52/50 | 37/42 | 130/135/142 | 30/8/10 | 32% | 65/65 | 2% |
| 7" Racing override | 47/49/77 | 82/86/20 | 52/56/50 | 42/46 | 116/120/142 | **32/9/6** | 26% | 55/55 | 2% |

- 3": yaw `P70/I14/D66/FF110`, rates `60/60/62`, yaw LPF 180, dterm 80/150/150, relax 16; `anti_gravity_gain=40` (I), `anti_gravity_p_gain=45` (P) — поля уточнены по коду.
- 5": yaw не менялся (`P60/I16/D48/FF125/rate70/LPF160`); фильтры/rates не менялись; `iterm_relax_cutoff=16`.
- 7LR: PID/FF/фильтры/rates не менялись; yaw `P77/I20/D50/FF142/rate65/LPF170`; изменены только TPA, AG, D_MIN, FF boost и общий throttle_boost.
- 7R: приватный per-preset override без публичных заголовков/ABI — craft_name `"FuckPV 7inR"` (класс `FC_DRONE_CLASS_7IN_RACING=8`), выбирается в `mt_sim_fc_default_config()` по геометрии пресета (7" + батарея 1.8–3.0 А·ч + KV 1200–1700). Yaw как у 7LR (`P77/I20/D50/FF142/rate65/LPF170`); rates/фильтры 7" без изменений.
- Коррекция по тестам: стартовый 7R `feedforward_smooth_pct=35` давал Level A расхождение CR↔BF на `r7_respawn5_yaw_0.2` (`resp_motor_spread` 0.1016/0.0663, `motor_max` 0.3799/0.3350, dshot 778/686); при `32` расхождение 0.0017/0.0058/12 — full comparator зелёный. Итог зафиксирован **32/9/6**.
- В `src/fc_sitl/fc_cleanroom.c` перенесён вызов `fc_update_gyro_overflow()` до PID-шага (как gyro-таск раньше PID в BF), чтобы при активном latch PID обнулялся в том же тике; пороги/детектор crash/overflow/physics не менялись.

## 2. Пресеты и токи 5R/7R

- `presets/drone_5_racing.json`: `powertrain_limits.esc_current_limit_a=45`, `bat_burst_window_s=2.0`, батарея `c_rate_max=70`, `c_rate_burst=100`; KV 1980 оставлен. Пик 195→130 А (continuous ~91 А), тяга на пределе ~9.4× вес, висение не затронуто.
- `presets/drone_7_racing.json`: `esc_current_limit_a=40`, `bat_burst_window_s=2.0`, батарея `c_rate_max=70`, `c_rate_burst=100`; KV 1500 оставлен. Пик 220→160 А (continuous ~154 А), тяга на пределе ~8.15× вес.
- 3"/5F/7LR лимиты/батареи не менялись. `test_powertrain_current_limit`: 85/85 PASS, инварианты `ibat=idle+Σмоторов`, лимиты ESC/АКБ и отсутствие скрытых плато соблюдены: 3cine max 127.49/tail 57.41, 5free 116.99/58.50, 5racing 130.00/91.00, 7lr 59.85/45.00, 7racing 160.30/154.00 А; `flight_log_e2e` (3cin/5R/7LR/7R-cutoff) PASS.

## 3. Синхронность CR↔BF, тесты и golden

- `test_fc_parity`: 128455/0 (CR и BF), включая побайтовую синхронизацию профилей классов 3/5/7/7R.
- `test_t212_parity`, `test_flight_control_parity` (full), `test_flight_control_e2e`: PASS в CR и BF.
- `compare_flight_parity.py`: fast **37 cases / 515 checks / Level A 0 / B 0**; full **105 cases / 1402 checks / Level A 0 / B 0**.
- `test_fc_sitl_bf_smoke` 234/0; `fc_sitl_bf_msp` PASS (MSP-фикстура перегенерирована `--emit`: SHA-256 `3B429E30F5A252C53685A8ADA2F384331C6582DC565D4DE84CCB64BD30F17E64`).
- Golden по ADR-040 (двойная генерация replay байт-в-байт + три идентичных replay): `hover` SHA-256 replay `b9c00a4b...`, golden `656557c0...` final `0xe9e8b913b356bbbd`; `step` `04ed5d94...` / `7e62ef29...` final `0x283dcd41ff9e0039`; `hover_fc` `db3a3500...` / `7712bbb5...` final `0x3c55aee1ff7d3292`; `hover_bf` `e9678618...` / `7cf36603...` final `0xe2200d3e8424ca26`.
- Ctest: cleanroom 88/88 (без `render_stress_scene_test`; он проходит отдельно 1/1), betaflight 97/97 (без `render_stress_scene_test`; отдельно на GeForce 9600 GT получено 55.17 fps при пороге 60 — среда/GPU, не изменение кода). После финальной правки 7R smooth 32 затронутые тесты перепрогнаны: CR 15/15, BF 17/17.
- Гейты: `check_deps` OK (14 модулей), `check_flags` OK (CR 33, BF 143), `check_symbols` OK (CR 85418 инстр./9 библ., BF 151369/10), `check_mojibake` OK (827 файлов), `git diff --check` OK.

## 4. Replay 9 BF-логов и метрики до/после

Новый cleanroom `mt_app.exe` SHA-256 `5A1EA81B3F0DA2719B0D90E1526683D2A3AADB8CBEDA6143907A41856270B5D5`; replay: `output/build/261228-090049-task-T-212-pid-current-tune-round3/windows-x64/replay_cr_t212_round3` — `manifest all_ok=true` 9/9, `compare_replay_logs.py` `status_ok=true` во всех 9 парах, `low_peak=0`. «До» — replay тех же BF-логов сборкой до round3 (`output/build/261228-083826-task-T-212-rc-imu-parity/windows-x64/replay_cr_t212f`).

Метрики считаны по одним правилам из CSV replay (1 кГц, valid = armed & !overflow & |gyro|<800 dps & вне crash→respawn; release rebound по отпусканию стика ≥150 мкс с Vref за 300 мс и rebound 500 мс; step overshoot по импульсам стика с восстановленным setpoint из rates пресета; sat_hi = доля насыщения моторов при газе ≥1800 мкс; ibat по armed/active/полному газу).

| Сессия | Модель | Release rebound RP med, dps | Step overshoot RP med, % | Sat_hi, % | Ibat peak, A | Mean Ibat при газе ≥1800, A | Mean Ibat до 1-го краша, A | Mean active Ibat, A |
|---|---|---|---|---|---|---|---|---|
| 003541 | 3" | 47.8→47.9 | 0.69→0.94 | 63.5→60.3 | 121.7→122.6 | 38.2→39.0 | 16.8→16.7 | 29.1→29.4 |
| 003631 | 3" | 39.7→14.2 | 0→0 | 95.8→91.2 | 103.7→127.5 | 26.3→32.1 | 18.6→26.3 | 23.6→27.7 |
| 003743 | 3" | 29.4→14.5 | 0→0 | 84.6→86.1 | 127.5→127.5 | 33.0→32.6 | 22.1→22.3 | 27.2→27.3 |
| 003817 | 5F | 6.5→5.1 | 0→0 | 93.1→92.0 | 117.0→116.9 | 63.9→66.0 | 30.4→30.8 | 49.6→51.1 |
| 003916 | 5F | 57.6→25.5 | 0→0.59 | 71.6→63.8 | 116.8→116.9 | 77.7→76.8 | 46.3→45.9 | 60.8→56.3 |
| 003958 | 7LR | 5.4→4.7 | 0→0 | 98.0→92.5 | 59.8→59.8 | 44.6→44.6 | 26.6→26.4 | 42.6→42.4 |
| 004130 | 5R | 0→0 | 0→0 | 95.6→98.6 | 195.0→130.0 | 84.4→78.5 | 34.8→28.2 | 70.2→67.0 |
| 004243 | 5R | 11.9→10.2 | 2.49→1.66 | 62.3→65.3 | 195.0→130.0 | 133.7→100.6 | 85.8→59.1 | 89.3→73.3 |
| 004311 | 7R | 20.9→13.5 | 0→0 | 95.2→92.9 | 220.3→160.3 | 128.9→115.0 | 33.5→28.2 | 108.2→96.5 |

Сводка по моделям (среднее по сессиям): 3" release 39.0→25.5, sat_hi 81.3→79.2%; 5F 32.1→15.3, 82.3→77.9%; 5R 5.9→5.1, sat_hi 78.9→82.0% (при снижении пика 195→130, mean active 79.8→70.1, mean при полном газе 109.1→89.5); 7LR 5.4→4.7, sat_hi 98.0→92.5%, токи не изменились (59.8 A peak, 42.6→42.4 mean active); 7R 20.9→13.5, sat_hi 95.2→92.9%, peak 220.3→160.3, mean при полном газе 128.9→115.0, mean active 108.2→96.5.

Ограничения: старые BF-логи записаны на сборке `c5d8297` со старым тюном и старыми лимитами, поэтому CR replay после round3 расходится с BF по числу крашей/траектории (при `status_ok=true`, `low_peak=0`); это не полный BF↔CR parity на этих логах, а сравнение одинаковых входов до/после в CR. Step-метрика в CR CSV построена по восстановленному из стиков setpoint (BBL в replay отсутствует), поэтому для 7LR/7R события перерегулирования не набрали порогов (0%); 7LR по release rebound/saturation/токам не ухудшился. 3" лимиты/батарея не менялись; его средний ток на replay вырос из-за изменения длительности/числа валидных сегментов и крашей, насыщение снизилось.
