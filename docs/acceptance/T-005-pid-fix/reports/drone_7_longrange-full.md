# Отчёт PID-тюнинга (pid_algorithm_v2)

- Дескриптор: `drone_7_longrange` (уровень полноты: **L2**)
- Алгоритм: `pid_algorithm_v2`, детекторы `pid_detectors_v2.3`, модель `pid_plant_v2.3`
- Seed: `20261231`, консервативный режим: `True`
- Вердикт: **inconclusive**
- Причины: `hard_constraints_failed`, `j_improvement_insufficient`

## Физический профиль (из дескриптора)

- Масса: 0.94 кг, TWR: 6.886409, T_max: 63.48065 Н (model_ct_cp)
- α_max (roll/pitch/yaw): [478.644101, 478.644101, 97.776293] рад/с²
- Лимит тока: cont 45.0 А / burst 59.85 А
- Просадка при лимите: 3.321675 В; f_Nyq: 500.0 Гц

## Дефициты собственного baseline

- `authority_ratio`: 1.591259
- `d_current`: 1.0
- `d_latency`: 2.415
- `d_osc`: 0.0
- `d_sag`: 0.300758
- `d_sat`: 1.591259
- `d_spring`: 0.322001
- `d_yaw_I`: 0.016871

Порядок семейств поиска: filters → D_MIN_TPA → P_D → FF → I_relax → AG_yaw

## Baseline (validation, логи)

- step OS med: 32.2001 %, rebound med: 15.3315 %, tracking RMS: 58.801367 °/с
- top_sat_high: 0.9168, I near limit: 0.016871, PID-sum near limit: 0.061964
- Ibat peak: 59.85 А, sag p99: 3.97 В; peak: False (1.0)

## Поиск (coordinate descent)

- Оценок: 40 / 40; J baseline: 7.411056, J candidate: 7.318771
- Изменения параметров:
  - `anti_gravity_gain`: 65.0 → 55.25 (Δ -9.75)
  - `d_min[1]`: 42.0 → 45.15 (Δ 3.15)
  - `pid_d[2]`: 54.0 → 62.1 (Δ 8.1)
  - `pid_ff[0]`: 130.0 → 110.5 (Δ -19.5)
  - `pid_i[1]`: 95.0 → 85.5 (Δ -9.5)
  - `pid_i[2]`: 18.0 → 16.2 (Δ -1.8)
  - `pid_p[0]`: 50.0 → 42.5 (Δ -7.5)
  - `pid_p[1]`: 52.0 → 59.8 (Δ 7.8)
  - `tpa_rate_pct`: 32.0 → 31.5 (Δ -0.5)
- Hard-fail holdout: H2_iterm_near_limit

## Обобщение (возмущения дескриптора)

- `mass_plus15`: J 7.411056 → 7.318771, hard_fails=0, passed=True
- `resistance_plus50_kv_plus5`: J 7.375412 → 7.335763, hard_fails=0, passed=True
- `prop_plus5_c_rate_minus10`: J 7.430121 → 7.285873, hard_fails=0, passed=True

## Критерии приёмки

- **P0_data**: PASS
- **P1_tool_determinism**: PASS
- **P2_hard_constraints**: FAIL
- **P3_improvement**: FAIL (j_improvement_insufficient)
- **P4_holdout**: FAIL (hard_fail)
- **P5_generalization**: PASS
- **P6_integration**: pending_T-224

## Ограничения

- Оценка кандидатов выполняется детерминированной offline-моделью по дескриптору; приёмка коэффициентов T-224/T-225 требует свежих реальных BF 4.5.1 логов.
- Детекторы/пороги — версионированные параметры алгоритма, не классовые константы.
