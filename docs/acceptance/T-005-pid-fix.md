# T-005-pid-fix — доведение offline PID-тюнинга до подтверждённого результата, pass 2

**Дата:** 2027-01-01  
**Ветка:** `task/T-005-pid-fix-tuning-pass2` (worktree `C:\Temp\fpv-wt-pid-T005`), база `pid-fix` `21e7b51`  
**Задача:** T-005-pid-fix (pass 2; продолжение T-225-pid-fix и T-004-pid-fix)  
**Статус:** алгоритм/модель v2.3 обновлены (калибровка по train, multi-window validation, iterm_relax, FF-сглаживание, калибруемый ток); все 5 дронов перепрогнаны. **Ни один кандидат не получил PASS по P0–P5**: итоговые вердикты `inconclusive` (причины — ниже). Пороги PASS (`delta_improve=2 %`, `holdout_j_factor=1.0`, hard constraints) **не ослаблялись**; holdout в поиске/калибровке не использовался; `docs/STATUS.md`/`docs/ORCHESTRATOR_LOG.md` не менялись; профили `fc_parity.c`/`fc_parity_bf_defaults.h`/`presets/*`/golden/MSP не менялись; сырые логи не коммитились.

## 1. Что исправлено в алгоритме/модели

Версии: `pid_algorithm_v2`, `DETECTOR_VERSION=pid_detectors_v2.3`, `PLANT_MODEL_VERSION=pid_plant_v2.3`, `EVALUATOR_VERSION=pid_offline_model_v2.3`, `LOGIO_VERSION=pid_logio_v2.2`.

### 1.1. Offline-модель (`tools/pid_tuning/evaluator.py`, `config.py`)

- **Калиброванные параметры растения/модели по умолчанию v2.3:** `plant_alpha_scale=0.55`, `rate_damping_s=0.90`, `noise_dps=0.07`, `dterm_gain=0.00040`, `feedforward_gain=0.049`, `actuator_tau_s=0.020`. Вместо одного PT1 добавлены вторые ступени и динамические LPF по профилю BF 4.5.1:
  - gyro LPF1 dynamic `min/max/expo` (`gyro_lpf1_*`) + `gyro_lpf2_static_hz`;
  - Dterm LPF1 dynamic `min/max/expo` (`dterm_lpf1_*`) + `dterm_lpf2_static_hz`;
  - D_MIN-модуляция применяется после LPF2; динамика cutoff зависит от газа по формуле BF (`t*(1-t)*expo*0.1 + t`).
- **I-term relax** (`iterm_relax`: `RP`/`RPY`/`R`/`P`/`Y`, `iterm_relax_cutoff_hz`, `iterm_relax_type` SETPOINT/GYRO): подавляет накопление I при быстром изменении setpoint/gyro; добавлен параметр `iterm_relax_rate_dps=150`.
- **FF-сглаживание** по `ff_smooth_pct` (PT1 по pid_f с `ff_smooth_tau_s=0.004`, масштаб от 30 %).
- **Калибруемый ток:** `current_i_full_a` (если задан) заменяет `i_full_model_a` в оценке тока/просадки; значение выводится из train-логов (см. §1.3).
- **Мульти-оконный оценщик** `evaluate_profile_multi()`: симулирует профиль на списке детерминированных окон, анализирует каждое как сессию и агрегирует метрики через `combine_metrics` (как multi-session логи), поэтому J и hard constraints считаются по совокупности окон.

### 1.2. Multi-window validation/holdout (`tools/pid_tuning/pipeline.py`)

