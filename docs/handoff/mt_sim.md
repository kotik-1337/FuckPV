# handoff: mt_sim / .mtreplay (Stage 1–2)

**Состояние (T-004, ADR-023):**
- `src/app/mt_replay.c/.h` — `.mtreplay` v2 writer/reader (заголовок 96 Б, сэмплы 48 Б Q15,
  hash-манифест, трейлер 16 Б, CRC-32C заголовка/файла, чтение v1); формат не изменялся.
- `src/app/mt_sim_main.c` — CLI `--headless --replay <f> [--ticks N] [--hash-every K] [--out file]
  [--platform LABEL] [--scenario {free_fall,hover,step,terminal,crash[,hover_fc]}] [--allow-nan]`,
  `--gen-replay <f>`; сценарные детерминированные входы для 5 сценариев Stage 1 не менялись.
  При `MT_FC_BACKEND=cleanroom` дополнительно зарегистрирован сценарий `hover_fc` (480 000
  тиков = 60 с, `hash_every` по умолчанию 100). В stub-сборке `hover_fc` не регистрируется
  (`unknown scenario`, код 2); его поведение и golden остальных 5 сценариев не зависят от бэкенда.
- `src/app/mt_sim_fc.c/.h` — app-level адаптер core_physics ↔ fc_sitl (ADR-023):
  - `fc_config`: `struct_size`/`abi_version=FC_SITL_ABI_VERSION`, `master_seed = seed`,
    `profile=FC_PROFILE_HIGH`, `gyro_model=FC_GYRO_IDEAL`, `imu_mode=FC_IMU_INTERNAL`
    (детерминированный шум IMU от seed), `loop_rate_hz=FC_LOOP_8K`, `osd.mode=FC_OSD_MODE_NONE`,
    `bb.enabled=0`, `rx.proto=FC_RX_CRSF`/16 каналов, `board.target="SITL"`,
    `cell_count` из пресета (6S для 5"), `motor_pole_pairs` из пресета (7),
    `vbat_scale=110`, `amperage_scale=400`, identity `sensor_rot_*`/`+1` знаки.
  - RC-ZOH (Betaflight/AETR `rc_us[16]`): roll=1500, pitch=1500, throttle=1250 мкс,
    yaw=1500; AUX1 (`rc_us[4]`) = 1000 первые 2600 тиков (325 мс — `arm_time_ms` ESC),
    затем 2000 (ARM).
  - Сенсоры из свежего `cp_state`: `tick` = 0,1,2… (синхронно с внутренним счётчиком FC),
    `gyro_rad_s = st.gyro_body` (FRD, identity — как предписано ADR-023 для cleanroom),
    `accel_m_s2 = diag(1,1,-1) * st.accel_body` (в покое core_body FRD даёт `(0,0,-g)`,
    контракт `fc_sitl` ждёт `(0,0,+9.80665)`; cleanroom accel не использует),
    `vbat_v`, `ibat_a`, `valid_mask=GYRO|ACCEL|VBAT|IBAT`, `motor_cmd_applied[4]`,
    `esc_erpm = st.erpm[4]`, `pose`, `temperature_c`, `airspeed_m_s`, `esc_temp_c[4]`.
- **Порядок тика T:** RC-ZOH → `fc_set_rc` → `cp_step` с `cp_esc_input.dshot` из
  `fc_out` предыдущего тика (`dshot_valid=0x0F` после первого `fc_step`; на первом тике
  нулевой вход без валидных кадров) → `fc_sensors` из свежего `cp_state` → `fc_step`
  ровно 1 раз (`tick=0,1,2…`) → `fc_out.dshot` применяется со следующего тика (ZOH) →
  хеш. `cp_step` остаётся FC-агностичным, `motor_cmd` не подменяется.
- **Хеш:** в FC-режиме пишется `sim_state_hash = xxHash64(seed=0)` по 16 Б LE
  `[cp_state_hash(w), fc_state_hash(fc)]` (`mt_put_u64le` из core_math, ADR-023). Формат
  hash-лога v2 и строки (включая tick=0 и финальную) сохранены. Для 5 сценариев без FC
  пишется прежний `cp_state_hash` — их golden/манифесты не менялись.
- **Сборка:** `MT_FC_BACKEND` по умолчанию `cleanroom` (`CMakeLists.txt`);
  `-DMT_FC_BACKEND=stub` собирается и проходит 15/15. Сценарий `hover_fc` и ctest
  `det_hover_fc` регистрируются только при `MT_FC_BACKEND=cleanroom` (`MT_FC_BACKEND_CLEANROOM`).
- **Артефакты:** `tests/replays/hover_fc.mtreplay` (38 528 Б, манифест 4801 хеш),
  `tests/determinism/golden/hover_fc.hashes` (4801 строка, meta
  scenario=hover_fc/hash_every=100/ticks=480000); финальный хеш `0x82e008fb2af8bc83`.
  Эталонные реплеи/golden 5 сценариев Stage 1 без изменений.
- `src/app/mt_default_desc.c/.h`, `mt_preset.c/.h` — без изменений; сценарий `hover_fc`
  использует тот же пресет (default 5" или `--preset`/`--preset-name`).

**Проверено (T-004):**
- default (cleanroom): сборка OK, `ctest` **16/16 PASS** (включая `det_hover_fc`);
  повторная генерация/прогон `hover_fc` даёт бит-в-бит те же хеши (2 прогона, SHA-256
  реплея `ECB5A342…C348A`);
- stub: сборка OK, `ctest` **15/15 PASS** (без `det_hover_fc`), `hover_fc` → код 2;
- `check_deps.py` OK (14 модулей); `check_flags.py` OK (cleanroom 15 файлов, stub 14);
  `check_symbols.py --platform windows` OK (5 библиотек) для обеих сборок;
- `run_determinism.py --scenario hover_fc` → `determinism hover_fc: OK (4801 hashes)`;
- перф: 60-с прогон 1,146–1,150 с, `cp_step+fc_step` 2,473 мкс/тик (бюджеты 25+60) —
  `docs/perf/mt_sim.md`;
- WASM-гейты — PENDING (Emscripten 3.1.40, нет `wasm-objdump`).

**Ограничения и открытый дефект:**
- При предписанном ADR-023 identity-маппинге `gyro_rad_s=st.gyro_body` физическое висение
  недостижимо из-за **дефекта, обнаруженного в `src/fc_sitl/fc_cleanroom.c`** (T-003, вне
  зоны T-004 и не правился): микшер (строки 361–366) считает положительный roll командой
  увеличением моторов 0,3 (в FRD это создаёт отрицательный момент по x и положительный
  по z), положительный pitch — диагональной парой 0,1/2,3 (при порядке моторов проекта
  FR,RL,FL,RR суммарный момент равен нулю), а положительный yaw — парой 1,3/0,2, что в
  физике даёт момент по pitch. При замыкании через `cp_physics` контур roll неустойчив
  (положительная обратная связь), pitch не управляется. Метрики траектории при T_HOVER=1250:
  финал 60 с `y=-517,033 м`, `vy=-29,308 м/с`, `vbat=21,337 В`, `dshot` 0…2047,
  1 respawn; см. `docs/perf/mt_sim.md`. Требуется отдельная задача на исправление
  `fc_cleanroom` (порядок моторов/знаки осей под FRD проекта) с последующей перегенерацией
  golden `hover_fc`.
- Дополнительно отмечено расхождение `spin_dir` в `mt_default_desc.c` (`{1,-1,-1,1}`)
  и пресетах (`{1,-1,1,-1}`); оба варианта при текущем порядке моторов дают вырожденную
  матрицу моментов по одной из осей (roll/yaw или pitch/yaw) — требует проверки в задаче
  по физике/presets.
- ARM-задержка AUX1 выбрана 2600 тиков (0,325 с), а не пример 500 тиков: ESC (`pt_esc.c`)
  требует 300 мс нулевого газа с валидными кадрами (`arm_time_ms=300`) для армирования.
- `hover_fc` не использует входные сэмплы `.mtreplay` v2 (сценарий задаётся CLI, как и для
  остальных 5 сценариев); формат реплея не менялся.

**Следующий шаг:** исправить дефект маппинга микшера/осей в `fc_cleanroom` (T-003 follow-up,
ADR), перегенерировать `tests/replays/hover_fc.mtreplay` и `golden/hover_fc.hashes`, затем
WASM-гейты на CI.
