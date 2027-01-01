# handoff: web audio (T-259, T-262, T-263)

**Дата:** 2027-01-01. **Задачи:**
- **T-259** — WebAudio-вывод `as_render` (WASM, 48 кГц stereo) и интеграция звука в
  web-рантайм. **Ветка:** `task/T-259-audio-web` (worktree `C:\Temp\fpv-wt-T-259-audio-web`,
  база `main` `bc55483`).
- **T-262** (ADR-049 §4) — web-настройки `motors`/`props` вместо `rotors` (9 полей,
  миграция `fuckpv.audio.v1`, `format_version 1`), `app_web_audio` v1.2 (`prop_gain`,
  `beep_source=SYNTH`, `struct_size=356`), диагностика `mt_web_audio_info` 384 Б / 64 слова
  (`motors_pct`/`props_pct`, `desc_prop_gain_permille`, `desc_beep_source`, `os_factor`),
  качество/профиль/OSF x2/x4/x8 и подавление FC-бипера при `beeps=0`/профиле Off.
  **Ветка:** `task/T-262-audio-layers` (worktree `C:\Temp\fpv-wt-T-262-audio-layers`, база
  `main` `a5b3fb8`). **Модель:** DeepSeek v4.1 Flash, класс T2.
**Зона T-262:** `src/app/app_web_audio.*`, `src/app/mt_web.h`, `src/app/mt_web_runtime.c`,
`web/mt_web_audio.js`, `web/mt_web_app.js`, `CMakeLists.txt` (include `src/audio` для
`mt_web_core`/тестов), `tests/unit/test_web_audio.c`, `tests/unit/test_web_runtime.c`,
`tests/tooling/web_audio_test.js`, `tests/tooling/web_runtime_test.js`,
`tests/e2e/web_audio_e2e.js`, эта документация. `src/audio/**`,
`include/mt_api/audio_synth.h`, ADR, `research/`, `docs/STATUS.md`,
`docs/ORCHESTRATOR_LOG.md` не менялись; использован API v1.2 (T-261).

## 1. Архитектура

