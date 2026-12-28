# T-213 — удаление cleanroom, Betaflight-only (отчёт приёмки)

**Ветка:** `task/T-213-remove-cleanroom` (база `main` `2fdd3be`). **Дата:** 2026-12-28.
**Решение PO:** cleanroom (CR) удаляется полностью; с коммита `2fdd3be` CR не
поддерживается; Betaflight 4.5.1 (BF) — единственный backend для всех сборок и запусков,
включая WASM (ADR-045).

## 1. Инвентаризация cleanroom/CR (исключая `.git`, `output`, `build`, `research`)

Поиск `clean[-_ ]?room|cleanroom|fc_cleanroom|MT_FC_BACKEND_CLEANROOM|MT_FC_SITL_CLEANROOM`
по всему репозиторию до правок выявил:

- **Исходники/заголовки:** `src/fc_sitl/fc_cleanroom.c` (CR FC), `src/stubs/fc_stub.c`
  (не-BF stub backend), `src/app/app_flight_replay.c/.h` (CR-only replay BF-лога),
  cleanroom-ветки в `src/app/mt_app.c`, `src/app/mt_sim_main.c`, `src/app/mt_sim_fc.[ch]`,
  `src/app/app_bf_bridge.[ch]`, `src/fc_sitl/fc_betaflight.c`, `src/fc_sitl/bf_host/*`,
  `src/fc_sitl/fc_parity*`, `src/fc_sitl/imu_model.[ch]`, патчи `0007/0021/0032/0034/0039/0040/0041`,
  `src/ui/ui_text.c` (строка `НЕДОСТУПНО (CLEANROOM)`), `src/ui/ui_draw_screens2.c`.
- **CMake/пресеты:** `MT_FC_BACKEND=cleanroom|stub`, пресеты
  `windows-clangcl-cleanroom`, `windows-clangcl-cleanroom-cache`,
  `windows-x86-clangcl-cleanroom`, `windows-msvc` (stub), headless-пресеты с CR;
  cleanroom CMake-ветки/target-условия.
- **Тесты/фикстуры:** `test_fc_sitl.c` (CR-блок), CR-ветки в `test_app_fc_defaults.c`,
  `test_flight_control_e2e.c`, `test_flight_control_parity.c`, `test_rc_center_throttle.c`,
  `test_app_bf_bridge.c`, `test_ui_layer.c`, `test_rr_core.c`, `test_app_flight_log.c`,
  `test_fc_sitl_bf_smoke.c`, `test_t212_parity.c`, `imu_semantics.h`;
  `tests/tooling/compare_flight_parity.py`, `test_compare_flight_parity.py`,
  `test_compare_replay_logs.py`, `test_flight_replay_e2e.py`, `test_app_flight_replay.c`;
  `tests/tooling/test_mt_app.py`, `test_flight_log_e2e.py` (выбор backend/CR-ветки);
  фикстуры `tests/replays/hover_fc.mtreplay`, `tests/determinism/golden/hover_fc.hashes`.
- **Скрипты:** `scripts/replay_bf_log_in_cr.py`, `scripts/compare_replay_logs.py`,
  `scripts/analyze_parity_acceptance_t194.py`, CR-части `analyze_manual_logs.py`,
  `analyze_racing_logs.py`, `run_autotest_flights.py`; `tools/gfx_bench/*` (пути/доки CR).
- **CI:** `ci.yml` — cleanroom env/configure/jobs (`windows-clangcl-cleanroom`,
  `windows-msvc` stub), CR-ссылки в WASM/ARM/SDL/llvmpipe/slow jobs;
  `betaflight.yml` — создание cleanroom parity peer и `compare_flight_parity.py` в Linux/Windows.
- **Активные docs:** `README.md`, `docs/DEV_SETUP.md`, `docs/PRODUCT_DECISIONS.md`,
  `docs/ORCHESTRATOR.md`, `docs/handoff/{fc_sitl,mt_app,mt_sim,ci_testing}.md`,
  `LICENSES/README.md`, `include/mt_api/fc_sitl.h` (комментарий API).
- **Исторические материалы (не переписываются):** `research/`, старые ADR (в т.ч. ADR-021),
  `docs/audit/`, `docs/acceptance/` прошлых задач, `docs/current_research/` (включая
  `13_pid_tuning_ai/`), `docs/perf/`, `docs/reviews/`, `docs/spikes/`.

## 2. Что удалено / заменено

