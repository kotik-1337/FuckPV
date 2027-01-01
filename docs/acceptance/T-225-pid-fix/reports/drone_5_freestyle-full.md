# Отчёт PID-тюнинга (pid_algorithm_v2)

- Дескриптор: `drone_5_freestyle` (уровень полноты: **L2**)
- Алгоритм: `pid_algorithm_v2`, детекторы `pid_detectors_v2.2`, модель `pid_plant_v2.2`
- Seed: `20261231`, консервативный режим: `True`
- Вердикт: **inconclusive**
- Причины: `holdout_j_worse`, `j_improvement_insufficient`

## Физический профиль (из дескриптора)

- Масса: 0.6 кг, TWR: 10.942843, T_max: 64.387578 Н (model_ct_cp)
- α_max (roll/pitch/yaw): [1006.675012, 1006.675012, 214.799266] рад/с²
- Лимит тока: cont 58.5 А / burst 117.0 А
- Просадка при лимите: 1.1934 В; f_Nyq: 500.0 Гц

## Дефициты собственного baseline

- `authority_ratio`: 0.540705
- `d_current`: 0.99906
- `d_latency`: 2.58
- `d_osc`: 0.0
- `d_sag`: 0.130196
- `d_sat`: 0.900424
- `d_spring`: 0.516232
- `d_yaw_I`: 0.004361

Порядок семейств поиска: filters → D_MIN_TPA → P_D → FF → I_relax → AG_yaw

## Baseline (validation, логи)

- step OS med: 51.6232 %, rebound med: 25.4081 %, tracking RMS: 41.248305 °/с
- top_sat_high: 0.900424, I near limit: 0.004361, PID-sum near limit: 0.017971
- Ibat peak: 116.89 А, sag p99: 1.328 В; peak: False (1.0)

## Поиск (coordinate descent)

- Оценок: 40 / 40; J baseline: 6.9, J candidate: 6.81117
- Изменения параметров:
  - `anti_gravity_gain`: 60.0 → 51.0 (Δ -9.0)
  - `d_min[0]`: 42.0 → 46.2 (Δ 4.2)
  - `pid_ff[0]`: 104.0 → 119.6 (Δ 15.6)
  - `pid_i[0]`: 66.0 → 59.4 (Δ -6.6)
  - `pid_p[0]`: 36.0 → 41.4 (Δ 5.4)
  - `pid_p[1]`: 38.0 → 38.95 (Δ 0.95)

## Обобщение (возмущения дескриптора)

- `mass_plus15`: J 6.9 → 6.81117, hard_fails=0, passed=True
- `resistance_plus50_kv_plus5`: J 6.9 → 6.819249, hard_fails=0, passed=True
- `prop_plus5_c_rate_minus10`: J 6.9 → 6.824125, hard_fails=0, passed=True

## Критерии приёмки

- **P0_data**: PASS
- **P1_tool_determinism**: PASS
- **P2_hard_constraints**: PASS
- **P3_improvement**: FAIL (j_improvement_insufficient)
- **P4_holdout**: FAIL (holdout_j_worse)
- **P5_generalization**: PASS
- **P6_integration**: pending_T-224

## Ограничения

- Оценка кандидатов выполняется детерминированной offline-моделью по дескриптору; приёмка коэффициентов T-224/T-225 требует свежих реальных BF 4.5.1 логов.
- Детекторы/пороги — версионированные параметры алгоритма, не классовые константы.
