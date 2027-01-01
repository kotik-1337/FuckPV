# Отчёт PID-тюнинга (pid_algorithm_v2)

- Дескриптор: `drone_5_freestyle` (уровень полноты: **L2**)
- Алгоритм: `pid_algorithm_v2`, детекторы `pid_detectors_v2.3`, модель `pid_plant_v2.3`
- Seed: `20261231`, консервативный режим: `True`
- Вердикт: **inconclusive**
- Причины: `hard_constraints_failed`, `holdout_j_worse`, `j_improvement_insufficient`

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

- Оценок: 40 / 40; J baseline: 6.9, J candidate: 6.846767
- Изменения параметров:
  - `anti_gravity_gain`: 60.0 → 51.0 (Δ -9.0)
  - `d_min[1]`: 46.0 → 51.75 (Δ 5.75)
  - `pid_d[0]`: 50.0 → 42.5 (Δ -7.5)
  - `pid_d[1]`: 56.0 → 64.4 (Δ 8.4)
  - `pid_i[1]`: 70.0 → 63.0 (Δ -7.0)
  - `pid_i[2]`: 16.0 → 14.4 (Δ -1.6)
  - `pid_p[0]`: 36.0 → 41.4 (Δ 5.4)
  - `tpa_rate_pct`: 24.0 → 23.0 (Δ -1.0)
- Hard-fail holdout: H8_peak_growth

## Обобщение (возмущения дескриптора)

- `mass_plus15`: J 6.9 → 6.846767, hard_fails=0, passed=True
- `resistance_plus50_kv_plus5`: J 6.9 → 6.847537, hard_fails=0, passed=True
- `prop_plus5_c_rate_minus10`: J 6.9 → 6.872606, hard_fails=0, passed=True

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
