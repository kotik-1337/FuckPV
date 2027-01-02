# handoff: mt_sim / .mtreplay (Stage 1–2)


> **Актуальное состояние (актуализировано 2027-01-02 по `main`; база — T-135):**
> нижние разделы — исторические срезы T-004/T-010/T-014/T-066/T-092/T-126/T-134/T-135;
> актуальные дефолты — T-134/T-135, актуальные эталоны — по файлам golden/replays после
> перегенерации **`b574b8c`** (T-002-frames-fix, 2027-01-02, расширение `pt_hash`, причина —
> A-008 AUDIT-001-frames-fix): `hover` `0x00ffe912330d844a` (801 хеш), `step`
> `0x6f96984e072492db` (321), `hover_bf` `0x3df5f957218af683` (4801), `free_fall`
> `0xe2330cbc2a017189` (81), `terminal` `0xc6e0a7c0b32784c1` (961), `crash`
> `0x5797a9ca043029c2` (121). Сценарий `hover_fc` и его golden/replay удалены в T-213
> (`0c85522`, cleanroom удалён; ADR-045: Betaflight 4.5.1 — единственный backend), поэтому
> в `tests/determinism/golden/` и `tests/replays/` — 6 сценариев
> (free_fall/hover/step/terminal/crash/hover_bf). Единый конфиг `hover_bf`:
> `mt_sim_fc_default_config` (High 8k/8k, `FC_GYRO_ICM42688P` + `FC_IMU_INTERNAL`,
> CRSF 250 Гц/16, `tune=0`, T-134), газ `MT_SIM_FC_HOVER_THROTTLE_US=1242`, таймлайн
> `MT_SIM_FC_SCEN_ARM_TICKS=5200` / `_THROTTLE_TICKS=5800`. Fixture
> `tests/fixtures/bf_configurator_e2e_transcript.hex` — LF SHA-256
> `46326c7facbc10c7e8e9238dc50f518c0667a56e37c919d995d5d9146d826f63`
> (T-003-esc_simulation_bluejay, 2027-01-02; ранее T-002-pid-fix `4c81f8f7…1eefae`, `5b2744c`).
> Старые значения (`hover_fc` `0x3aa251d1f7b2bc05`, `hover_bf`
> `0x1de1f2f6b52d129d` и др.) — исторические (T-135/T-146/T-134); сводка и SHA-256 —
> `docs/perf/core_powertrain.md` §T-002-frames-fix.

**Состояние (историческое, T-004/T-010/T-014; актуальное — в шапке выше, 2027-01-02):**
- `src/app/mt_replay.c/.h` — `.mtreplay` v2 writer/reader (заголовок 96 Б, сэмплы 48 Б Q15,
  hash-манифест, трейлер 16 Б, CRC-32C заголовка/файла, чтение v1); формат не изменялся.