- **`src/app/app_web_audio.c/.h`** — приватный чистый слой (без GL/браузера), покрыт unit-тестом:
  - `ui_audio_settings` → `app_web_audio_mix`: `quality` → `as_profile`/`block_frames`,
    `master` → `master_gain`, `beeps`/`beep_profile` → `beep_firmware`/`beep_strength`;
    профили качества: Low x2, Medium x4, High x8, Auto в WASM → Low x2 (desktop-тесты →
    Medium x4); смена профиля доходит до ядра через `as_set_profile` (или `as_init` при
    смене `block_frames`) и обновляет `as__g.os_factor_cur` на границе блока;
  - `app_web_audio_build_desc`: `cp_desc` пресета + настройки → `as_drone_desc` v1.2 (356 Б):
    `prop_dia_m`/`prop_pitch_m`/лопасти/`pole_pairs`/`pwm_khz`/`spin_dir`/позиции роторов из
    пресета; `motors` → `motor_gain` (0 % → `1e-4`), `props` → `prop_gain` (0 % → `1e-4`),
    `wind` → `wind_gain_coeff` (0 % → `1e-6/900`), `beeps`/`beep_profile` →
    `beep_firmware`/`beep_strength` (`beeps=0`/Off → `NONE`), `beep_source=SYNTH`;
    `rpm_max` — оценка RESEARCH-16 `kv * cells * 4.2 * 0.70` (кламп 5000..80000;
    5" ≈ 30.9k, 3" ≈ 54.1k, 7" ≈ 17.6k); diagonal содержит `prop_gain_permille` и
    `beep_source`;
  - `app_web_audio_output_wanted` — условие вывода (enabled, flight, screen=FLIGHT,
    modal=NONE, !loading, visible, !paused, focus или `mute_unfocused=0`);
  - `app_web_audio_fill_telemetry` — телеметрия из `cp_state` (rpm[4], cmd[4], airspeed,
    vbat, ibat, wind_gain=1.0, contact, contact_flags, gyro_body, thrust_n[4];
    `v_ax_m_s[4]` — оценка `-v_body.z` через `mt_world_to_frd`, 0 на земле/в покое);
  - `app_web_audio_impact_event` — фронт физического контакта (`BODY|PROP|GROUND|OBB`,
    trigger-бит игнорируется) или краша; strength из `impact_energy_j` (краш ≥ 0.5),
    surface 0 земля / 1 препятствие / 2 пропеллер; позиция в FRD.
- **`mt_web_runtime.c`** — состояние аудио в `mt_web_rt` (без malloc в горячем пути):
  - `as_init` при `mt_web_rt_init` (после загрузки storage/UI, дескриптор из дефолтного
    пресета) и переинициализация при смене `quality`/профиля (`block_frames` по профилю:
    Low/AUTO-WASM 512, Medium/High 256; `channels=2`, `sample_rate=48000`); повторный
    `as_init` только при смене профиля/block, иначе `as_set_master_gain`/`as_set_profile`
    и `as_set_drone_desc` (двойной буфер API);
  - `rt_audio_sync_from_settings` вызывается из `rt_setup_ui`/init, `mt_web_rt_settings_load`,
    `rt_audio_ui_sync` (события подэкрана «Звук» `0x1600+field`/`0x1621`), `set_preset`,
    `rt_build_scene`, `rt_reset_flight_state`;
  - телеметрия `as_push_telemetry` на каждом 8 кГц тике (`rt_audio_sim_tick` после
    `fc_step`); `as_push_impact` на фронте контакта/краша; `AS_EVENT_STARTUP` при
    `rt_build_scene`/quick restart (сброс `as_reset()` + «подключение аккумулятора»);
    `AS_EVENT_ARM`/`DISARM` по фронту `FC_STATUS_ARMED`; `AS_EVENT_RESPAWN` по фронту
    `CP_STATE_FLAG_RESPAWNED` (плюс `fc_on_respawn` уже в рантайме); `AS_EVENT_BEACON`
    по 600 с симуляции в disarm (далее каждые 2 с, по тикам, не wall clock);
    `as_trigger_beeper(2700 Гц, 200 мс)` на фронт `FC_STATUS_FAILSAFE` (T-262: не
    вызывается при `beeps=0` или `beep_profile=Off` — как desktop);
  - гейт вывода: `mt_web_rt_set_focus`, `mt_web_rt_audio_set_page_state(visible, paused)`,
    события UI/пауза/меню/старт/стоп, `mt_web_rt_frame` — пересчёт `output_active` и
    `as_set_muted(1/0)`; `mt_web_rt_audio_render` отдаёт interleaved `float32[frames][2]`
    из статического буфера (≤ 2048 фреймов) после `as_render` (0 malloc сохраняется);
  - диагностика `mt_web_get_audio_info` (`mt_web_audio_info`, **384 Б** = 64×int32/uint32 +
    `last_error[128]` смещение **256**); T-262: `motors_pct`/`props_pct` (слова 17/18),
    `desc_prop_gain_permille` (59), `desc_beep_source` (62), `os_factor` (63, из
    `as__g.os_factor_cur` — x2/x4/x8);
  - настройки из UI подэкрана «Звук» (события `0x1600+field` для 9 полей и `0x1621`)
    доходят до `as_set_*`/`as_set_drone_desc`/`rt_audio_refresh_gate` и сохраняются в
    `fuckpv.audio.v1`; при `beeps=0`/профиле Off глушится и FC-бипер.
- **`web/mt_web_audio.js`** — UMD-мост (browser: `MTWebAudio`, Node: `module.exports`):
  - создаёт `AudioContext({sampleRate:48000, latencyHint:'interactive'})`; при
    недоступности/неверном sampleRate/ошибке устройства → `mode='unavailable'`, ошибка в
    `status()`, игра и e2e не ломаются; `resume()` по первому жесту (capture
    `pointerdown/mousedown/keydown/touchstart`) и при активации вывода;
  - **AudioWorklet** `mt-web-audio` (`web/mt_web_audio_worklet.js`): main-поток рендерит
    `as_render` блоками 512 фреймов и передаёт готовые `Float32Array` через `MessagePort`
    (transferable, **без SharedArrayBuffer/COOP/COEP**), worklet проигрывает их по
    128-фреймовым квантам, считает underrun/queue и шлёт stats; очередь рассчитана по
    `ctx.currentTime` (цель ≈ 32 мс, не более 8 блоков за тик);
  - **fallback** `ScriptProcessorNode` (`createScriptProcessor(1024, 0, 2)`) при
    отсутствии/отказе `AudioWorklet`/`addModule` (например, старый браузер или среда без
    worklet); в `onaudioprocess` также вызывается `as_render`;
  - `GainNode` с линейным ramp 20/30 мс для плавного mute/resume; при деактивации новые
    блоки не отправляются, очередь доигрывает под ramp; на рестарте worklet-очередь
    очищается (`clear` + generation); `shutdown()`/`stop()`/`beforeunload` закрывают
    `AudioContext` (`contextClosed=true`, state `closed`).
- **`web/mt_web_app.js`/`mt_web_shell.html`** — создание моста после загрузки настроек,
  `audioPageState(visible, paused)` на visibilitychange/pause/resume, `audio.sync()` на
  клавишах/указателе/фокусе, `shutdownAudio()` в `stop()`/`beforeunload`, статус звука в
  строке статуса; в оболочку добавлен `mt_web_audio.js` (worklet подключается из
  `audioWorklet.addModule`), обновлены подсказки/хранилище/ограничения.

## 2. Формат и контракт

- Поток: **48000 Гц, stereo, interleaved float32** (`[L,R,L,R,…]`), блоки `as_render`:
  worklet 512 фреймов (≈10.67 мс), fallback 1024 (≈21.3 мс); максимум C-буфера 2048.
- Новые экспорты WASM: `_mt_web_get_audio_info`, `_mt_web_audio_set_page_state`,
  `_mt_web_audio_sync`, `_mt_web_audio_render`.
- `mt_web_audio_info` (**384 Б / 64 слова**, T-262): индексы 0..63 (все 4-байтные) —
  `struct_size`(0), `initialized`(1), `enabled`(2), `output_active`(3), `muted`(4),
  `paused`(5), `visible`(6), `window_focus`(7), `mute_unfocused`(8), `flight_active`(9),
  `profile`(10), `profile_target`(11), `quality_ui`(12), `channels`(13), `block_frames`(14),
  `sample_rate`(15), `master_pct`(16), `motors_pct`(17), `props_pct`(18), `wind_pct`(19),
  `beeps_pct`(20), `beep_profile_ui`(21), `beep_firmware`(22), `beep_strength`(23),
  `desc_blades0`(24), `desc_pole_pairs0`(25), `desc_pwm_khz0`(26), `desc_spin_dir0`(27),
  `desc_startup_enable`(28), `desc_beacon_enable`(29), `desc_sets`(30), `config_rev`(31),
  `last_error_code`(32), `render_calls`(33), `render_frames`(34), `telemetry_pushes`(35),
  `event_pushes`(36), `impact_pushes`(37), `beeper_triggers`(38),
  `events_startup`(39)/`arm`(40)/`disarm`(41)/`respawn`(42)/`beacon`(43),
  `as_blocks_rendered`(44), `as_events_processed`(45), `as_dropped_events`(46),
  `as_dropped_impacts`(47), `as_underruns`(48), `as_active_voices`(49),
  `as_limiter_blocks`(50), `armed`(51), `startup_sent`(52), `last_event_type`(53),
  `last_impact_milli`(54), `desc_prop_dia_mm`(55), `desc_prop_pitch_mm`(56),
  `desc_rpm_max0`(57), `desc_motor_gain_permille`(58), `desc_prop_gain_permille`(59),
  `desc_wind_gain_coeff_micro`(60), `master_gain_permille`(61), `desc_beep_source`(62),
  `os_factor`(63); далее `char last_error[128]` (смещение 256).
  `web/mt_web_audio.js`: `INFO_WORDS=64`, `INFO_BYTES=384`, индексы `motors_pct`/`props_pct`/
  `desc_prop_gain_permille`/`desc_beep_source`/`os_factor`; `web/mt_web_app.js` показывает
  моторы/пропеллеры/OSF в строке статуса звука.
- Настройки: `fuckpv.audio.v1` (`format_version 1`); пишутся ключи `motors` и `props`;
  старый `rotors` при чтении — fallback для обоих (если новых ключей нет; если задан только
  один новый — второй берёт `rotors`, иначе дефолт 70/100). Маппинг:
  `quality auto/low/med/high` → `AS_PROFILE_AUTO/LOW/MEDIUM/HIGH`,
  `block_frames` 0 (auto) / 512 (low) / 256 (med/high); `master` → `master_gain = pct/100`;
  `motors` → `motor_gain`, `props` → `prop_gain` (0 % → `1e-4`, т.к. 0 в API означает
  дефолт 1.0; раздельность подтверждена тестами); `wind` → `wind_gain_coeff`
  (0 % → `1e-6/900`, минимум > `1e-9`); `beeps`/`beep_profile` → `beep_firmware`
  (`off` или `beeps=0` → `NONE`) и `beep_strength = (beeps+1)/2` (80 % → 40 — дефолт API,
  100 % → 50); `beep_source=SYNTH`; `struct_size=356` (v1.2). Качество на лету:
  изменение `quality` переинициализирует синтезатор при смене resolved-профиля/блока
  (Low/WASM Auto 512, Medium/High 256), иначе вызывает `as_set_profile`; фактический
  `profile_cur`/`os_factor_cur` (Low x2, Medium x4, High x8) проверяются unit-тестом и
  e2e через `os_factor`.

**T-263 (live settings fix):** в `mt_web_rt_audio_sync()` удалён дублирующий
`rt_audio_apply_desc()` (force-sync уже применяет desc; при старом parity двойной
desc-сет обнулял применение). Ядро публикует desc через seqlock с монотонной
64-битной генерацией, поэтому серия изменений настроек при закрытом gate
(`as_set_muted(1)`) без рендера применяется на первом же рендер-блоке после открытия
gate; проверено `test_live_settings_core` в `web_audio_unit` (PASS checks=108, включая
3 изменения подряд и quality HIGH reinit). T-263 (bass HPF 120/140/160 + per-rotor
RPM-гейт) выполнен в ядре и действует в web-выводе; см. `docs/handoff/audio.md` §10.

## 3. Упаковка и проверки

- `scripts/package_web_bundle.py`: `WEB_JS_FILES` + `audio_js`/`audio_worklet_js` в контракте;
  `mt_web_audio.js` и `mt_web_audio_worklet.js` копируются в `web-bundle`, попадают в
  `manifest.json` (SHA-256/размер/категория `wasm`) и в `mt_web_contract.json`.
- `scripts/check_web_bundle.py`: проверяет наличие обоих JS, подключение `mt_web_audio.js`
  в `index.html`, токены моста/worklet (`AudioContext`, `AudioWorkletNode`,
  `createScriptProcessor`, `mt_web_audio_worklet.js`, `_mt_web_audio_render`,
  `_mt_web_get_audio_info`, `AudioWorkletProcessor`, `mt-web-audio`, …) и экспорты
  `_mt_web_get_audio_info`/`_mt_web_audio_*`.
- `CMakeLists.txt`: `app_web_audio.c` в `mt_web_core`, линковка `audio_synth`, новые экспорты
  WASM, цели `test_web_audio` (`web_audio_unit`), `web_audio_js_test`, зависимости бандла;
  `web_audio_e2e.js` запускается вручную (как `browser_e2e.js`/`web_graphics_e2e.js`).

### Фактические проверки (в worktree)

- WASM-сборка (`cmake --preset wasm-release`; цели `mt_web`, `mt_web_bundle`,
  `test_web_audio`, `test_web_runtime`, `test_web_level`) — **PASS**; бандл 49 файлов,
  30 591 182 Б (29.17 MiB), уровни 2 (safe), wasm memory 64/256 MiB, shared=false.
- `node build/wasm-release/test_web_audio.js` — **PASS checks=64**.
- `node build/wasm-release/test_web_runtime.js` — **PASS checks=185**.
- `python tests/tooling/test_web_audio_js.py` / `node tests/tooling/web_audio_test.js` —
  **PASS checks=44** (AudioWorklet-путь, fallback ScriptProcessor, autoplay resume/reject,
  mute/gain ramp, shutdown, unavailable/rate mismatch, ошибки рендера).
- `python tests/tooling/test_web_runtime.py` — **PASS checks=191**.
- `python tests/tooling/test_web_bundle.py --repo-root .` — **PASS checks=83**.
- `python scripts/check_web_bundle.py --bundle build/wasm-release/web-bundle
  --require-levels race_ring,bando --size-report scripts/size_report.py` —
  **OK checks=469**, files=49, 29.17 MiB, core_webgl1=True, ext=[].
- Браузерный e2e `node tests/e2e/web_audio_e2e.js --bundle build/wasm-release/web-bundle
  --out build/wasm-release/web-audio-e2e --timeout 60000` (Chrome headless, SwiftShader) —
  **PASS 23/23**: AudioWorklet 48 кГц, `as_render`/очередь, настройки по умолчанию,
  дескриптор 5" (blades=3, poles=7, pwm=48, dia=130 мм, pitch=117 мм, rpm≈30.9k,
  motor_gain=1000, wind_coeff≈667), телеметрия/STARTUP, пауза/фокус/visibility mute+resume,
  `fuckpv.audio.v1` reload (master=45, rotors=85, wind=30, beeps=20, blheli_s,
  medium→profile=1/block=256, beep_firmware=1, beep_strength=10,
  motor_gain=850, wind_coeff=333, mute_unfocused=0), `enabled=off` (as_set_muted(1),
  output_active=0, игра без ошибок), `stop()` закрывает AudioContext; JS-ошибок 0.