- Новые функции `_pick_scenario_windows()`, `_make_scenarios()`, `_eval_profile()`; старые `_pick_scenario_window`/`_make_scenario` сохранены как обёртки.
- Детерминированный выбор до `scenario_windows=3` непересекающихся armed-окон с максимальной активностью (|Δsetpoint| + 0.5·|Δthrottle|), без пересечения разрывов/дизарма. Для каждого дрона в отчёте зафиксированы `validation_windows`.
- Поиск (`run_search`), holdout, `_generalization` и `run_ab` переведены на multi-window оценку; holdout по-прежнему вычисляется только на финальном этапе и не участвует в поиске. Все 3 окна validation и 3 окна holdout включены в сводный J/ограничения.
- Исправлен вердикт: `physically_limited` теперь выставляется только при отсутствии `model_log_mismatch`, hard-fail на validation/holdout и descriptor-конфликтов (ранее мог маскировать holdout hard-fail).

### 1.3. Детерминированная калибровка по train-логам (`_calibrate_evaluator`)

- Используются **только сессии роли `train`** (сырые сессии, не metrics-обёртки); validation/holdout в калибровке не участвуют, класса/имени дескриптора нет.
- Оценки:
  - `current_i_full_a` — p90 от `ibat / mean_motor^2` по armed-строкам train (mean_motor > 0.25, ibat ≥ max(1 А, 10 % лимита), ≥50 строк);
  - `dterm_gain` — регрессия `pid_d` против `-dgyro/dt` по train (≥2000 строк на ось), с делением на `pid_d[axis]`, диапазон 0.00015–0.0015;
  - `feedforward_gain` — регрессия `pid_f` против `dsp/ms` (≥2000 строк), деление на `pid_ff[axis]`, диапазон 0.015–0.15;
  - при недостатке возбуждения (короткие/ограниченные train-сессии 7LR/7R/5F) параметр остаётся дефолтным v2.3; источник и число сэмплов пишутся в `calibration.sources`, применённые значения — в `calibration.applied`.
- Применённые значения по дронам:

| Дрон | `current_i_full_a` | `dterm_gain` | `feedforward_gain` |
|---|---:|---:|---:|
| 3" cinewhoop | 102.090355 | 0.000431 | 0.041299 |
| 5" freestyle | 231.467165 | 0.000454 | 0.056697 |
| 7" longrange | 146.048267 | 0.000283 | 0.048443 |
| 5" racing | 322.890065 | 0.000471 | 0.056081 |
| 7" racing | 366.105410 | 0.000441 | 0.041335 |

- Копия cfg в `run_analysis` теперь deepcopy, чтобы калибровка/поиск не мутировали конфиг между запусками; `calibration` пишется в отчёт.

## 2. Результаты по 5 дронам (pass 2, v2.3, multi-window)

Методика: baseline-логи validation — реальные; baseline/candidate модели — multi-window агрегация `evaluate_profile_multi` (3 окна по 6 с, 8 кГц субшаги); ровно 40 оценок поиска на дрона; `model_log_mismatch=[]`, `profile_header_check.matched=true`, descriptor-конфликтов нет, P0/P1/P5 PASS у всех.

| Дрон | Вердикт / причины | J val (base → cand) | J hold (base → cand) | Val / Holdout fails |
|---|---|---:|---:|---|
| 3" cinewhoop | `inconclusive`: `j_improvement_insufficient` | 7.600 → 7.489346 (−1.46 %) | 7.600 → 7.540267 | нет / нет |
| 5" freestyle | `inconclusive`: `hard_constraints_failed`, `j_improvement_insufficient` | 6.900 → 6.848237 (−0.75 %) | 6.900 → 6.841787 | нет / `H8_peak_growth` 43.439→46.787 |
| 7" longrange | `inconclusive`: `hard_constraints_failed`, `j_improvement_insufficient` | 7.411 → 7.318771 (−1.25 %) | 8.600 → 8.327063 | нет / `H2_iterm_near_limit` 0.213 > 0.005 |
| 5" racing | `inconclusive`: `hard_constraints_failed`, `holdout_j_worse`, `j_improvement_insufficient` | 6.900 → 6.763308 (−1.98 %) | 7.600 → 7.920097 | нет / `H8_peak_growth` 229.679→243.898 |
| 7" racing | `inconclusive`: `hard_constraints_failed`, `holdout_j_worse`, `j_improvement_insufficient` | 7.600 → 7.507280 (−1.22 %) | 6.900 → 14.011392 | нет / `H8_peak_growth` 241.966→248.716 |