- `src/app/mt_sim_main.c` — CLI `--headless --replay <f> [--ticks N] [--hash-every K] [--out file]
  [--platform LABEL] [--scenario {free_fall,hover,step,terminal,crash[,hover_fc|hover_bf]}] [--allow-nan]`,
  `--gen-replay <f>`; сценарные детерминированные входы для 5 сценариев Stage 1 не менялись
  (после T-006 их golden `hover`/`step` обновлены в main, `free_fall`/`terminal`/`crash` не
  (480 000 тиков = 60 с, `hash_every` по умолчанию 100). При `MT_FC_BACKEND=betaflight`
  зарегистрирован сценарий `hover_bf` (T-014; тоже 480 000 тиков = 60 с, `hash_every` 100,
  `hover_bf` не регистрируется (`unknown scenario`, код 2); в betaflight `hover_fc`
- `src/app/mt_sim_fc.c/.h` — app-level адаптер core_physics ↔ fc_sitl (ADR-023/ADR-024):
  - `fc_config`: `struct_size`/`abi_version=FC_SITL_ABI_VERSION`, `master_seed = seed`,
    `profile=FC_PROFILE_HIGH`, `gyro_model=FC_GYRO_IDEAL`, `imu_mode=FC_IMU_INTERNAL`
    (детерминированный шум IMU от seed), `loop_rate_hz=FC_LOOP_8K`, `osd.mode=FC_OSD_MODE_NONE`,
    `bb.enabled=0`, `rx.proto=FC_RX_CRSF`/16 каналов, `board.target="SITL"`,
    `cell_count` из пресета (6S для 5"), `motor_pole_pairs` из пресета (7),
    `vbat_scale=110`, `amperage_scale=400`, `sensor_rot_*` = identity,
    `sensor_sign_gyro={+1,-1,-1}`, `sensor_sign_acc={+1,-1,+1}` (T-011/T-012;
  - RC-ZOH (Betaflight/AETR `rc_us[16]`): roll=1500, pitch=1500, throttle=**1256 мкс**
    (`T_HOVER`, подобрано по 60-с прогону: компенсирует просадку батареи, финал около
    стартовой высоты), yaw=1500; AUX1 (`rc_us[4]`) = 1000 первые 2600 тиков (325 мс —
    `arm_time_ms` ESC 300 мс нулевого газа с валидными кадрами), затем 2000 (ARM).
  - Для desktop-сценария `hover_bf` (T-014) добавлена отдельная функция
    `mt_sim_fc_fill_rc_bf(fc_tick, throttle_us, &rc)`: `MT_SIM_FC_BF_BOOT_TICKS=5200`
    (0.650 с — AUX1=1000, throttle=1000: RX-линк CRSF, RXLOSS-recovery ~0.5 с, калибровка
    гироскопа 500 мс), затем `MT_SIM_FC_BF_ARM_TICKS=600` (AUX1=2000, throttle=1000 — ARM
    при низком газе), с тика `MT_SIM_FC_BF_THROTTLE_TICK=5800` — газ `T_HOVER=1242`. Остальные
    поля (`fc_config`, сенсоры, хеш) — как у `hover_fc`; для `hover_bf` в `run_sim`
    выставляется `fcfg.gyro_model = FC_GYRO_ICM42688P` (реальный чип + полная модель
    шума/вибраций T-015 при `FC_IMU_INTERNAL`).
  - Сенсоры из свежего `cp_state`: `tick` = 0,1,2… (синхронно с внутренним счётчиком FC),
    `gyro_rad_s = st.gyro_body` (FRD, identity по ADR-024 §5), `accel_m_s2 =
    diag(1,1,-1) * st.accel_body` (в покое core_body FRD даёт `(0,0,-g)`, контракт `fc_sitl`
    `valid_mask=GYRO|ACCEL|VBAT|IBAT`, `motor_cmd_applied[4]`, `esc_erpm = st.erpm[4]`,
    `pose`, `temperature_c`, `airspeed_m_s`, `esc_temp_c[4]`.
- **Порядок тика T:** RC-ZOH → `fc_set_rc` → `cp_step` с `cp_esc_input.dshot` из
  `fc_out` предыдущего тика (`dshot_valid=0x0F` после первого `fc_step`; на первом тике
  нулевой вход без валидных кадров) → `fc_sensors` из свежего `cp_state` → `fc_step`
  ровно 1 раз (`tick=0,1,2…`) → `fc_out.dshot` применяется со следующего тика (ZOH) →
  хеш. `cp_step` остаётся FC-агностичным, `motor_cmd` не подменяется.
- **Хеш:** в FC-режиме пишется `sim_state_hash = xxHash64(seed=0)` по 16 Б LE
  `[cp_state_hash(w), fc_state_hash(fc)]` (`mt_put_u64le` из core_math, ADR-023). Формат
  hash-лога v2 и строки (включая tick=0 и финальную) сохранены. Для 5 сценариев без FC
  пишется прежний `cp_state_hash`.
  `-DMT_FC_BACKEND=stub` собирается и проходит 18/18 (T-010; ранее 15/15). Сценарий `hover_fc`
  `MT_FC_BACKEND=betaflight` (`MT_FC_BACKEND_BETAFLIGHT=1`).
- **Артефакты (историческое, T-010 после изменения `fc_state_hash`; актуальные значения —
  шапка файла (2027-01-02) и `docs/perf/core_powertrain.md` §T-002-frames-fix):**
  `tests/replays/hover_fc.mtreplay` (38 528 Б, манифест 4801 хеш),
  `tests/determinism/golden/hover_fc.hashes` (4801 строка, meta
  scenario=hover_fc/hash_every=100/ticks=480000, platform=windows-gcc-local),
  финальный хеш **`0x84808355567409fc`** (до T-010 был `0x9b70b5bed256498a`); SHA-256 реплея
  **`9ba31a19517627a13cb8dcd69516b63950fcf8e9d9bc4a183d88ffe0be7ff658`** (был `12ac0122…`);
  повторная генерация/прогон бит-в-бит совпадают. Сгенерированы после T-006/ADR-024 и
  с betaflight-бэкендом); физические метрики полёта не изменились. *Историческое (T-134/T-135):
  `hover_fc` `0x3aa251d1f7b2bc05`, replay SHA-256 `B5F87A34…E41C`, hashes `1320c31e…e04`
  (LF); `hover_bf` `0x1de1f2f6b52d129d`, replay `22ee2aa1…5d4c`, hashes `976220e1…1f8`.*
  *Актуальные эталоны на 2027-01-02 — в шапке файла (`hover_bf` `0x3df5f957218af683` и др.).*
- `src/app/mt_default_desc.c/.h`, `mt_preset.c/.h` — без изменений в T-004 (взяты из main
  после T-006); сценарий `hover_fc` использует тот же пресет (default 5" или
  `--preset`/`--preset-name`).

**Проверено (T-004/T-006 и актуализация T-010; Windows GCC 16.2.0):**
  `check_symbols_selftest`; T-009 было 18/18, T-004 — 16/16); `run_determinism.py` по 6
  сценариям → OK; повторная генерация реплея/хешей `hover_fc` бит-в-бит совпадает;
- stub: сборка OK, `ctest` **18/18 PASS** (без `det_hover_fc`), `hover_fc` → код 2;
  включая `src/render`); `check_symbols.py --platform windows` OK (6 библиотек, включая
  `render_retro`) для обеих сборок; дизасм-счётчик/порог (A-001) активен;
- 60-с полёт `hover_fc` (default 5", seed=1): управляемый, без краша/respawn (`contact_flags=0`,
  `nan_count=0`); финал: `y=0,020 м`, `vy=-0,893 м/с`, наклон (tilt) `4,24°`, финальные
  `ω_body=(-0,0026,-0,0017,-0,0008) рад/с`, `max|ω|=0,129 рад/с`, диапазон
  `motor_cmd=0…0,278`, `dshot=0…569`, `vbat=24,718 В`, `ibat=4,184 А`, `soc=0,943`;
  траектория: `ymin=-6,089 м`, `ymax=17,851 м`, `vymin=-3,639 м/с` (свободное падение в
  первые 2600 тиков до ARM/ESC arming), `vymax=1,236 м/с` — физические метрики не изменились
  при смене хеша в T-010;
- перф: 60-с прогон 1,104–1,106 с wall/CPU (замер T-004/T-006), `cp_step+fc_step`
  2,210 мкс/тик (бюджеты 25+60) — `docs/perf/mt_sim.md`;
- WASM-гейты `hover_fc` **подтверждены CI** (job `wasm-node`, Emscripten 7.0.5 + Node 24 +
  wabt; `det_hover_fc` в `ctest` 19/19); Linux x64 — также зелёный CI job `ci.yml`
  (T-007; T-010 — см. PR). Историческая запись T-007/T-010: job'ы `linux-arm64` (QEMU) и
  `windows-msvc` позже удалены из CI (`linux-arm64` — `59f9a14`, MSVC — T-213/ADR-045);
  актуальный набор CI — `docs/DEV_SETUP.md`, `docs/handoff/ci_testing.md`.

**Ограничения:**
- ARM-задержка AUX1 = 2600 тиков (325 мс): ESC `arm_time_ms=300` требует 300 мс нулевого
  газа с валидными кадрами, поэтому первые ~0,33 с аппарат в свободном падении
  (`vymin≈-3,64 м/с`, `y≈-2,7 м` к 1 с), затем постоянный газ 1256 выводит Vy к нулю и
  удерживает высоту в пределах `-6…+18 м` за 60 с; rate-режим без altitude hold, медленный
  дрейф наклона/высоты из-за просадки батареи — штатное поведение сценария.
- `hover_fc` не использует входные сэмплы `.mtreplay` v2 (сценарий задаётся CLI, как и для
  остальных 5 сценариев); формат реплея не менялся.
- `docs/handoff/fc_sitl.md` хранит канонические разделы T-006/ADR-024 (микшер, `spin_dir`,
  физические тесты); интеграция T-004 отражена там отдельным разделом.

**Следующий шаг:** T-011…T-015 слиты (vSPI/IMU, OSD/BB, MSP/CLI+CRSF/DShot, IMU-шум и
desktop-сценарий `hover_bf` 60 с — см. раздел ниже); Stage 2 «FC SITL» закрыт по `AUDIT-006`
(2026-12-16, ADR-026). Carry-over: T-016 (GUI e2e / bench-harness / доки), T-017 (Windows
clang-cl), T-018 (MSP DisplayPort, шрифт OSD, capacity, `H Firmware date`); далее Stage 3
(уровни/GL-путь). Golden `hover_fc` при следующих правках

---

## T-014 — desktop Betaflight: детерминированный hover-реплей 60 с (`hover_bf`)

**Состояние:** в `mt_sim` добавлен сценарий `hover_bf` для `MT_FC_BACKEND=betaflight`
`hover_fc`, 5 сценариев Stage 1 и все их golden/хеши не изменялись (`hover_fc` финал
`0x84808355567409fc`). Добавлен патч `0019-host-hal-sitl-yaw-pid.patch` (tuning yaw PID
в `bf_host_init` для SITL-растения, см. `docs/handoff/fc_sitl.md`).

**Сценарий `hover_bf`:**
- RC-таймлайн (`mt_sim_fc_fill_rc_bf`): `[0; 5200)` тиков (0.650 с) — AUX1=1000, throttle=1000
  (RXLOSS-recovery ~0.5 с, калибровка гироскопа 500 мс); `[5200; 5800)` — AUX1=2000,
  throttle=1000 (ARM при низком газе); с тика 5800 — AUX1=2000, throttle=**1242 мкс**
  (`SCEN_HOVER_BF_THROTTLE_US`); roll/pitch/yaw=1500, стики не используются (только
  постоянный RC, ZOH).
- `fc_config` — `mt_sim_fc_default_config` (High 8k/8k, `FC_IMU_INTERNAL`, OSD=NONE, BB off,
  CRSF 16ch, sensor_sign T-011/T-012) + `gyro_model=FC_GYRO_ICM42688P` (реальный ICM-42688P,
  активны шум/вибрации T-015); `master_seed` из реплея (1).
- Порядок тика (ADR-023): RC-ZOH → `fc_set_rc` → `cp_step` с DShot из `fc_out` прошлого тика
  (ZOH) → `fc_sensors` → `fc_step` 8 кГц → `sim_state_hash = xxHash64([cp_state_hash,
  fc_state_hash])` каждые 100 тиков. `fc_tick` синхронен (0,1,2…).
- Метрики 60 с (default 5" пресет, seed=1, ICM42688P/INTERNAL): ARM на тике 5249 (0.656 с),
  далее armed без DISARM; без крашей/respawn (`contact_flags=0`), `nan_count=0`;
  финал: `pos=(-78.472, 12.068, 96.549) м`, `vel=(-2.779, -0.520, 3.503) м/с`,
  `ω_body=(-0.00113, 0.00150, 0.00127) рад/с`, наклон `2.04°`; диапазон
  `y ∈ [-25.813; 14.155] м`, `vy ∈ [-6.995; 1.419] м/с` (первая часть — свободное падение
  до ARM), `max|ω|=0.0026 рад/с`, `tilt_max=2.04°`, `motor_cmd=0…0.3249`,
  `dshot=0…716`, `vbat_min=24.382 В`, `vbat=24.717 В`, `ibat_max=56.520 А`,
  `ibat=4.283 А`, `soc=0.9431`. Горизонтальный дрейф (rate-режим без позиционного
  удержания) — штатное поведение сценария, как у `hover_fc`.
- Артефакты: `tests/replays/hover_bf.mtreplay` (38 528 Б, манифест 4801 хеш, CRC32
  `0xa5da6ed7`, SHA-256 `dc21ee650be0e51464770be19ae9b05ea0d22886473e499c18aa934711ae6deb`),
  `tests/determinism/golden/hover_bf.hashes` (4801 строка, 123 884 Б, meta
  scenario=hover_bf/hash_every=100/ticks=480000, platform=windows-gcc-local, SHA-256
  `6920562be77d297608e523070386bc9da919ae3be4db9d632b4181712b2b360b`), финальный хеш
  **`0xe722f95daebc40a8`**. Повторная генерация и `--replay` (3 прогона) бит-в-бит
  совпадают, манифест проходит.
- CMake/ctest: при `MT_FC_BACKEND=betaflight` зарегистрирован `det_hover_bf`
  (`run_determinism.py --scenario hover_bf`), betaflight ctest = 24/24 (было 23/23);
- Перф (reference Windows, GCC 16.2.0 strict-FP): `cp_step+fc_step` 3.244–3.260 мкс/тик
  (бюджет 25+60=85), полный прогон 60 с (replay + hash-log) 1.588–1.618 с.
- Детерминизм/CI: финальная валидация `hover_bf` (включая совпадение golden с Linux) —
  в CI `betaflight-desktop`; локально Windows reference-сборка (bf-src + патчи 0001–0019)
  даёт 5/5 betaflight-тестов (smoke 126, vspi 136, osd_bb 149, msp 120, imu_noise 109) и

**Ограничения:** golden `hover_bf` платформо-независим концептуально, но сгенерирован на
Windows reference; подтверждение на Linux — CI. Горизонтальный дрейф ~100 м за 60 с — из-за
rate-режима без position hold (как у `hover_fc`). Реальный Betaflight PID/микшер/фильтры не
менялись; в T-014…T-091 отличались только host-настройки (yaw PID P/I = 20/20); в T-092 патч 0019 удалён
(штатные PID), роторное демпфирование/новые golden — см. раздел T-092 ниже.

---

## T-066 — реализация `mt_api_version_string()` (ADR-030 §6)

> **Историческая запись (T-066):** ниже описано состояние на момент T-066 (`"1.1"`/`0x0110`).
> Актуально на 2026-12-30 (T-246): `MT_API_VERSION 0x0120`, `mt_api_version_string()` — `"1.2"`
> (см. `include/mt_api/mt_types.h`, `tests/unit/test_api_version.c`, ADR-043/044).

Добавлен `src/app/mt_api_version.c` — определение `const char* mt_api_version_string(void)`
возвращает строку `"1.1"` (соответствует `MT_API_VERSION 0x0110`), без зависимостей, аллокаций
и времени, C17/WASM-совместимо. В `CMakeLists.txt` добавлена статическая библиотека `mt_api`
(через `mt_add_deterministic_module`), линкуемая в `mt_sim` и `fc_e2e_bridge`; новый тест
`api_version_contract` (`tests/unit/test_api_version.c`) проверяет строку `"1.1"`,
`MT_API_VERSION == 0x0110` и `MT_API_CONTRACT_VERSION == MT_API_VERSION`.
38/38 PASS, stub 37/37 PASS; `check_deps` OK (14), `check_flags` OK (25/23), `check_symbols` OK
(7 библиотек, 48940/47143 инструкции).


---

## T-092 — управление полётом и golden после роторного демпфирования/дефолтных PID Betaflight

**Дата:** 2026-12-19. Патч `0019-host-hal-sitl-yaw-pid.patch` (yaw PID 20/20, T-014) удалён: Betaflight
`kff` roll/pitch = 0; канал PITCH в обеих сборках трактуется как в Betaflight/FPV (высокий стик = нос вниз).
Перегенерированы затронутые эталоны (команды — `docs/DEV_SETUP.md`, `docs/perf/mt_sim.md`):
  `0x84944aeb40f35a46`, `hover_fc` (480000) финал `0x6a8aa9167f7804fd`;
- betaflight: `hover_bf` (480000) финал `0x9de6277f64abd453`.
62/62 (Windows); повторная генерация/прогон реплеев бит-в-бит.

---

## T-126 — единый IMU-профиль в `mt_sim_fc_default_config` и golden `hover_fc`

**Дата:** 2026-12-20. `src/app/mt_sim_fc.c`: `mt_sim_fc_default_config` теперь задаёт
`gyro_model = FC_GYRO_ICM42688P`, `imu_mode = FC_IMU_INTERNAL` для обеих сборок
(CR и BF) — реалистичный детерминированный шум из `master_seed` и калибровка
гироскопа на ARM (~500 мс, как BF). Раньше дефолт был `FC_GYRO_IDEAL + INTERNAL`:
скрытая разница устранена. Явный оверрайд `fcfg.gyro_model = FC_GYRO_ICM42688P`
в `mt_sim_main.c` для `hover_bf` становится избыточным, но безвредным (то же
значение; файл вне зоны задачи).

Тесты задают чистый сенсор явно: `tests/unit/test_flight_control_e2e.c` и
`make_cfg()` в `test_fc_sitl.c` используют `FC_GYRO_IDEAL + FC_IMU_EXTERNAL`;
общий контракт `tests/unit/imu_semantics.h` проверяет обе семантики в сборках

**Golden/replay перегенерированы (одобрено оркестратором, после rebase на
`origin/hy4-p0-parity` a04f9ff с T-128):** `hover_fc` изменил хеши из-за нового
профиля, калибровки и расширенного `fc_state_hash`: tick 0
`0x7fd0b22b934e3bbc` → `0x7db9abfcfc628333`, final `0x2460f92da3643505` →
**`0x1eef63128801fe52`**. Реплей `tests/replays/hover_fc.mtreplay` 38 528 Б,
SHA-256 `f5606671e84e593508c20ba56f4df49104075af963b5fa128d6ea8ebdecc8e0e`;
golden `tests/determinism/golden/hover_fc.hashes` (4801 хеш), SHA-256
`3d12884e0eaf5c71916280d71e1a7f50d215e42e15b51738d210e8b51be675a2`,
`platform=windows-gcc-local`, `replay_crc32=0x2e09a474`.
Команды: `mt_sim --headless --gen-replay tests/replays/hover_fc.mtreplay --scenario
hover_fc --ticks 480000 --hash-every 100` и `mt_sim --headless --replay
tests/replays/hover_fc.mtreplay --out tests/determinism/golden/hover_fc.hashes
--platform windows-gcc-local --scenario hover_fc`. Две независимые генерации и три
replay-прогона байт-идентичны; `run_determinism.py --scenario hover_fc` → OK
(4801 hashes); `det_hover_fc` PASS. `hover_bf` не трогали: `det_hover_bf` PASS.
Локально BF проверен на clang-cl 23.1.3 (не закреплённый 20.1.8) с
`-Wno-error=unused-but-set-global` — финальная приёмка CI.

---

## T-134 (2026-12-21): единые дефолты/таймлайн сценариев hover и golden `hover_fc`

- `src/app/mt_sim_fc.h/.c`: `MT_SIM_FC_HOVER_THROTTLE_US=1242` (единый газ
  hover_fc/hover_bf, hover-hold parity ~1234/1235 мкс, |Δ|=1≤3; 1242 держит
  60-с высоту около стартовой при реалистичном IMU/просадке: CR y∈[-23.2; 9.2],
  BF y∈[-24.0; 4.9] м, без крашей/respawn/NaN); таймлайн сценариев единый
  `MT_SIM_FC_SCEN_ARM_TICKS=5200`, `MT_SIM_FC_SCEN_THROTTLE_TICKS=5800`
  (`fill_rc_bf`); `mt_sim_fc_fill_rc`/`ARM_DELAY_TICKS=2600` удалены.
  `mt_sim_main.c`: hover_fc и hover_bf используют один `mt_sim_fc_default_config`
  (ICM42688P+INTERNAL, tune=0; backend-ветка `gyro_model` удалена), один
  RC-таймлайн и один газ; `fc_msp_bridge.c` — тот же hover.
- Golden по процедуре `docs/perf/mt_sim.md` (двойная генерация + 3 replay):
  `hover_fc` — первый дифф тик 100, финал **`0x3aa251d1f7b2bc05`**, replay SHA-256
  `B5F87A34E5F5B2152CD255C8B24064D1ECA40CC7B9B4BF910B3FF91F43C2E41C`,
  `replay_crc32=0xb38c449d`, hashes SHA-256
  `701F4DA843C45C8B525373A7C46904898F9EE79D8E82E5D50E7DF27246355A58`;
  `hover_bf` бит-в-бит совпал с T-146 (`0x1de1f2f6b52d129d`).
  `det_hover_fc`/`det_hover_bf` PASS; WASM `det_hover_fc` OK (4801 хеш).

---

## T-135 (2026-12-22): фиксация golden/fixtures для `mt_sim` — перегенерация не требовалась

- На текущем коде `task/T-135-parity-freeze` (T-146/T-134/T-144/T-145) все эталоны
  `mt_sim` актуальны: `det_hover` (`0x195ddfcff020b547`), `det_step`
  (`0xd4bd77b9bbf625f1`), `det_hover_fc` (`0x3aa251d1f7b2bc05`), `det_hover_bf`
  (`0x1de1f2f6b52d129d`), `det_free_fall` `0x467187f2a9315499`, `det_terminal`
  `0x827490f4ed74694c`, `det_crash` `0x5e795a66d27d90e8` — PASS без перегенерации.
  (betaflight `mt_sim`, 4801 хеш) → OK; `hover_fc.mtreplay`/`hover_bf.mtreplay` —
  текущие SHA-256 `b5f87a34…e41c` / `22ee2aa1…5d4c` (38 528 Б каждый).
- `tests/fixtures/bf_configurator_e2e_transcript.hex` (LF SHA-256
  `67073ac319d098adc90445bca75f48507c38881522abe776fa30dc7df5009254`) соответствует
  текущему коду: `fc_sitl_bf_msp` — 158/0, повторная `--emit`-эмиссия совпадает
  побайтово после нормализации CRLF (в рабочей копии с CRLF 5332 Б, LF-блоб 5251 Б).
- Актуальные дефолты сценариев — T-134: `MT_SIM_FC_HOVER_THROTTLE_US=1242`, таймлайн
  `MT_SIM_FC_SCEN_ARM_TICKS=5200` / `MT_SIM_FC_SCEN_THROTTLE_TICKS=5800`, общий
  `mt_sim_fc_default_config` (ICM42688P + `FC_IMU_INTERNAL`, `tune=0`). Процедура
  будущей перегенерации не менялась (`docs/perf/mt_sim.md`: двойная генерация + 3 replay).
  1 SKIP), betaflight `ctest -LE "slow|level"` 72 (70 PASS + 2 SKIP), компаратор CR↔BF
  full 560 PASS (Level A 0 / Level B 0), fast 133 PASS (0/0) в обе стороны,
  `check_deps` (14), `check_flags` (32 CR / 141 BF), `check_symbols` (9/77 723 CR,
  10/146 249 BF), `check_mojibake` (706), `py_compile`, `git diff --check` — PASS.
  CI в GitHub не проверялся по указанию PO (один прогон после T-144/T-145/T-135).

## T-003-frames-fix (2027-01-02): перекрёстная валидация пресетов (A-007)

- `src/app/mt_preset.c`: после `map_body`/`map_powertrain` и до `cp_validate` выполняется
  `validate_cross` — согласованность дублирующихся полей `body`↔`powertrain`: `battery_mass_kg`
  vs `battery.mass_kg` (отн. 0.01 %), `arm_pos_m` (1e-5 м), `spin_dir` (точно),
  `prop_radius_m == prop[i].diameter_m/2` (отн. 0.1 %), `arm_len_m ≈ |arm_pos_m[i]|`
  (отн. 0.1 % + 1e-5 м), `motor_count == 4`/длины массивов, невырожденность геометрии и
  соответствие `motor_order` «FR,RL,FL,RR». Ошибка — `MT_ERR_CONFIG` с текстом `cross: ...`.
  Все 6 поставляемых пресетов `presets/drone_*.json` проходят (на момент T-003-frames-fix
  было 5; 6-й, `drone_tinywhoop_75.json`, добавлен T-007-frames-fix; актуально
  `test_presets` 517/0 — `ALL_PRESETS[6]` в `tests/unit/test_presets.c`); негативные тесты —
  `tests/unit/test_presets.c` (на момент T-003 — 269 проверок, 0 fail). `cp_validate` не менялся
  по A-007 (легаси `mt_default_desc` несогласован, A-014); A-013 (`cp_validate`: единый dt
  1/8000) — в `docs/handoff/core_physics.md`.

## T-003-esc_simulation_bluejay (2027-01-02): DShot telemetry RPM (app/web)

- `src/app/mt_app.c`, `src/app/mt_web_runtime.c`: после `mt_sim_fc_default_config` выставляются
  `enable_dshot_telemetry=1`, `enable_rpm_filter=1` (игровое app/web); `mt_sim_fc_default_config`
  и golden `hover_bf` не менялись. `mt_app: OK` дополнен полями `fc_dshot_telemetry=`,
  `fc_rpm_filter=`, `fc_pole_pairs=`.
- RPM-цепочка: `cp_state.erpm` → `mt_sim_fc_fill_sensors` (`esc_erpm`, `esc_temp_c`) → FC →
  `dshotTelemetryState` → `MSP_MOTOR_TELEMETRY` (139); `invalidPct=0` через
  `USE_DSHOT_TELEMETRY_STATS` + `host_dshot_emit_telemetry` (патч 0047 host-HAL), см.
  `docs/handoff/fc_sitl.md`.
- MSP-фикстура `tests/fixtures/bf_configurator_e2e_transcript.hex` перегенерирована `--emit`:
  транскрипт 3253 Б, `diff all` 2065 Б, LF 6919 Б, LF SHA-256
  `46326c7facbc10c7e8e9238dc50f518c0667a56e37c919d995d5d9146d826f63`; `fc_sitl_bf_msp` 313/0,
  `det_hover_bf` PASS без перегенерации.