- `python scripts/check_flags.py --compile-commands build/wasm-release/compile_commands.json
  --wasm` — **OK** (143 детерминированных файла, emcc).
- `python scripts/check_deps.py` — **OK** (13 модулей, граф ацикличен).
- `python scripts/check_symbols.py --build-dir build/wasm-release --platform wasm
  --wasm build/wasm-release/web/mt_web.wasm --allow-missing-tools` — **OK** (9 библиотек,
  0 инструкций; `wasm-objdump` в среде отсутствует, поэтому проверка инструкций —
  **PENDING**).
- `python scripts/check_mojibake.py --root .` и `git diff --check` — **OK** (см. итог задачи).

### Фактические проверки T-262 (2027-01-01, worktree `C:\Temp\fpv-wt-T-262-audio-layers`)

- WASM-сборка `cmake --preset wasm-release && cmake --build build/wasm-release -j 4` —
  **PASS**; бандл 49 файлов, 30 627 943 Б (29.21 MiB).
- `ctest --test-dir build/wasm-release -LE slow -j 4` — **87/87 PASS** (107.79 s), включая
  `web_audio_unit`, `web_runtime_unit`, `web_runtime_js_test`, `web_audio_js_test`,
  `web_bundle_unit_test`, `web_bundle_check_test`, `app_audio_unit`, `app_audio_output_unit`,
  `ui_layer_unit`, `audio_synth_unit`, `audio_layers_unit`.