Примечание: у 7" longrange offline baseline holdout уже имеет `iterm_near_frac=0.228 > 0.005` (кандидат улучшает до 0.213, но абсолютный лимит P2 всё равно нарушен); это ограничение модели/проверки holdout, а не доказанная физическая невозможность. У 7" racing рост holdout J до 14.01 связан с нормировкой `pidsum_near_frac`: baseline holdout = 0.0, candidate = 0.001035 при `x_min.pidsum_near_frac=0.0001` (вклад ≈ +7.25 в J); абсолютные метрики кандидата на holdout при этом близки к baseline (tracking 35.7 vs 40.7, rebound 50.5 vs 55.9, step OS 31.16 vs 31.11).

### 2.1. Кандидаты и дельты

Кандидаты и полные отчёты: `docs/acceptance/T-005-pid-fix/candidates/`, `docs/acceptance/T-005-pid-fix/reports/`, `docs/acceptance/T-005-pid-fix/deltas.{json,md}`; дубликаты кандидатов: `docs/acceptance/T-225-pid-fix/candidates_pass2/`.

| Дрон | Принятые изменения (baseline → кандидат) |
|---|---|
| 3" | `pid_d[0]` 64→54.4, `pid_d[1]` 70→59.5, `pid_d[2]` 60→69, `pid_i[2]` 14→12.6, `pid_p[1]` 48→55.2, `tpa_rate_pct` 28→32 |
| 5F | `pid_d[0]` 50→42.5, `pid_ff[1]` 108→124.2, `pid_p[0]` 36→41.4, `d_min[0]` 42→40.95, `d_min[1]` 46→47.15 |
| 7LR | `anti_gravity_gain` 65→55.25, `pid_d[2]` 54→62.1, `pid_ff[0]` 130→110.5, `pid_i[1]` 95→85.5, `pid_i[2]` 18→16.2, `pid_p[0]` 50→42.5, `pid_p[1]` 52→59.8, `d_min[1]` 42→45.15, `tpa_rate_pct` 32→31.5 |
| 5R | `pid_p[1]` 36→40.5, `pid_p[2]` 56→64.4, `pid_d[2]` 58→49.3, `pid_ff[2]` 116→133.4, `pid_i[2]` 14→12.6 |
| 7R | `pid_d[1]` 60→51, `pid_d[2]` 54→62.1, `pid_ff[1]` 112→128.8, `pid_ff[2]` 136→115.6, `pid_p[0]` 47→48.175, `pid_p[1]` 49→56.35, `pid_i[2]` 18→16.2, `d_min[0]` 42→40.95, `d_min[1]` 46→48.3 |

Все кандидаты — **offline-гипотезы**, не подтверждённые полётом; интегрировать в `fc_parity.*`/пресеты только после T-002-pid-fix и re-fly.

### 2.2. A-001 (T-004): `r5_step_yaw_0.4` settle 560 мс

- В baseline-профиле 5R (round4, подтверждён BBL-заголовком) `yaw_lpf_hz=160.0`; кандидат 5R **не меняет** `yaw_lpf_hz` (остаётся 160.0). Yaw-параметры кандидата: `pid_p[2]` 56→64.4, `pid_d[2]` 58→49.3, `pid_ff[2]` 116→133.4, `pid_i[2]` 14→12.6 (выше P/FF, ниже D/I — направление на более быстрое отработка yaw).
- Offline-модель не воспроизводит реальный parity-тест `r5_step_yaw_0.4`; вернуть порог settle к **560 мс** и прогнать `test_flight_control_parity`/логи re-fly необходимо в T-002-pid-fix. По текущим данным кандидат не требует менять LPF и не ухудшает yaw-параметры по I/D; окончательная совместимость с 560 мс не подтверждена без реального прогона.

