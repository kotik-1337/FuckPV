# T-007-pid-fix — pass 3: model v2.4, SITL re-fly and remaining blockers

**Дата:** 2027-01-01  
**Ветка:** `task/T-007-pid-fix-tuning-pass3` (worktree `C:\Temp\fpv-wt-pid-T007`), база `pid-fix` `f542a56` (T-005 merged; T-003 includes `7a80d2e`).  
**Статус:** offline-модель v2.4 + пересчёт 5 дронов + реальный BF SITL re-fly выполнены; **PASS по P0–P5 не получен ни на одном дроне**. Пороги PASS не ослаблялись; holdout не использовался в поиске/калибровке; `docs/STATUS.md`/`docs/ORCHESTRATOR_LOG.md`, `main`/`pid-fix`, `src/fc_sitl/fc_parity.*`, `presets/*`, golden/MSP не менялись; сырые логи и временная сборка не коммитились.

## 1. Исправления v2.4

- `tools/pid_tuning/__init__.py`: `EVALUATOR_VERSION=pid_offline_model_v2.4`.
- `tools/pid_tuning/pipeline.py`:
  - `_calibrate_evaluator()` (только train-логи) дополнительно калибрует `iterm_scale` регрессией `d(pid_i)/dt` по `pid_i·err` (`abs` наклона, диапазон 0.02–0.15). Применено: 3" `0.080475`, 5F `0.095471`, 7LR `0.04859`, 5R `0.059688`, 7R `0.076121`. Для 7LR ложный holdout `iterm_near_frac` снижен `0.2278 → 0.0` (H2 holdout исчез).
  - `_j_terms()`: при нулевом baseline для `iterm_near_frac`/`pidsum_near_frac` знаменатель берётся не `x_min`, а hard-limit (`0.005`/`0.001`), что устраняет искусственный 10× скачок J (7R holdout `pidsum_near_frac=0.0 → 0.001035` больше не даёт вклад ~7.25). Hard constraints и пороги `delta_improve=0.02`, `holdout_j_factor=1.0` не менялись.
  - `calibration.method = "train_logs_v2.4"`.
- `tests/tooling/test_pid_tuning.py`: расширены проверки (калибровка `iterm_scale` на синтетическом train-сигнале, zero-baseline нормировка J, неизменность порогов). **`PID_TUNING_TEST checks=182 fails=0`** (включая детерминизм CLI JSON при `PYTHONHASHSEED=1/987`).
- Коммит: `c520b4d`.

## 2. Offline-результаты pass 3 (v2.4, multi-window 3 окна, 40 оценок/дрон)

`model_log_mismatch=[]`, `profile_header_check.matched=true`, descriptor-конфликтов нет, P0/P1 PASS у всех; P2 validation pass у всех.

| Дрон | Вердикт / причины | J val base → cand | J holdout base → cand | Val / Holdout fails | Кандидат (дельты) |
|---|---|---:|---:|---|---|
| 3" cinewhoop | `inconclusive`: `hard_constraints_failed` | 7.600 → 7.418 (**+2.39 %**, P3 PASS) | 7.600 → 7.345 | нет / `H9_tracking_corr` 0.90934→0.892626 | `pid_d[0]` 64→54.4, `pid_d[1]` 70→59.5, `pid_i[2]` 14→12.6, `pid_p[1]` 48→55.2, `pid_p[2]` 74→62.9, `d_min[1]` 58→60.9 |
| 5" freestyle | `inconclusive`: `hard_constraints_failed`, `holdout_j_worse`, `j_improvement_insufficient` | 6.900 → 6.846767 (+0.77 %) | 6.900 → 6.91441 | нет / `H8_peak_growth` 41.225→41.852 | AG 60→51, D0 50→42.5, D1 56→64.4, I1 70→63, I2 16→14.4, P0 36→41.4, D_MIN1 46→51.75, TPA 24→23 |
| 7" longrange | `physically_limited`: `j_improvement_insufficient` | 7.375279 → 7.31297 (+0.84 %) | 7.600 → 7.198677 | нет / нет | D0 48→55.2, D2 54→62.1, FF0 130→110.5, FF2 136→156.4, I2 18→16.2, P0 50→46.25, P1 52→59.8, D_MIN1 42→47.25 |
| 5" racing | `inconclusive`: `holdout_j_worse`, `j_improvement_insufficient`, `perturbation_failed:prop_plus5_c_rate_minus10` | 6.900 → 6.886315 (+0.20 %) | 7.600 → 7.665225 | нет / нет | AG 55→63.25, `dterm_lpf1_max_hz` 150→142.5, I2 14→12.6, P0 34→39.1 |
| 7" racing | `inconclusive`: `hard_constraints_failed`, `holdout_j_worse`, `j_improvement_insufficient` | 7.600 → 7.571305 (+0.38 %) | 6.900 → 7.039803 | нет / `H9_tracking_corr` 0.968935→0.958686, `H9_rebound_growth` 55.519→59.401 | D2 54→62.1, FF2 136→115.6, I1 82→73.8, P1 49→41.65, D_MIN1 46→47.15 |