- `node build/wasm-release/test_web_audio.js` — **PASS checks=80**;
  `node build/wasm-release/test_web_runtime.js` — **PASS checks=186**.
- `tests/tooling/web_audio_test.js` — **PASS checks=46**; `tests/tooling/web_runtime_test.js`
  — **PASS checks=194**.
- Браузерный e2e `node tests/e2e/web_audio_e2e.js --bundle build/wasm-release/web-bundle
  --out build/wasm-release/web-audio-e2e --chrome ... --timeout 60000` — **PASS 24/24**:
  дефолты (info 384/64 слов, motors 70 / props 100, motor_gain 700, prop_gain 1000,
  beep_source 0, os_factor 2 = Auto/WASM Low x2), reload `motors=85`/`props=70`/
  `quality=medium` → profile=1/block=256/os_factor=4, legacy `rotors=65`+`quality=high`
  → motors=props=65/os_factor=8/profile=2, сохранённый JSON без `rotors`, enabled=off,
  stop().
- Desktop `ctest --test-dir build/windows-clangcl -LE slow -j 4` — **105/105 PASS**
  (270.37 s); `mt_app_e2e` PASS (1130 проверок).
- `check_flags` wasm OK (143 файла), windows OK (144 файла); `check_mojibake` OK;
  `git diff --check` чисто; `check_symbols` wasm — PENDING (нет `wasm-objdump`).

