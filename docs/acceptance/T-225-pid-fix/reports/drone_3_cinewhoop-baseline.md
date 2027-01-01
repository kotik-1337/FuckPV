# Отчёт PID-тюнинга (pid_algorithm_v2)

- Дескриптор: `drone_3_cinewhoop` (уровень полноты: **L2**)
- Алгоритм: `pid_algorithm_v2`, детекторы `pid_detectors_v2.2`, модель `pid_plant_v2.2`
- Seed: `20261231`, консервативный режим: `True`
- Вердикт: **inconclusive**
- Причины: `j_improvement_insufficient`

## Физический профиль (из дескриптора)

- Масса: 0.275 кг, TWR: 6.194605, T_max: 16.705789 Н (model_ct_cp)
- α_max (roll/pitch/yaw): [689.113791, 689.113791, 158.959923] рад/с²
- Лимит тока: cont 85.0 А / burst 127.5 А
- Просадка при лимите: 1.92525 В; f_Nyq: 500.0 Гц

## Дефициты собственного baseline

- `authority_ratio`: 0.834456
- `d_current`: 0.931529
- `d_latency`: 2.75
- `d_osc`: 0.0
- `d_sag`: 0.182353
- `d_sat`: 0.964526
- `d_spring`: 0.450065
- `d_yaw_I`: 0.008654

Порядок семейств поиска: 

## Baseline (validation, логи)

- step OS med: 45.0065 %, rebound med: 28.0026 %, tracking RMS: 43.432764 °/с
- top_sat_high: 0.964526, I near limit: 0.008654, PID-sum near limit: 0.036919
- Ibat peak: 118.77 А, sag p99: 1.24 В; peak: False (1.0)

## Поиск (coordinate descent)

- Оценок: 0 / 0; J baseline: 6.9, J candidate: 6.9

## Обобщение (возмущения дескриптора)

- `mass_plus15`: J 6.9 → 6.9, hard_fails=0, passed=True
- `resistance_plus50_kv_plus5`: J 6.9 → 6.9, hard_fails=0, passed=True
- `prop_plus5_c_rate_minus10`: J 6.9 → 6.9, hard_fails=0, passed=True

## Критерии приёмки

- **P0_data**: PASS
- **P1_tool_determinism**: PASS
- **P2_hard_constraints**: PASS
- **P3_improvement**: FAIL (j_improvement_insufficient)
- **P4_holdout**: PASS
- **P5_generalization**: PASS
- **P6_integration**: pending_T-224

## Ограничения

- Оценка кандидатов выполняется детерминированной offline-моделью по дескриптору; приёмка коэффициентов T-224/T-225 требует свежих реальных BF 4.5.1 логов.
- Детекторы/пороги — версионированные параметры алгоритма, не классовые константы.
