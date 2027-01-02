# handoff: desktop-вывод звука и интеграция `mt_app` (T-258, T-262, T-263)

**Дата:** 2027-01-01. **Задачи:**
- **T-258** (ADR-048, RESEARCH-16 §7.1/§10/§13) — реальный вывод звука на desktop (SDL3
  Audio), подключение `as_init`/`as_render`/телеметрии/событий/дескриптора дрона к `mt_app`
  и настройкам `app_audio_get()`.
- **T-262** (ADR-049 §4) — настройки `motors`/`props` вместо `rotors` (9 строк UI,
  `settings_audio.json`/`fuckpv.audio.v1` с миграцией старого `rotors`), маппинг в
  `as_drone_desc` v1.2 (356 Б: `prop_gain`, `beep_source=SYNTH`), проверка/проводка
  `quality` → профиль/OSF x2/x4/x8 на лету, обновление сводки/логов и тестов.
**Ветка T-258:** `task/T-258-audio-desktop`; **ветка T-262:** `task/T-262-audio-layers`
(worktree `C:\Temp\fpv-wt-T-262-audio-layers`, база `main` `a5b3fb8`).
**Зона T-262:** `src/app/app_audio.*`, `src/app/app_audio_output.*`, `src/app/mt_app.c`,
`src/ui/ui_audio.c`/`ui_gfx.h`/`ui_text.c`/`ui_draw_screens2.c`/`ui_internal.h`,
тесты `test_ui_layer.c`, `test_app_audio.c`, `test_app_audio_output.c`, `test_mt_app.py`,
`CMakeLists.txt` (include dirs тестов), эта документация и `docs/perf/audio_desktop.md`.
**Не менялись:** `src/audio/**`, `include/mt_api/audio_synth.h`, `docs/adr/*`, `research/`,
`docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, пользовательские JSON.

## 1. Архитектура

```
mt_app.c ──settings(app_audio_get)──► app_audio_output (маппинг/состояние/события)
   │                                      │
   ├─ каждый тик 8 кГц: push_tick ────────┼─► as_push_telemetry (seqlock, main thread)
   ├─ scene_rebind/commit: set_preset ────┼─► as_set_drone_desc (граница блока)
   ├─ load_ready/restart: mark/restart ───┼─► as_reset + отложенные STARTUP/RESPAWN
   ├─ app_audio_ui_sync: apply_settings ──┼─► as_set_master_gain/as_set_profile/as_set_drone_desc
   ├─ update_state (меню/фокус/пауза) ────┼─► as_set_muted + пауза/возобновление устройства
   └─ frame: null-sink насос (headless) ──┴─► as_render
                                              │
                        mt_audio_device (SDL3 AudioStream F32 stereo 48 кГц)
                          └─ get-callback (аудио-поток SDL) → app_audio_output_render
                               → as_render(out, frames, 2) блоками 256/512
                               → SDL_PutAudioStreamData (SDL сам конвертирует в формат устройства)