## 4. Ограничения и что осталось

- **Фактический акустический вывод** в headless Chrome не проверяется: нет/фиктивное
  аудиоустройство; e2e проверяет состояние моста/AudioContext, вызовы `as_render`, очередь,
  счётчики C и отсутствие ошибок. Звук на слух и задержку в реальном браузере нужно
  проверить вручную (T-260/QA).
- **AudioWorklet без SharedArrayBuffer/COOP-COEP**: WASM-сборка однопоточная, поэтому
  worklet не вызывает WASM напрямую; main-поток рендерит блоки и шлёт через MessagePort.
  Очередь ≈32 мс; при длительной остановке main-потока возможны underrun (счётчик в
  worklet stats), fallback ScriptProcessor тоже зависит от main-потока.
- `ScriptProcessorNode` устарел в спецификации, но оставлен как минимальный fallback;
  основной путь — AudioWorklet. При sampleRate контекста ≠ 48000 вывод отключается
  (`unavailable`) — API синтезатора принимает только 48 кГц.
- UI при потере фокуса окна автоматически ставит полёт на паузу (`ui_input.c`), поэтому
  при `mute_unfocused=0` звук всё равно замолкает на паузе/меню; сам гейт
  `mute_unfocused` проверен unit-тестом и e2e до авто-паузы. Это существующее поведение UI,
  не менявшееся в T-259.
