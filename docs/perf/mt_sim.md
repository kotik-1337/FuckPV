# perf: mt_sim (Stage 2, T-004 — ZOH-вход FC, ADR-023)

**Дата:** 2026-12-15. **Окружение:** Windows 10 x64, GCC 16.2.0 `-O2` + strict-FP
(`mt_deterministic`); виртуализированное окружение; замеры зависят от нагрузки.
Сборка: default (`MT_FC_BACKEND=cleanroom`, `C:\Temp\fpv-build-t004`).

| Сценарий / контур | Замер | Бюджет C4 | Статус |
|---|---|---|---|
| `mt_sim --headless --replay hover_fc.mtreplay --scenario hover_fc` (480 000 тиков = 60 с, 8k/8k, включая `cp_step` + `fc_step` + `sim_state_hash` каждые 100 тиков + I/O) | 1,146–1,150 с wall/CPU | — | PASS (информативно) |
| `cp_step + fc_step` (сценарий `hover_fc`, серия 480 000 тиков после прогрева 4 000) | 2,473 мкс/тик (1,187 с на 480 000 тиков) | `cp_step` ≤25 + `fc_step` ≤60 | PASS |

**Команда замера:** `C:\Temp\fpv-build-t004\mt_sim.exe --headless --replay
C:\Temp\fpv\tests\replays\hover_fc.mtreplay --out ... --scenario hover_fc` (3 прогона:
1,148 / 1,146 / 1,150 с). Средняя стоимость тика `cp_step + fc_step` — временный
harness (`clock()/CLOCKS_PER_SEC`, `mt_sim_fc` + `fc_cleanroom`, RC/датчики как в
`hover_fc`, без хеширования и I/O).

**Сравнение с бюджетом:** суммарный бюджет тика `cp_step` (25 мкс) + `fc_step` (60 мкс)
= 85 мкс; фактически 2,47 мкс/тик (запас ≥34×). Для сравнения: Stage 1 `cp_step` —
2,24–2,69 мкс/тик (`docs/perf/core_physics.md`), `fc_step` cleanroom — 0,065 мкс/тик
(`docs/perf/fc_sitl.md`); новая стоимость интегрированного тика соответствует сумме
с накладными расходами цикла/адаптера.

**Параметры и метрики сценария `hover_fc` (default 5" пресет, seed=1, 480 000 тиков):**
- `T_HOVER = 1250` мкс RC (thr = 0,25; dshot ≈ 511 — равновесие тяги на полной 6S
  батарее, по `core_physics_refs`);
- ARM-задержка AUX1 = 1000 на 2600 тиков (325 мс) — требуется `arm_time_ms` ESC
  (300 мс нулевого газа с валидными кадрами), затем AUX1 = 2000;
- финал 60 с: `y = -517,033 м`, `vy = -29,308 м/с`, `vbat = 21,337 В`,
  `ibat = 40,970 А`, `soc = 0,375`, диапазон `dshot` 0…2047, 1 respawn (краш о
  ground_y=-1000), `nan = 0`;
- **ВАЖНО (дефект вне зоны T-004):** при предписанном ADR-023 identity-маппинге
  `gyro_rad_s = st.gyro_body` (FRD) замкнутый контур `fc_cleanroom` неустойчив:
  знак канала roll инвертирован относительно FRD, а микшер ожидает другой порядок
  моторов, из-за чего канал pitch не создаёт момента. Поэтому траектория не является
  висением; см. `docs/handoff/fc_sitl.md` и отчёт по T-004. Golden фиксирует текущее
  детерминированное поведение; после исправления `fc_cleanroom` golden `hover_fc`
  подлежит перегенерации.

**Методика:** один тик — RC-ZOH (`fc_set_rc`) → `cp_step` с `cp_esc_input` из
`fc_out.dshot` предыдущего тика → `fc_sensors` из свежего `cp_state` → `fc_step` ровно
1 раз (внутренний счётчик FC синхронен: 0,1,2…) → хеш `sim_state_hash =
xxHash64(0, [cp_state_hash, fc_state_hash])` каждые 100 тиков. Аллокаций в тике нет.