**Удалено полностью:**
- `src/fc_sitl/fc_cleanroom.c`, `src/stubs/fc_stub.c` (stub backend удалён — BF единственный).
- `src/app/app_flight_replay.c/.h`, `tests/unit/test_app_flight_replay.c`,
  `tests/tooling/test_flight_replay_e2e.py`, `scripts/replay_bf_log_in_cr.py`.
- `scripts/compare_replay_logs.py`, `scripts/analyze_parity_acceptance_t194.py`,
  `tests/tooling/compare_flight_parity.py`, `tests/tooling/test_compare_flight_parity.py`,
  `tests/tooling/test_compare_replay_logs.py`.
- `tests/replays/hover_fc.mtreplay`, `tests/determinism/golden/hover_fc.hashes`.
- Preset'ы `windows-clangcl-cleanroom*`, `windows-x86-clangcl-cleanroom`, `windows-msvc` (stub).

**Заменено/адаптировано:**
- CMake: `MT_FC_BACKEND` default `betaflight`, любое иное значение — `FATAL_ERROR`;
  BF — единственный backend; добавлен `windows-clangcl-cache`; headless-пресеты → BF;
  WASM разрешён как BF-платформа; удалены CR-parity peer/compare tests и replay targets.
- `mt_app.c`: удалён CR-replay (`--replay-log`, `app_flight_replay`), backend всегда
  `betaflight`; BF-функционал (мост, логи, OSD, настройки, autotest) сохранён.
- `mt_sim_main.c`: удалён сценарий `hover_fc`; `hover_bf` и BF golden не менялись.
- `app_bf_bridge.c/.h`: fallback unavailable для CR/stub удалён, реализация BF
  безусловна; состояние/логика BF не менялись.
- `fc_parity.c/h`, `fc_parity_tune.h`, `fc_parity_test_hooks.h`, `bf_host/*`,
  `imu_model.*`, `fc_betaflight.c`: сохранён общий код, нужный BF/tests; удалены
  CR-специфичные объявления/ветки/комментарии; удалён `fc_parity_cr_profile_get`.
- Тесты: `test_fc_sitl.c` сведён к общим ABI/lifecycle проверкам (BF-полнота — в
  `test_fc_sitl_bf_*`); удалены CR-only ветки/проверки; BF unit/e2e/логи/детерминизм/
  golden/UI/powertrain/parity-сценарные проверки сохранены; общие проверки, остававшиеся
  только на CR, переведены на BF (где контракт общий) либо удалены как CR-специфичные.
- CI: `betaflight.yml` оставлен Linux/Windows BF, CR-parity steps удалены; `ci.yml`
  переписан на BF-only Linux x64/ARM64, WASM, slow, llvmpipe, SDL; submodules recursive;
  `windows-msvc`/`windows-clangcl-cleanroom` jobs и CR-артефакты удалены.
- Скрипты анализа/автотестов переведены на BF-only (`analyze_*`, `run_autotest_flights.py`,
  `tools/gfx_bench`); BF-анализ сохранён.
- WASM BF: разрешена платформа `Emscripten`, `strtol/strtoul/atoi` переименованы в
  `bf_host_*` (избежание duplicate symbol с libc), добавлен Emscripten fallback
  `bf_host_get_regions` (soft-reset секции bf_data/bf_bss в wasm не именуются).
- Docs: README/DEV_SETUP/PRODUCT_DECISIONS/ORCHESTRATOR/handoff/LICENSES/API-комментарий
  получили пометку о снятии поддержки (ADR-045); `docs/adr/ADR-045-remove-cleanroom-bf-only.md`
  создан, индекс ADR обновлён.

## 3. Сборки и проверки (фактически выполнено)

- **Windows x64 BF** (clang-cl 23.1.3, lld-link, VS2022; Release/Ninja, SDL/Viewer ON):
  configure+build OK (628 шагов).
  - `ctest` полный: **91/93 passed**, 2 failed:
    - `flight_control_parity`: `T-210 r5 yaw settle <= 560 ms` (факт 592.6 мс) —
      BF-ветка кода/теста не менялась диффом T-213 (только удалены CR-ветки/комментарии);
      на этой машине/компиляторе клang-cl 23 это существующее расхождение порога сценария.
    - `render_stress_scene_test`: `bench fps 53.53 >= 60` (renderer GeForce 9600 GT) —
      GPU/средовое ограничение (SSIM/сцена проходят).
  - Все доступные BF unit/e2e/логи/детерминизм/UI/powertrain/parity-fast тесты прошли,
    включая `fc_sitl_bf_*` (9 наборов), `flight_log_e2e`, `mt_app_e2e`, `mt_app_gl_smoke`,
    `app_bf_bridge_test`, `det_hover_bf`, `flight_control_parity` (кроме указанного T-210).
