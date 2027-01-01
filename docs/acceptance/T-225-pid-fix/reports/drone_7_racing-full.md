# Отчёт PID-тюнинга (pid_algorithm_v2)

- Дескриптор: `drone_7_racing` (уровень полноты: **L2**)
- Алгоритм: `pid_algorithm_v2`, детекторы `pid_detectors_v2.2`, модель `pid_plant_v2.2`
- Seed: `20261231`, консервативный режим: `True`
- Вердикт: **inconclusive**
- Причины: `hard_constraints_failed`, `holdout_j_worse`, `j_improvement_insufficient`

## Физический профиль (из дескриптора)

- Масса: 0.925 кг, TWR: 13.055035, T_max: 118.424198 Н (model_ct_cp)
- α_max (roll/pitch/yaw): [885.69624, 885.69624, 243.265536] рад/с²
- Лимит тока: cont 154.0 А / burst 160.0 А
- Просадка при лимите: 1.344 В; f_Nyq: 500.0 Гц

## Дефициты собственного baseline

- `authority_ratio`: 0.279821
- `d_current`: 0.999687
- `d_latency`: 2.425
- `d_osc`: 0.0
- `d_sag`: 0.174647
- `d_sat`: 0.980912
- `d_spring`: 0.420073
- `d_yaw_I`: 0.0

Порядок семейств поиска: filters → D_MIN_TPA → P_D → FF → I_relax → AG_yaw

## Baseline (validation, логи)

- step OS med: 42.0073 %, rebound med: 27.1099 %, tracking RMS: 36.333151 °/с
- top_sat_high: 0.980912, I near limit: 0.0, PID-sum near limit: 0.00598
- Ibat peak: 159.95 А, sag p99: 1.7814 В; peak: False (1.0)

## Поиск (coordinate descent)

- Оценок: 40 / 40; J baseline: 6.9, J candidate: 6.800854
- Изменения параметров:
  - `anti_gravity_gain`: 45.0 → 51.75 (Δ 6.75)
  - `d_min[1]`: 46.0 → 42.55 (Δ -3.45)
  - `pid_d[1]`: 60.0 → 51.0 (Δ -9.0)
  - `pid_ff[0]`: 108.0 → 124.2 (Δ 16.2)
  - `pid_ff[1]`: 112.0 → 128.8 (Δ 16.8)
  - `pid_i[1]`: 82.0 → 90.2 (Δ 8.2)
  - `pid_i[2]`: 18.0 → 16.2 (Δ -1.8)
  - `pid_p[0]`: 47.0 → 48.175 (Δ 1.175)
  - `pid_p[1]`: 49.0 → 56.35 (Δ 7.35)
- Hard-fail holdout: H8_peak_growth

## Обобщение (возмущения дескриптора)

- `mass_plus15`: J 6.9 → 6.800854, hard_fails=0, passed=True
- `resistance_plus50_kv_plus5`: J 6.9 → 6.818858, hard_fails=0, passed=True
- `prop_plus5_c_rate_minus10`: J 6.9 → 6.801233, hard_fails=0, passed=True

## Критерии приёмки

- **P0_data**: PASS
- **P1_tool_determinism**: PASS
- **P2_hard_constraints**: FAIL
- **P3_improvement**: FAIL (j_improvement_insufficient)
- **P4_holdout**: FAIL (hard_fail, holdout_j_worse)
- **P5_generalization**: PASS
- **P6_integration**: pending_T-224

## Ограничения

- Оценка кандидатов выполняется детерминированной offline-моделью по дескриптору; приёмка коэффициентов T-224/T-225 требует свежих реальных BF 4.5.1 логов.
- Детекторы/пороги — версионированные параметры алгоритма, не классовые константы.