```

### `src/platform/mt_audio_device.h/.c` (приватный адаптер, без `include/mt_api`)
- `MT_AUDIO_SDL=1` (desktop с SDL3, `MT_HID_BACKEND=desktop`): `SDL_InitSubSystem(SDL_INIT_AUDIO)`
  (если подсистема ещё не поднята — запоминает владение и делает `SDL_QuitSubSystem` при
  destroy), проверка `SDL_GetAudioPlaybackDevices()` (0 устройств → тихий `NULL`),
  `SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, {SDL_AUDIO_F32,2,48000}, cb, dev)`.
  Поток создаётся на паузе; `resume`/`pause` — `SDL_ResumeAudioStreamDevice` /
  `SDL_PauseAudioStreamDevice` + `SDL_ClearAudioStream` (не копить буфер после паузы).
  `destroy`: `SDL_SetAudioStreamGetCallback(NULL)` (дождётся текущего колбэка) →
  `SDL_DestroyAudioStream` (закрывает открытое устройство) → `SDL_QuitSubSystem` при владении.
- Get-callback: только вызов `render()` в фиксированный `scratch[512*2]` (в структуре
  устройства, выделена один раз в `create`), блоками `block_frames` (256/512), и
  `SDL_PutAudioStreamData` (штатный путь SDL3 get-callback; внутренняя очередь/лок SDK — вне
  нашего кода). Своих аллокаций, блокировок, printf и файлового I/O в колбэке нет.
- `MT_AUDIO_SDL=0` (headless/без SDL/Emscripten): заглушка без ссылок на SDL; `create`
  возвращает `NULL`, `last_error()` — текст причины, без падений и runtime-шума.
- Ошибка устройства (`create`/`resume`/`pause`) не фатальна: приложение продолжает работу.

### `src/app/app_audio_output.h/.c` (интеграция и тестируемый маппинг)
- Чистые функции (покрыты unit-тестом без устройства): `app_audio_mapping_from_settings`,
  `app_audio_build_config`, `app_audio_build_desc`, `app_audio_build_telemetry`,
  `app_audio_make_event`, `app_audio_make_impact`, имена/профили/фирмвари.
- Состояние `app_audio_output` встраивается в `app_ctx`: настройки, пресет, отложенные
  события, фронты armed/crashed/respawn/failsafe/bat_cutoff, счётчики, флаг `--no-audio`.
- `start`: `as_init` (48 кГц, 2 канала, `max_voices=64`, профиль/block по качеству,
  `master_gain=master/100`, `flags=0`, `limiter_ceiling=0` → дефолт 0.89), `as_set_drone_desc`,
  `as_set_master_gain`, начальный `as_set_muted(1)`. `--no-audio` → без `as_init`.
- `apply_settings`: при изменении `master` → `as_set_master_gain`; `quality` →
  `as_set_profile`; `rotors/wind/beeps/beep_profile` → пересборка `as_drone_desc` и
  `as_set_drone_desc` (применяется на границе блока); `enabled` → mute/пауза через
  `update_state` (сглаженно внутри синтезатора).
- `update_state`: mute по причине `menu`/`minimized`/`idle`/`disabled`/`focus`
  (`mute_unfocused && focus_lost`); окно/пауза — `as_set_muted` + пауза устройства;
  потеря фокуса — плавный mute без остановки потока; возобновление полёта — unmute+resume;
  отложенные `RESPAWN`/`STARTUP` выдаются только когда звук активен и не приглушён.
- Headless null-sink (устройства нет): при активном нематом полёте кадр «потребляет»
  768 фреймов (3×256 = 16 мс при 48 кГц/60 FPS) через `as_render` — события и телеметрия
  реально обрабатываются синтезатором, детерминированно, без SDL и без wall-clock.
- Логи (stdout, для e2e): `AUDIO_INIT`, `AUDIO_DEVICE state=...`, `AUDIO_DESC ...`,
  `AUDIO_APPLY ...`, `AUDIO_MUTE muted=.. reason=..`, `AUDIO_EVENT type=.. tick=..`,
  `AUDIO_IMPACT strength=.. surface=..`, `AUDIO_BEEPER reason=..`, `AUDIO_SHUTDOWN`.
- В сводку `mt_app: OK` добавлены поля: `audio_device=off|null|sdl3|unavailable|stub|idle`,
  `audio_synth=0|1`, `audio_blocks`, `audio_events`, `audio_dropped_events`, `audio_impacts`,
  `audio_beeps_played`, `audio_telemetry`, `audio_desc`, `audio_apply`, `audio_mutes`,
  `audio_startups`, `audio_muted`, `audio_peak`.
- **T-266 (2027-01-02):** подэкран «Звук» расширен до 10 строк (`audio.oversampling`, ADR-050),
  `AUDIO_INIT`/`AUDIO_APPLY`/`AUDIO_DESC` логируют `oversampling=`/`os_factor=`, в сводку
  добавлены `audio_oversampling` (UI 0..3) и `audio_os_factor` (целевой 0/2/4/8); сценарий
  `audio-settings` настраивает x2 и mute OFF, `settings_audio.json` хранит `"oversampling"`.
  Детали и фактические прогоны — `docs/handoff/audio.md` §12.3/§12.6.

### `src/app/mt_app.c` (минимальные правки)
- `#include "app_audio_output.h"`; `--no-audio` в `app_options`/CLI/usage.
- После загрузки настроек: `app_audio_output_start(..., app_audio_get(&settings.audio), &desc,
  no_audio, headless?0:1, headless?1:0)` — в окне разрешено SDL3 Audio, в headless null-sink.
- `app_scene_commit`: `app_audio_output_set_preset(&ctx->audio_out, &ctx->desc)`.
- `app_load_step_ready`: `app_audio_output_mark_flight_start` (AS_EVENT_STARTUP — «подключение
  АКБ» при входе в полёт после загрузки уровня).