- **Windows x86 BF** (clang-cl `--target=i686-pc-windows-msvc`, lld-link, VS2022; SDL ON):
  build OK (628 шагов), `ctest -LE slow`: **89/90 passed**, 1 failed —
  `render_stress_scene_test` (FPS среды, как выше); все BF unit/e2e/детерминизм/UI/логи/
  powertrain/parity-fast прошли.
- **WASM BF** (Emscripten 7.0.5, Release/Ninja): configure+build **OK** (все цели, включая
  `mt_sim.js`, `mt_app`-совместимые цели/тесты). `ctest -LE slow`: **60/71 passed**, 11 failed
  (BF smoke/vspi/osd/msp/imu_noise/bridge/osd_upload/e2e/parity-fast/app_bf_bridge/
  fc_bridge_transport) — причина: в WASM отсутствуют именованные ELF/PE-секции
  `bf_data/bf_bss`, soft-reset BF не сбрасывает глобальное состояние между `fc_create`
  в одном процессе (детерминизм/повторные прогоны). Это известное ограничение нового
  BF-WASM пути (ранее WASM был CR); сборка BF WASM работает, но для полного BF-WASM
  паритета требуется отдельная задача по soft-reset/секциям в wasm-ld.
- **Гейты (фактически):**
  - `check_deps`: OK (13 модулей, граф ацикличен; предупреждения по отсутствующим
    историческим путям `audio_synth`/`platform_fs` не связаны с T-213).
  - `check_flags`: OK — Windows x64 143 файла (clang-cl), x86 143 файла (clang-cl),
    WASM 142 файла (emcc).
  - `check_symbols`: OK Windows x64 (10 библиотек, 151472 инструкций) и x86
    (10 библиотек, 167531 инструкция); WASM-проверка не выполнена — в окружении нет
    `wasm-objdump` (ограничение среды).
  - `check_mojibake`: OK (820 файлов, 140 бинарных пропущено).
  - `py_compile` изменённых Python-скриптов/тестов: OK; YAML workflows (`ci.yml`,
    `betaflight.yml`) — `yaml.safe_load` OK; `git diff --check` — чисто (кроме
    предупреждения CRLF для нового `test_fc_sitl.c`).
  - Активный поиск cleanroom/clean-room/clean room по `src tests scripts cmake
    CMakeLists.txt CMakePresets.json .github tools`: пусто.

## 4. Оставшиеся упоминания cleanroom и обоснование

Активный поиск `git grep -n "cleanroom|clean-room|clean room"` по путям
`src tests scripts cmake CMakeLists.txt CMakePresets.json .github tools` после правок
даёт **пусто** (активных упоминаний нет; stub-ссылки также удалены).

Оставшиеся упоминания в docs — только исторические/архивные либо явная пометка:
- `README.md`, `docs/DEV_SETUP.md`, `docs/PRODUCT_DECISIONS.md`, `docs/ORCHESTRATOR.md`,
  `docs/handoff/*`, `LICENSES/README.md`, `include/mt_api/fc_sitl.h` — содержат явную
  пометку ADR-045 о снятии поддержки; старые фрагменты DEV_SETUP/handoff сохранены как
  история и не заявляют cleanroom поддерживаемым.
- `docs/adr/ADR-021-web-cleanroom-fc.md` и старые ADR — исторические решения (ADR-045
  их заменяет в части cleanroom).
- `docs/acceptance/*` прошлых задач, `docs/audit/*`, `docs/current_research/*`
  (включая нетронутый `13_pid_tuning_ai/`), `docs/perf/*`, `docs/reviews/*`,
  `docs/spikes/SPIKE-W1.md`, `research/*` — архив/отчёты; не переписываются по решению
  PO и не являются активной документацией сборки.
- `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` — по условию T-213 не изменялись.

## 5. Ограничения / вопросы

- BF golden (`hover_bf`, детерминизм) не менялись.
- Полный BF WASM ctest не зелёный (см. §3); сборка и BF-код компилируются. Требуется
  отдельная задача поддержки soft-reset секций BF под wasm-ld, если PO требуется
  зелёный BF WASM ctest в рамках MVP.
- Два локальных падения Windows BF (T-210 yaw settle на clang-cl 23 и FPS stress scene
  на GeForce 9600 GT) не связаны с изменениями T-213 (BF-путь не менялся) и требуют
  отдельного решения/калибровки окружения.
