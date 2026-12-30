# Отчёт PID-тюнинга (pid_algorithm_v2)

- Дескриптор: `drone_5_racing` (уровень полноты: **L2**)
- Алгоритм: `pid_algorithm_v2`, детекторы `pid_detectors_v2.1`, модель `pid_plant_v2.1`
- Seed: `20261231`, консервативный режим: `True`
- Вердикт: **inconclusive**
- Причины: `descriptor_conflict_unresolved`, `hard_constraints_failed`, `holdout_low_sample`, `j_unavailable`, `model_log_mismatch`, `not_evaluated`

## Физический профиль (из дескриптора)

- Масса: 0.58 кг, TWR: 12.727287, T_max: 72.390986 Н (model_ct_cp)
- α_max (roll/pitch/yaw): [1279.703931, 1279.703931, 340.80927] рад/с²
- Лимит тока: cont 91.0 А / burst 130.0 А
- Просадка при лимите: 1.326 В; f_Nyq: 500.0 Гц

## Дефициты собственного baseline

- `authority_ratio`: 8.933243
- `d_current`: 0.999769
- `d_latency`: 3.395
- `d_osc`: 2.0
- `d_sag`: 0.350265
- `d_sat`: 8.933243
- `d_spring`: 0.395021
- `d_yaw_I`: 0.0

Порядок семейств поиска: D_MIN_TPA → P_D → FF → filters → I_relax → AG_yaw

## Baseline (validation, логи)

- step OS med: 0.0 %, rebound med: 7.0972 %, tracking RMS: 1374.059058 °/с
- top_sat_high: 0.781734, I near limit: 0.0, PID-sum near limit: 0.007357
- Ibat peak: 117.37 А, sag p99: 4.58 В; peak: True (25367404.319)

## Поиск (coordinate descent)

- Оценок: 0 / 40; J baseline: 0.0, J candidate: None
- Hard-fail validation: H11_candidate_unavailable
- Hard-fail holdout: H4_current_limit

## Критерии приёмки

- **P0_data**: PASS
- **P1_tool_determinism**: PASS
- **P2_hard_constraints**: FAIL
- **P3_improvement**: FAIL (hard_fail, j_unavailable)
- **P4_holdout**: FAIL (hard_fail, holdout_low_sample)
- **P5_generalization**: FAIL (not_evaluated)
- **P6_integration**: pending_T-224

## Ограничения

- Оценка кандидатов выполняется детерминированной offline-моделью по дескриптору; приёмка коэффициентов T-224/T-225 требует свежих реальных BF 4.5.1 логов.
- Детекторы/пороги — версионированные параметры алгоритма, не классовые константы.