- `app_reset_flight`: `app_audio_output_restart` (`as_reset` + RESPAWN + STARTUP).
- `sim_step_tick` (после `fc_step`): `app_audio_output_push_tick(..., armed, status_flags,
  crash_energy_j)` каждый тик 8 кГц.
- `app_process_frame` (после UI-update, до рендера): `update_state(in_menu, focus_lost,
  sim_minimized, flight_active)` + `frame()` (headless насос). В ветках minimized
  (headless и окно) — `update_state(..., minimized=1)`.
- `app_audio_ui_sync`: после `app_audio_set(...)` — `app_audio_output_apply_settings`.
- `print_summary`: поля `audio_*` (см. выше); `as_get_stats` для blocks/events/dropped/peak.
- `done`: `app_audio_output_shutdown` до `mt_app_sdl_shutdown`.

## 2. Маппинг настроек и телеметрии

### Настройки `ui_audio_settings` (`app_audio_get()`, 9 полей T-262)
Дефолты: enabled=1, master=70, motors=70, props=100, wind=60, beeps=80,
beep_profile=Bluejay, quality=Auto, mute_unfocused=1; шаг 5 %, кламп 0..100.
| Настройка | Куда | Правило |
|---|---|---|
| `quality` Auto/Low/Medium/High | `as_config.profile`, `as_set_profile`, block | Auto→`AS_PROFILE_AUTO` (desktop Medium), Low→`LOW` (block 512), Medium→`MEDIUM` (256), High→`HIGH` (256). Смена профиля на лету через `as_set_profile` (без перезапуска вывода); ядро на границе блока обновляет `profile_cur` и per-layer OSF: Low **x2**, Medium **x4**, High **x8**, Auto desktop→Medium x4 (проверено тестом по `as__g.os_factor_cur`) |
| `enabled` | mute/пауза | 0 → `as_set_muted(1)` + пауза/закрытие вывода (устройство не создаётся); 1 → unmute/resume при активном полёте (применяется через `update_state`) |
| `master` 0..100 % | `master_gain` | `master/100` (0..1) в `as_config.master_gain` и `as_set_master_gain` |
| `motors` 0..100 % | `as_drone_desc.motor_gain` | `motors/100`; при 0 % — `APP_AUDIO_OUTPUT_MIN_GAIN=1e-4` (0 в API = дефолт 1.0); не влияет на `prop_gain` |
| `props` 0..100 % | `as_drone_desc.prop_gain` | `props/100`; при 0 % — `1e-4`; не влияет на `motor_gain` |
| `wind` 0..100 % | `as_drone_desc.wind_gain_coeff` | `(wind/100)/900`; при 0 % — `1e-4/900` (0 в API = дефолт 1/900); `telemetry.wind_gain` = 1.0 + `|wind_world|/6` (кламп 0..2) |
| `beeps` 0..100 % | `beep_firmware`, `startup_beep_enable`, `beacon_enable`, `beep_strength`, beeper | firmware = `beeps>0 ? map(profile) : NONE` (0 % глушит startup/arm/disarm/beacon); enable = `beeps>0 && beep_profile!=Off`; `beep_strength = clamp(round(40*beeps/80), 1..255)` (80 % → 40, 100 % → 50, 0 % → 1); при 0 % `as_trigger_beeper` не вызывается |
| `beep_profile` Off/Bluejay/BLHeli_S | `as_drone_desc.beep_firmware` | `AS_BEEP_FIRMWARE_NONE` (0) / `BLUEJAY` (2) / `BLHELI_S` (1); Off глушит все ESC-события |
| `mute_unfocused` | mute при фокусе | при `focus_lost` и 1 → `as_set_muted(1)` (поток не останавливается — плавное затухание); при 0 звук остаётся; `focus_gained` → unmute |

