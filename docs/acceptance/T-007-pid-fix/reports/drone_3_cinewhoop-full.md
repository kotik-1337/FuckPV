# Отчёт PID-тюнинга (pid_algorithm_v2)

- Дескриптор: `drone_3_cinewhoop` (уровень полноты: **L2**)
- Алгоритм: `pid_algorithm_v2`, детекторы `pid_detectors_v2.3`, модель `pid_plant_v2.3`
- Seed: `20261231`, консервативный режим: `True`
- Вердикт: **inconclusive**
- Причины: `hard_constraints_failed`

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

Порядок семейств поиска: filters → D_MIN_TPA → P_D → FF → I_relax → AG_yaw

## Baseline (validation, логи)

- step OS med: 45.0065 %, rebound med: 28.0026 %, tracking RMS: 43.432764 °/с
- top_sat_high: 0.964526, I near limit: 0.008654, PID-sum near limit: 0.036919
- Ibat peak: 118.77 А, sag p99: 1.24 В; peak: False (1.0)

## Поиск (coordinate descent)

- Оценок: 40 / 40; J baseline: 7.6, J candidate: 7.418
- Изменения параметров:
  - `d_min[1]`: 58.0 → 60.9 (Δ 2.9)
  - `pid_d[0]`: 64.0 → 54.4 (Δ -9.6)
  - `pid_d[1]`: 70.0 → 59.5 (Δ -10.5)
  - `pid_i[2]`: 14.0 → 12.6 (Δ -1.4)
  - `pid_p[1]`: 48.0 → 55.2 (Δ 7.2)
  - `pid_p[2]`: 74.0 → 62.9 (Δ -11.1)
- Hard-fail holdout: H9_tracking_corr

## Обобщение (возмущения дескриптора)

- `mass_plus15`: J 7.6 → 7.418, hard_fails=0, passed=True
- `resistance_plus50_kv_plus5`: J 7.6 → 7.402625, hard_fails=0, passed=True
- `prop_plus5_c_rate_minus10`: J 7.6 → 7.394432, hard_fails=0, passed=True

## Критерии приёмки

- **P0_data**: PASS
- **P1_tool_determinism**: PASS
- **P2_hard_constraints**: FAIL
- **P3_improvement**: PASS
- **P4_holdout**: FAIL (hard_fail)
- **P5_generalization**: PASS
- **P6_integration**: pending_T-224

## Ограничения

- Оценка кандидатов выполняется детерминированной offline-моделью по дескриптору; приёмка коэффициентов T-224/T-225 требует свежих реальных BF 4.5.1 логов.
- Детекторы/пороги — версионированные параметры алгоритма, не классовые константы.
