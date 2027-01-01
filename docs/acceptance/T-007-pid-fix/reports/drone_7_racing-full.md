# Отчёт PID-тюнинга (pid_algorithm_v2)

- Дескриптор: `drone_7_racing` (уровень полноты: **L2**)
- Алгоритм: `pid_algorithm_v2`, детекторы `pid_detectors_v2.3`, модель `pid_plant_v2.3`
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

- Оценок: 40 / 40; J baseline: 7.6, J candidate: 7.571305
- Изменения параметров:
  - `d_min[1]`: 46.0 → 47.15 (Δ 1.15)
  - `pid_d[2]`: 54.0 → 62.1 (Δ 8.1)
  - `pid_ff[2]`: 136.0 → 115.6 (Δ -20.4)
  - `pid_i[1]`: 82.0 → 73.8 (Δ -8.2)
  - `pid_p[1]`: 49.0 → 41.65 (Δ -7.35)
- Hard-fail holdout: H9_tracking_corr, H9_rebound_growth

## Обобщение (возмущения дескриптора)

- `mass_plus15`: J 7.6 → 7.571305, hard_fails=0, passed=True
- `resistance_plus50_kv_plus5`: J 7.6 → 7.555924, hard_fails=0, passed=True
- `prop_plus5_c_rate_minus10`: J 7.6 → 7.544552, hard_fails=0, passed=True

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
