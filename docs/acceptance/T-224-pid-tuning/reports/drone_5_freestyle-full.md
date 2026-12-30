# Отчёт PID-тюнинга (pid_algorithm_v2)

- Дескриптор: `drone_5_freestyle` (уровень полноты: **L2**)
- Алгоритм: `pid_algorithm_v2`, детекторы `pid_detectors_v2.1`, модель `pid_plant_v2.1`
- Seed: `20261231`, консервативный режим: `True`
- Вердикт: **blocked**
- Причины: `hard_constraints_failed`, `holdout_low_sample`, `j_improvement_insufficient`, `low_sample`, `missing_role:holdout`, `missing_role:train`, `missing_role:validation`, `model_log_mismatch`, `not_evaluated`, `role_metrics_unavailable`, `valid_sessions<3`

## Физический профиль (из дескриптора)

- Масса: 0.6 кг, TWR: 10.942843, T_max: 64.387578 Н (model_ct_cp)
- α_max (roll/pitch/yaw): [1006.675012, 1006.675012, 214.799266] рад/с²
- Лимит тока: cont 58.5 А / burst 117.0 А
- Просадка при лимите: 1.1934 В; f_Nyq: 500.0 Гц

## Поиск (coordinate descent)

- Оценок: 32 / 40; J baseline: 6.9, J candidate: 6.9
- Hard-fail validation: H4_current_limit
- Hard-fail holdout: H4_current_limit

## Критерии приёмки

- **P0_data**: FAIL (valid_sessions<3, missing_role:train, missing_role:validation, missing_role:holdout, role_metrics_unavailable)
- **P1_tool_determinism**: PASS
- **P2_hard_constraints**: FAIL
- **P3_improvement**: FAIL (hard_fail, j_improvement_insufficient, low_sample)
- **P4_holdout**: FAIL (hard_fail, holdout_low_sample)
- **P5_generalization**: FAIL (not_evaluated)
- **P6_integration**: pending_T-224

## Ограничения

- Оценка кандидатов выполняется детерминированной offline-моделью по дескриптору; приёмка коэффициентов T-224/T-225 требует свежих реальных BF 4.5.1 логов.
- Детекторы/пороги — версионированные параметры алгоритма, не классовые константы.