## 3. Проверки (фактические команды и результаты)

- `python tests/tooling/test_pid_tuning.py --repo-root . --tool tools/pid_tune.py` → **PASS**, `PID_TUNING_TEST checks=178 fails=0` (было 163 в T-225; добавлены проверки v2.3: версии, multi-window выбор/агрегация, калибровка тока только по train, уменьшение I при `iterm_relax`, запись calibration/validation_windows в отчёт). В состав теста входит детерминизм CLI JSON при `PYTHONHASHSEED=1` и `PYTHONHASHSEED=987` (побайтовое равенство отчётов `analyze --max-evals 0`).
- `python scripts/check_mojibake.py --root .` → **OK** (1013 файлов, бинарных пропущено: 175); `git diff --check` → **OK**.
- Отдельные полные прогоны 5 дронов: `run_drone.py` (вызов `pipeline.run_analysis` с входами `C:\Users\Kot\AppData\Local\Temp\gigatool\t225\inputs\<drone>`; 3 окна validation/holdout, 40 оценок, калибровка train); отчёты `reports/<drone>-full.{json,md}` — 5/5, `model_log_mismatch=[]`.
- Сырые логи вне git; временные входы — в `...\Temp\gigatool\t225\inputs`; артефакты pass 2 — только JSON/MD/кандидаты в `docs/acceptance/T-005-pid-fix/`.

## 4. Ограничения и открытые вопросы

1. **PASS не достигнут ни на одном дроне**. Причины честно зафиксированы в `summary.json`/отчётах: у 3"/5F/7R/5R/7LR не хватает ≥2 % улучшения J (1.22–1.98 %), у 4/5 есть holdout hard-fail (`H8_peak_growth` у 5F/5R/7R, `H2_iterm_near_limit` у 7LR); у 5R/7R holdout J формально хуже.
2. **Offline-модель остаётся упрощением**: даже после калибровки v2.3 она генерирует узкополосные PSD-пики в сценариях модели (5F holdout pitch 54.7 Гц ratio 43→47; 5R holdout 243.9; 7R holdout 242→249; 7LR validation 1004), которых нет в реальных логах (кроме реального пика 5R 17.58 Гц); baseline-модель 7LR на holdout имеет `iterm_near_frac=0.228` при реальном логовом validation 0.0169. Это делает часть holdout hard-fail артефактом модели, а не доказанной физической невозможностью; поэтому `physically_limited` не выставляется.
3. **Поиск ограничен 40 оценками** (единый бюджет T-225 сохранён); 3" и 5R близки к порогу 2 % (1.46 % и 1.98 %), дальнейшее честное улучшение требует либо увеличения бюджета, либо робастной оптимизации по отдельным окнам/типам манёвров и train-окнам, либо реального SITL/re-fly. Ослаблять пороги/использовать holdout в поиске нельзя.
4. **Реальный BF SITL/re-fly не выполнялся**: полётные профили в репозитории не менялись (T-002-pid-fix), готового детерминированного BF SITL-прогона кандидата в этом worktree не запускалось; PASS по offline-модели в любом случае требует подтверждения свежими логами (≥3 сессии на дрон).
5. **5R и реальный пик 17.58 Гц**: узкополосный пик в тихих окнах реальных логов не воспроизводится моделью на validation-окнах; кандидат 5R подобран без фильтров (не менял `gyro_lpf1`/`dterm_lpf1`), поэтому влияние на реальный пик 17.6 Гц не проверено.
6. **A-001**: порог 560 мс и проверка `r5_step_yaw_0.4` остаются обязательными в T-002-pid-fix; offline-совместимость кандидата 5R не заменяет parity-тест.
7. **Прочее вне T-005**: телеметрия после дизарма (`ibat` заморожен, max current 0A) — T-003-pid-fix; интеграция профилей — T-002-pid-fix; статус/журнал оркестратора не менялись.