### Активный дрон (`cp_desc` пресета, `app_scene_commit`/`start`)
| Поле `as_drone_desc` | Источник | 3" cinewhoop | 5" freestyle | 7" long-range |
|---|---|---|---|---|
| `pole_pairs[4]` | `powertrain.motor[i].pole_pairs`, fallback 7 | 7 | 7 | 7 |
| `blades[4]` | `powertrain.prop[i].blades`, fallback 3 | 3 | 3 | 3 |
| `pwm_khz[4]` | константа `APP_AUDIO_OUTPUT_PWM_KHZ=24` (Bluejay) | 24 | 24 | 24 |
| `spin_dir[4]` | `body.spin_dir[i]`: `+1→0 (CW)`, `-1→1 (CCW)` | 0,0,1,1 | 0,0,1,1 | 0,0,1,1 |
| `rotor_pos_frd[4][3]` | `body.arm_pos_m[i][0..2]` | из пресета | из пресета | из пресета |
| `rpm_max[4]` | 0 → дефолт 40000 | 40000 | 40000 | 40000 |
| `prop_dia_m` | `powertrain.prop[0].diameter_m`, fallback 0.127 | 0.0762 | 0.12954 | 0.1778 |
| `prop_pitch_m` | `powertrain.prop[0].pitch_m`, fallback 0.075/0.114/0.127 по диаметру | 0.0635 | 0.11684 | 0.0889 |
| `motor_gain`, `prop_gain`, `wind_gain_coeff` | из настроек (таблица выше) | из настроек | из настроек | из настроек |
| `beep_firmware/strength/startup/beacon`, `beep_source` | из настроек (таблица выше) | из настроек | из настроек | из настроек |
| `frame_mode_*`, `wind_lp_*`, `whistle_*`, `esc_gain`, `beacon_delay_s`, `melody` | 0 → дефолты контракта | дефолты | дефолты | дефолты |

`struct_size = sizeof(as_drone_desc)` (**356, v1.2**), `beep_source = AS_BEEP_SOURCE_SYNTH`
(`0`, встроенный синтез T-261), `_reserved` = 0. При смене пресета/дрона дескриптор
пересобирается в `app_scene_commit`; настройки — сразу по `AUDIO_CHANGE`
(применение синтезатором на границе блока). Логи: `AUDIO_CHANGE`/`AUDIO_APPLY` содержат
`motors`/`props`/`motor_gain`/`prop_gain`; `AUDIO_DESC` содержит `beep_source`, `prop_gain`;
сводка `mt_app: OK` — `audio_motors`/`audio_props` (вместо `audio_rotors`).

**T-262 — как это применяется на лету:** `app_audio_output_apply_settings` при каждом
изменении настроек вызывает `as_set_master_gain` (master), `as_set_profile` (quality →
profile/OSF), пересобирает `as_drone_desc` (`motors`/`props`/`wind`/`beeps`/`beep_profile` →
`as_set_drone_desc`), а `enabled`/`mute_unfocused` срабатывают через `update_state` →
`as_set_muted`/пауза. `as_set_profile` не перезапускает вывод: ядро на границе блока
меняет `profile_cur` и пересчитывает дециметоры слоёв (`Low x2 / Medium x4 / High x8`,
`Auto` → Medium x4 на desktop), что подтверждено unit-тестом
`test_app_audio_output` (доходит до `as__g.profile_cur`/`as__g.os_factor_cur`).

**T-263 (live settings fix):** обмен `as_drone_desc` в ядре переведён с parity
double-buffer (`desc_requested` 0/1) на seqlock с монотонной 64-битной генерацией
(`desc_seq`/`desc_applied`), поэтому серия изменений настроек в меню/паузе больше не
теряет последний desc; первый же рендер-блок после возобновления применяет последние
master/profile/desc. Desktop-путь `app_audio_output_apply_settings` (master/profile/desc,
mute/пауза через `update_state`) проверен тестом `test_live_settings_paused_menu`
(`app_audio_output_unit`: OK 223 checks, включая `as_reset`/`mark_flight_start` и
`set_preset`). T-263 (bass HPF 120/180/210 + per-rotor RPM-гейт) выполнен в ядре
и автоматически действует в desktop-выводе; см. `docs/handoff/audio.md` §10.

### Телеметрия (`cp_state` → `as_telemetry`, каждый тик 8 кГц)
- `rpm[i]` ← `motor_cmd_applied`? нет: `st.rpm[i]` (кламп ±40000, NaN→0); `cmd[i]` ←
  `st.motor_cmd_applied[i]` (0..1, NaN→0); `airspeed_m_s` ← `st.airspeed_m_s` (0..80);
  `vbat_v` ← 0..30; `ibat_a` ← 0..200.
- `wind_gain` ← `clamp(1 + |wind_world|/6, 0..2)`; `contact` ← 1 при
  `CP_STATE_FLAG_CONTACT`/`contact_flags!=0`; `contact_flags` ← `st.contact_flags`;
  `gyro_body[3]` ← `st.gyro_body` (NaN→0); `ambient=0`.
