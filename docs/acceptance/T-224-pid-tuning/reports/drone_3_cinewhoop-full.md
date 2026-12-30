# Отчёт PID-тюнинга (pid_algorithm_v2)

- Дескриптор: `drone_3_cinewhoop` (уровень полноты: **L2**)
- Алгоритм: `pid_algorithm_v2`, детекторы `pid_detectors_v2.1`, модель `pid_plant_v2.1`
- Seed: `20261231`, консервативный режим: `True`
- Вердикт: **physically_limited**
- Причины: `descriptor_conflict_unresolved`, `hard_constraints_failed`, `j_improvement_insufficient`, `physically_limited`

## Физический профиль (из дескриптора)

- Масса: 0.275 кг, TWR: 6.194605, T_max: 16.705789 Н (model_ct_cp)
- α_max (roll/pitch/yaw): [689.113791, 689.113791, 158.959923] рад/с²
- Лимит тока: cont 85.0 А / burst 127.5 А
- Просадка при лимите: 1.92525 В; f_Nyq: 500.0 Гц

## Дефициты собственного baseline

- `authority_ratio`: 39.087664
- `d_current`: 0.919451
- `d_latency`: 1.9975
- `d_osc`: 2.0
- `d_sag`: 0.227941
- `d_sat`: 39.087664
- `d_spring`: 0.071928
- `d_yaw_I`: 0.0

Порядок семейств поиска: D_MIN_TPA → P_D → FF → filters → I_relax → AG_yaw

## Baseline (validation, логи)

- step OS med: 0.0 %, rebound med: 5.1881 %, tracking RMS: 1093.566229 °/с
- top_sat_high: 0.946578, I near limit: 0.0, PID-sum near limit: 0.012943
- Ibat peak: 92.92 А, sag p99: 2.24 В; peak: True (296.63)

## Поиск (coordinate descent)

- Оценок: 36 / 40; J baseline: 7.6, J candidate: 7.6
- Hard-fail validation: H2_iterm_near_limit, H3_pidsum_near_limit
- Hard-fail holdout: H2_iterm_near_limit, H3_pidsum_near_limit

## Обобщение (возмущения дескриптора)

- `mass_plus15`: J 7.6 → 7.6, hard_fails=0, passed=True
- `resistance_plus50_kv_plus5`: J 7.6 → 7.6, hard_fails=0, passed=True
- `prop_plus5_c_rate_minus10`: J 7.6 → 7.6, hard_fails=0, passed=True

## Критерии приёмки

- **P0_data**: PASS
- **P1_tool_determinism**: PASS
- **P2_hard_constraints**: FAIL
- **P3_improvement**: FAIL (hard_fail, j_improvement_insufficient)
- **P4_holdout**: FAIL (hard_fail)
- **P5_generalization**: PASS
- **P6_integration**: pending_T-224

## Ограничения

- Оценка кандидатов выполняется детерминированной offline-моделью по дескриптору; приёмка коэффициентов T-224/T-225 требует свежих реальных BF 4.5.1 логов.
- Детекторы/пороги — версионированные параметры алгоритма, не классовые константы.