- T-262 использует API v1.2 (`as_drone_desc` 356 Б: `prop_gain`, `beep_source=SYNTH`) и
  T-261-ядро (`src/audio/**` не менялось). После слияния волны — ручное прослушивание в
  Chrome/Edge (стартовые писки/тембры/постобработка) и повторный e2e на реальной карте.
- Нули в `as_drone_desc` трактуются API как дефолт (motor_gain/prop_gain/wind/beep_strength),
  поэтому 0 % соответствующих регуляторов маппятся в минимальные ненулевые эпсилоны
  (`1e-4` для motors/props, `1e-6/900` для wind) / `NONE` (beeps=0 или профиль Off);
  см. `app_web_audio.c`.
- `check_symbols` wasm без `wasm-objdump` проверяет только наличие/экспорт библиотек (0
  инструкций) — PENDING на среде с `wasm-objdump`. `git submodule`/копии исходников
  Betaflight/SDL в worktree использованы только для локальной сборки и в коммит не входят.

## 5. Следующий шаг

1. Ревью/приёмка T-259 оркестратором, слияние PR в `main`, прогон CI на `main`.
2. После слияния T-256/T-257 — повторный прогон `web_audio_e2e.js` и ручная проверка звука
   в Chrome/Edge (стартовые писки, arm/disarm, удары, включение/выключение звука,
   смена профиля/громкости, reload).
3. Проверить `check_symbols --wasm` на машине с `wasm-objdump`.
4. T-260 — запись/верификация стартовых писков на железе.