- `thrust_n[i]` ← `st.thrust_n[i]` (0..50); `v_ax_m_s[i]` ← `st.v_i_m_s[i]`
  (если NaN/≤0 — fallback `airspeed_m_s`, 0..80).
- `tick` — счётчик тиков `mt_app` (диагностический, в синтезе не используется; wall-clock нигде
  не применяется).

### События/удары/бипер
- `AS_EVENT_STARTUP`: при завершении загрузки уровня/старте полёта (`app_load_step_ready` →
  `mark_flight_start`, `as_reset` + отложенный STARTUP; выдаётся после снятия mute при
  активном полёте) — «подключение АКБ» в сценарии меню → пресет → уровень → полёт.
- `AS_EVENT_ARM`/`AS_EVENT_DISARM`: фронты `FC_STATUS_ARMED` после `fc_step`.
- `AS_EVENT_RESPAWN`: фронт `CP_STATE_FLAG_RESPAWNED`; при рестарте (R/`app_reset_flight`) —
  `as_reset` + RESPAWN + STARTUP.
- `as_push_impact`: фронт `CP_STATE_FLAG_CRASHED` (сила =
  `clamp(impact_energy_j/crash_energy_j, 0.25..1)`, позиция — `last_contact_point - pose.pos`,
  повёрнутая в FRD `mt_quat_unrotate_vec3`, surface 0 земля/1 препятствие по нормали) с
  cooldown 800 тиков (100 мс симуляции); также рост `impact_energy_j` > 0.25 Дж без краша
  (касания/удары, cooldown 400 тиков). Без wall-clock и без таймеров.
- `as_trigger_beeper`: фронт `FC_STATUS_FAILSAFE` (1000 Гц, 120 мс) и
  `CP_STATE_FLAG_BAT_CUTOFF` (800 Гц, 120 мс) — только по существующим событиям состояния
  FC/батареи; при `beeps=0`/`beep_profile=Off` подавляется. `AS_EVENT_BEACON` не
  выдумывается: в `mt_app` нет существующего события/таймера маяка, API готов для T-256/259.

## 3. Изменения CMake
- Desktop-ветка SDL3 (не Emscripten): `SDL_AUDIO ON` (в конфигурации видны аудиодрайверы
  `disk dsound dummy wasapi`). Для Emscripten SDL3 не собирается, `MT_AUDIO_SDL=0`.
- Новая цель `mt_audio_device` (статика): для desktop с SDL линкует `SDL3-static` и
  `MT_AUDIO_SDL=1`; для headless-nosdl/без SDL/Emcripten — `MT_AUDIO_SDL=0` (stub).
- `mt_app`: добавлен `src/app/app_audio_output.c`, линкует `audio_synth mt_audio_device`.
- Новый unit-тест `test_app_audio_output` (`tests/unit/test_app_audio_output.c` +
  `app_audio_output.c` + `mt_audio_device.c` с `MT_AUDIO_SDL=0`, линк `audio_synth core_math`);
  ctest `app_audio_output_unit`.

## 4. Проверки (факт, 2027-01-01, Windows 10/11 x64, clang-cl 23.1.3)
- Конфигурация `windows-clangcl`: `cmake --fresh --preset windows-clangcl -DCMAKE_CXX_COMPILER=clang-cl`
  (см. отклонения); SDL `Audio: ON`, драйверы `disk dsound dummy wasapi`. Сборка `mt_app` —
  PASS (включая SDL3 Audio и `mt_audio_device`).
- Сборка `windows-headless-nosdl` (`MT_ENABLE_SDL=OFF`): `mt_app`, `test_app_audio_output` — PASS.
- `ctest -R "mt_app_smoke|mt_app_e2e|app_audio|audio_synth|headers_compile|api_version"`
  (`windows-clangcl`): **7/7 PASS**: `mt_app_smoke` 9.66 s, `mt_app_e2e` 149.86 s (1121 проверка),
  `headers_compile`, `audio_synth_unit`, `app_audio_unit`, `app_audio_output_unit` (181 проверка),
  `api_version_contract`.
- `ctest --test-dir build/windows-headless-nosdl -R "mt_app_smoke|app_audio_output"`: **2/2 PASS**
  (8.29 s / 0.01 s).