Кандидаты: `docs/acceptance/T-007-pid-fix/candidates/`, отчёты: `.../reports/<drone>-full.{json,md}`, дельты: `.../deltas.{json,md}`, сводка: `.../summary.json`.

## 3. Реальный BF SITL re-fly

Метод: временная копия сборки `C:\Users\Kot\Documents\MultiTool\FuckPV\output\build\270101-112224-main\windows-x64` (`01802dea1bbe`) в `...\Temp\gigatool\t007\build`; кандидат конвертирован в `presets/control` v1 (PID/целочисленные поля округлены; без округления приложение отклоняло `pid array must be 3 integers`), `mt_app.exe --start-flight --autotest --input synthetic --scenario autotest-axes|autotest-acro --throttle-us ... --flight-log=... --data-dir <temp>`; baseline/candidate на одинаковых сценариях (5 дронов × 2 сценария), реальные BBL/CSV проанализированы `metrics.py`. Результаты: `docs/acceptance/T-007-pid-fix/sitl_results.json` (кандидаты v2.4) и `sitl_results_t005_candidates.json` (кандидаты T-005).

**Итог SITL v2.4:** кандидаты **не подтверждены** ни на одном дроне:
- 3": профиль кандидата отклонён приложением (`d_min must be <= pid D` после округления: `d_min[1]` 60.9/61 > D1 59.5→60), поэтому SITL работал на baseline; требуется корректировка округления/валидации кандидата.
- 5F: axes J −1.15 % (`H9_step_os_growth` 13.76→16.28); acro J −90.1 % (tracking 31.88→184.57, H1/H4/H5/H8/H9).
- 7LR: axes J +0.69 % (`H1_overflow`); acro J −25.7 % (H1 overflow 162→?, H1_rate, H2).
- 5R: axes J +0.65 % (`H2_iterm_near_limit`, `H3_pidsum_near_limit`, `H9_tracking_corr`); acro J +15.76 %, но `H9_rebound_growth` (49.83→?); A-001 (`r5_step_yaw_0.4` ≤560 мс) parity-тестом не проверялся.
- 7R: axes J −0.38 % без hard-fail; acro J −4.08 % (`H1_overflow`, `H1_overflow_rate`, `H9_step_os_growth`, `H9_rebound_growth`).
Кандидаты T-005 в SITL также не подтверждены (подробности в `sitl_results_t005_candidates.json`: 3" H2 0.142, 5F/7LR/5R/7R hard-fail/ухудшение rebound/tracking/overflow).

## 4. Автоколебания offline-модели и открытые вопросы

- Ложные узкополосные PSD-пики модели **не устранены**: диагностика показала, что это детерминированные автоколебания контура (сохраняются при `noise_dps=0`, не исчезают при отключении D_MIN/AG/TPA/`iterm_relax`; `actuator_tau_s`/`rate_damping_s`/`plant_alpha_scale` не дают устойчивого устранения без деградации метрик относительно логов). Они остаются причиной `H8_peak_growth`/ложных `max_peak_ratio` на holdout (5F, 7R) и артефактов J/peak в SITL-модели.
- Причина отсутствия PASS (доказательно): (а) у 3"/5F/5R/7R/7LR улучшение J_val 0.20–2.39 % при пороге 2 %; (б) holdout hard-fail H9/H8 у 3"/5F/7R, holdout J worse у 5F/5R/7R; (в) реальный SITL re-fly не подтверждает кандидатов; (г) `physically_limited` у 7LR основан на высоком насыщении/authority, но не является полным доказательством физической невозможности из-за артефактов модели и отсутствия успешного SITL-кандидата.
- Для завершения требуется: устранить автоколебания offline-модели (корректная модель привода/фильтров/задержек), валидировать модель по реальным логам включая PSD; робастный поиск с per-window нерегрессией/большим бюджетом; исправить округление кандидатов для control v1 и провести повторный SITL re-fly; проверить A-001 parity 560 мс и интегрировать только подтверждённые профили через T-002-pid-fix.

## 5. Проверки и артефакты

- `python tests/tooling/test_pid_tuning.py --repo-root . --tool tools/pid_tune.py` → `PID_TUNING_TEST checks=182 fails=0` (детерминизм CLI JSON при `PYTHONHASHSEED=1/987` включён).
- `python scripts/check_mojibake.py --root .` → OK; `git diff --check` → OK (выполнено после формирования отчёта).
- Сырые SITL-логи и build-копия вне git; в `docs/acceptance/T-007-pid-fix/` только сводки/кандидаты/отчёты.
- Обновлены `docs/handoff/pid_tuning.md`, `docs/perf/pid_tuning.md`.
