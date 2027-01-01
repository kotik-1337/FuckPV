# handoff: web audio (T-259)

**Дата:** 2027-01-01. **Задача:** T-259 — WebAudio-вывод `as_render` (WASM, 48 кГц stereo)
и интеграция звука в web-рантайм. **Ветка:** `task/T-259-audio-web` (worktree
`C:\Temp\fpv-wt-T-259-audio-web`, база `main` `bc55483`). **Модель:** DeepSeek v4.1 Flash,
класс T2.
**Зона:** `src/app/mt_web*.c/.h`, `src/app/app_web_audio.c/.h`, `web/**` (аудио JS/Worklet/оболочка),
`scripts/package_web_bundle.py`, `scripts/check_web_bundle.py`, `tests/e2e/web_audio_e2e.js`,
`tests/unit/test_web_audio.c`, `tests/tooling/web_audio_test.js`/`test_web_audio_js.py`,
`CMakeLists.txt` (подключение целей/экспортов), `docs/handoff/audio_web.md`,
`docs/handoff/web_runtime.md` (минимально). `src/audio/*`, `include/mt_api/*`, desktop/UI-файлы,
`research/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` не менялись; T-256/T-257 идут
параллельно, использован только API v1.1 и базовый `as_render`.

## 1. Архитектура

- **`src/app/app_web_audio.c/.h`** — приватный чистый слой (без GL/браузера), покрыт unit-тестом:
  - `ui_audio_settings` → `app_web_audio_mix`: `quality` → `as_profile`/`block_frames`,
    `master` → `master_gain`, `beeps`/`beep_profile` → `beep_firmware`/`beep_strength`;
  - `app_web_audio_build_desc`: `cp_desc` пресета + настройки → `as_drone_desc` v1.1 (348 Б):
    `prop_dia_m`/`prop_pitch_m`/лопасти/`pole_pairs`/`pwm_khz`/`spin_dir`/позиции роторов из
    пресета; `rotors` → `motor_gain`, `wind` → `wind_gain_coeff`,
    `beeps`/`beep_profile` → `beep_firmware`/`beep_strength`; `rpm_max` — оценка RESEARCH-16
    `kv * cells * 4.2 * 0.70` (кламп 5000..80000; 5" ≈ 30.9k, 3" ≈ 54.1k, 7" ≈ 17.6k);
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
    `as_trigger_beeper(2700 Гц, 200 мс)` на фронт `FC_STATUS_FAILSAFE`;
  - гейт вывода: `mt_web_rt_set_focus`, `mt_web_rt_audio_set_page_state(visible, paused)`,
    события UI/пауза/меню/старт/стоп, `mt_web_rt_frame` — пересчёт `output_active` и
    `as_set_muted(1/0)`; `mt_web_rt_audio_render` отдаёт interleaved `float32[frames][2]`
    из статического буфера (≤ 2048 фреймов) после `as_render` (0 malloc сохраняется);
  - диагностика `mt_web_get_audio_info` (`mt_web_audio_info`, 368 Б = 60×int32/uint32 +
    `last_error[128]` смещение 240).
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
- `mt_web_audio_info` (368 Б): индексы 0..59 (все 4-байтные) — `struct_size`, `initialized`,
  `enabled`, `output_active`, `muted`, `paused`, `visible`, `window_focus`,
  `mute_unfocused`, `flight_active`, `profile`, `profile_target`, `quality_ui`, `channels`,
  `block_frames`, `sample_rate`, `master_pct`, `rotors_pct`, `wind_pct`, `beeps_pct`,
  `beep_profile_ui`, `beep_firmware`, `beep_strength`, `desc_blades0`, `desc_pole_pairs0`,
  `desc_pwm_khz0`, `desc_spin_dir0`, `desc_startup_enable`, `desc_beacon_enable`, `desc_sets`,
  `config_rev`, `last_error_code`, `render_calls`, `render_frames`, `telemetry_pushes`,
  `event_pushes`, `impact_pushes`, `beeper_triggers`, `events_startup/arm/disarm/respawn/beacon`,
  `as_blocks_rendered`, `as_events_processed`, `as_dropped_events`, `as_dropped_impacts`,
  `as_underruns`, `as_active_voices`, `as_limiter_blocks`, `armed`, `startup_sent`,
  `last_event_type`, `last_impact_milli`, `desc_prop_dia_mm`, `desc_prop_pitch_mm`,
  `desc_rpm_max0`, `desc_motor_gain_permille`, `desc_wind_gain_coeff_micro`,
  `master_gain_permille`; далее `char last_error[128]`.
- Настройки: `fuckpv.audio.v1` (T-255) без изменения формата; маппинг:
  `quality auto/low/med/high` → `AS_PROFILE_AUTO/LOW/MEDIUM/HIGH`,
  `block_frames` 0 (auto) / 512 (low) / 256 (med/high); `master` → `master_gain = pct/100`;
  `rotors` → `motor_gain` (0 % → `1e-4`, т.к. 0 в API означает дефолт 1.0);
  `wind` → `wind_gain_coeff` (0 % → `1e-6/900`, минимум > `1e-9`);
  `beeps`/`beep_profile` → `beep_firmware` (`off` или `beeps=0` → `NONE`) и
  `beep_strength = (beeps+1)/2` (80 % → 40 — дефолт API, 100 % → 50).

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
- `sun`/`src/audio` слои T-256/T-257 ещё доделываются параллельно; интеграция использует
  API v1.1 (`as_push_telemetry`, `as_push_impact`, `as_push_event`, `as_trigger_beeper`,
  `as_set_drone_desc`) и базовый `as_render`. После слияния T-256/T-257 нужен повторный
  прогон e2e и прослушивание (стартовые писки/тембры/постобработка).
- Нули в `as_drone_desc` трактуются API как дефолт (rotors/wind/beep_strength), поэтому
  0 % соответствующих регуляторов маппятся в минимальные ненулевые эпсилоны/`NONE`;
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