- Headless-факты: меню 60 кадров (5"): `audio_device=null audio_synth=1 audio_blocks=0
  audio_muted=1 audio_startups=0`, `AUDIO_INIT ok=1 profile=255 block_frames=256 master_gain=0.70`,
  `AUDIO_DEVICE state=null headless=1`, `AUDIO_DESC prop_dia=0.12954 prop_pitch=0.11684 blades=3
  pole_pairs=7 pwm_khz=24 beep_fw=2 beep_strength=40 startup=1 beacon=1 motor_gain=1.0000
  wind_coeff=0.00066667`.
  Старт полёта 5" 130 кадров: `AUDIO_EVENT type=startup` (tick=1199) → `type=arm` (tick=6316),
  `audio_blocks=366 audio_events=2 audio_telemetry=16267 audio_dropped_events=0 audio_peak=0.3937
  audio_startups=1`.
  3": `prop_dia=0.07620 prop_pitch=0.06350`; 7": `prop_dia=0.17780 prop_pitch=0.08890`
  (значения `pitch_m` из `presets/drone_7_longrange.json`).
  `--scenario audio-settings` (T-255): `AUDIO_APPLY ... quality=1 ... profile=0` (Low),
  `AUDIO_DESC ... beep_fw=1 beep_strength=38 ... motor_gain=0.9500 wind_coeff=0.00072222`
  (rotors 95 %, wind 65 %), `--no-save` не создал `settings_audio.json`.
  `--no-audio`: `AUDIO_INIT ok=0 reason=no-audio`, `audio_device=off audio_synth=0`, событий/дескриптора
  нет, rc=0.
- `check_deps.py --root . --modules modules.json`: OK (13 модулей, граф ацикличен; warning
  про отсутствующий `src/platform/fs` — прежний).
- `check_flags.py --compile-commands build/windows-clangcl/compile_commands.json`: OK (144
  детерминированных файла, компилятор clang-cl).
- `check_symbols.py --build-dir build/windows-clangcl --platform windows`: OK (9 библиотек,
  149058 инструкций).
- `check_mojibake.py --root .`: OK (981 файл, бинарных пропущено 175).
- `git diff --check`: чисто.

## 4a. Проверки T-262 (фактические)

- `ui_layer_unit` — **OK (2984 checks)**: 9 строк, порядок/подсказки/дефолты
  (`motors 70`, `props 100`), шаги, отключение rows 1..8 при `enabled=off`, отрисовка
  всех 9 строк.
- `app_audio_unit` — **OK (62 checks)**: defaults/clamp/step 9 полей, JSON пишет
  `motors`/`props` без `rotors`, миграция `rotors` (оба; только один новый + fallback;
  новые ключи приоритетнее), callback-поля.
- `app_audio_output_unit` — **OK (198 checks)**: маппинг 9 полей, 0 % → `1e-4`,
  раздельность `motors`/`props` (cross-gain), достижение `as__g.desc_cur`/`profile_cur`/
  `os_factor_cur` (High x8, Low x2, Medium x4, Auto desktop x4), `beep_source=SYNTH`,
  `struct_size=356`, `beeps=0` → `beep_firmware=NONE` и подавление бипера.
- `mt_app_smoke` — PASS (6.25 s); `mt_app_e2e` — **PASS (1142 проверки, 118.03 s)** (T-266):
  UI-сценарий `audio-settings` на 10 строках (`master=75`, `motors=65`, `props=95`,
  `wind=65`, `beeps=75`, BLHeli_S, quality Low → `profile=0`/`block=512`, oversampling x2,
  mute OFF), reload с `audio_oversampling=1`/`audio_os_factor=2`, legacy `rotors` →
  `motors=props=85` без перезаписи файла (Auto OS), новые ключи +
  `quality=High` → `profile=2`/`block_frames=256`/`master_gain=0.50`, `beeps=0` →
  `beep_fw=0`/`beep_strength=1`/`startup=0`/`beacon=0` (legacy-файл без oversampling → Auto).
- Полный default-набор Windows: `ctest --test-dir build/windows-clangcl -LE slow -j 4` —
  **105/105 PASS** (270.37 s). WASM: `ctest --test-dir build/wasm-release -LE slow -j 4`
  — **87/87 PASS** (107.79 s). Браузерный e2e `web_audio_e2e.js` — **PASS 24/24**.
- Гейты: `check_flags` windows OK (144 файла), wasm OK (143 файла); `check_mojibake`
  OK (1002 файла); `check_deps` OK (13 модулей); `check_symbols` windows OK (10 библиотек,
  154370 инструкций); wasm `check_symbols` — PENDING (нет `wasm-objdump`);
  `git diff --check` чисто.

## 5. Отклонения/ограничения
- **`pwm_khz=24`** для `as_drone_desc` задан константой (Bluejay, требование T-258);
  `powertrain.esc[].pwm_khz=48` из пресетов — параметр физики/ESC-модели, в аудио-дескриптор не
  переносится (отмечено, при необходимости меняется одной константой `APP_AUDIO_OUTPUT_PWM_KHZ`).
- **`prop_pitch_m` 7"** берётся из пресета `drone_7_longrange.json` = **0.0889 м** (не 0.127):
  fallback 0.075/0.114/0.127 применяется только при отсутствии/нулевом `pitch_m`.
- **Нулевые регуляторы (T-262)**: `motor_gain=0`, `prop_gain=0`, `wind_gain_coeff=0` в API
  v1.2 означают дефолт (1.0 / 1.0 / 1/900), поэтому для 0 % передаются минимальные ненулевые
  значения `1e-4` / `1e-4` / `1e-4/900` (0 % на слух ≈ тишина соответствующего слоя; в ядре
  `motor_gain` и `prop_gain` независимы). `beeps=0` и `beep_profile=Off` дополнительно
  маппятся в `beep_firmware=NONE` (глушит startup/arm/disarm/beacon) и подавляют
  FC-бипер (`as_trigger_beeper`).
- **Миграция `rotors` (T-262)**: `settings_audio.json`/`fuckpv.audio.v1` версии 1 теперь
  пишут `motors` и `props`; при чтении старый `rotors` — fallback для обоих (если нового
  ключа нет; при наличии только одного нового второй берёт `rotors`, затем дефолт).
  Файл без изменений не перезаписывается.
- **T-256/T-257** идут параллельно: использован `as_render`/API v1.1 каркаса T-254; `src/audio/*`
  и `include/mt_api/*` не менялись. Новые слои/постобработка подключатся без изменений интеграции.
- **Beacon**: `AS_EVENT_BEACON` не генерируется (нет существующего события/таймера маяка в
  приложении; «без выдуманных таймеров»); FC buzzer — только failsafe/bat_cutoff по фронтам.
- **Реальный звук на устройстве**: компиляция SDL3 Audio и headless/null-sink-путь проверены;
  ручное прослушивание на реальной звуковой карте в этой среде — **PENDING** (T-260/PO).
- **CMake configure x64**: `windows-clangcl` без `-DCMAKE_CXX_COMPILER=clang-cl` падает на
  `enable_language(CXX)` в `third_party/SDL/CMakeLists.txt` (Windows-ветка SDL3), т.к. C —
  clang-cl (MSVC-like), а CXX подхватывается как GNU clang. В main-кэше CXX уже был `clang-cl`.
  Пресеты (`CMakePresets.json`) вне зоны T-258 и не менялись; для чистого configure нужно
  передавать `-DCMAKE_CXX_COMPILER=clang-cl` (вопрос оркестратору — добавить в пресет/CI).
- `as_stats.cpu_load`/`max_block_us` в T-254 пока 0 (wall-clock не в синтезаторе); замер
  реального аудио-колбэка — PENDING/`docs/perf/audio_desktop.md`.
- `windows-x86-clangcl` в этой сессии не собирался (проверены `windows-clangcl` и
  `windows-headless-nosdl`); Emscripten-ветка не включает SDL_AUDIO по условию `NON EMSCRIPTEN`
  и `MT_HID_BACKEND=web`.

## 6. Следующий шаг
1. Ревью/приёмка T-258; после слияния T-256/T-257 повторить smoke/e2e (слои и постобработка
   подхватятся через тот же API без правок интеграции).
2. Ручная проверка на реальной звуковой карте (Windows WASAPI/DirectSound): стартовые писки,
   arm/disarm, тон моторов/ветра, удары, плавность mute/фокус/пауза; замер `as_render` в
   аудио-колбэке (T-260).
3. T-259 (web): WebAudio/AudioWorklet по аналогии с `app_audio_output` (маппинг настроек уже
   общий через `app_audio_get`/`ui_audio_settings`).
4. Решить с оркестратором вопрос `CMAKE_CXX_COMPILER=clang-cl` в `windows-clangcl` пресете/CI.
