# Отчёт PID-тюнинга (pid_algorithm_v2)

- Дескриптор: `drone_5_racing` (уровень полноты: **L2**)
- Алгоритм: `pid_algorithm_v2`, детекторы `pid_detectors_v2.2`, модель `pid_plant_v2.2`
- Seed: `20261231`, консервативный режим: `True`
- Вердикт: **inconclusive**
- Причины: `holdout_j_worse`

## Физический профиль (из дескриптора)

- Масса: 0.58 кг, TWR: 12.727287, T_max: 72.390986 Н (model_ct_cp)
- α_max (roll/pitch/yaw): [1279.703931, 1279.703931, 340.80927] рад/с²
- Лимит тока: cont 91.0 А / burst 130.0 А
- Просадка при лимите: 1.326 В; f_Nyq: 500.0 Гц

## Дефициты собственного baseline

- `authority_ratio`: 0.598993
- `d_current`: 0.999154
- `d_latency`: 2.65
- `d_osc`: 2.0
- `d_sag`: 0.157529
- `d_sat`: 0.909889
- `d_spring`: 0.453856
- `d_yaw_I`: 0.002426

Порядок семейств поиска: filters → P_D → D_MIN_TPA → FF → I_relax → AG_yaw

## Baseline (validation, логи)

- step OS med: 45.3856 %, rebound med: 14.8518 %, tracking RMS: 49.104776 °/с
- top_sat_high: 0.909889, I near limit: 0.002426, PID-sum near limit: 0.02584
- Ibat peak: 129.89 А, sag p99: 1.6068 В; peak: True (10007.104)

## Поиск (coordinate descent)

- Оценок: 40 / 40; J baseline: 7.6, J candidate: 7.076955
- Изменения параметров:
  - `anti_gravity_gain`: 55.0 → 63.25 (Δ 8.25)
  - `dterm_lpf1_max_hz`: 150.0 → 135.0 (Δ -15.0)
  - `gyro_lpf1_max_hz`: 500.0 → 400.0 (Δ -100.0)
  - `pid_d[0]`: 56.0 → 47.6 (Δ -8.4)
  - `pid_ff[0]`: 100.0 → 85.0 (Δ -15.0)
  - `pid_i[0]`: 62.0 → 68.2 (Δ 6.2)
  - `pid_p[0]`: 34.0 → 36.55 (Δ 2.55)
  - `pid_p[1]`: 36.0 → 41.4 (Δ 5.4)
  - `pid_p[2]`: 56.0 → 64.4 (Δ 8.4)

## Обобщение (возмущения дескриптора)

- `mass_plus15`: J 7.6 → 7.076955, hard_fails=0, passed=True
- `resistance_plus50_kv_plus5`: J 7.6 → 7.072373, hard_fails=0, passed=True
- `prop_plus5_c_rate_minus10`: J 7.6 → 7.099157, hard_fails=0, passed=True

## Критерии приёмки

- **P0_data**: PASS
- **P1_tool_determinism**: PASS
- **P2_hard_constraints**: PASS
- **P3_improvement**: PASS
- **P4_holdout**: FAIL (holdout_j_worse)
- **P5_generalization**: PASS
- **P6_integration**: pending_T-224

## Ограничения

- Оценка кандидатов выполняется детерминированной offline-моделью по дескриптору; приёмка коэффициентов T-224/T-225 требует свежих реальных BF 4.5.1 логов.
- Детекторы/пороги — версионированные параметры алгоритма, не классовые константы.
