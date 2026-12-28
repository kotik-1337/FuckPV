# T-213 — удаление cleanroom, Betaflight-only (отчёт приёмки)

**Ветка:** `task/T-213-remove-cleanroom` (база `main` `2fdd3be`, HEAD до доработки `0c85522`).
**Дата:** 2026-12-28.
**Решение PO:** cleanroom (CR) удалён полностью; с коммита `2fdd3be` CR не поддерживается;
Betaflight 4.5.1 (BF) — единственный backend для всех сборок и запусков, включая WASM (ADR-045).

## 1. Выполненные удаления и адаптация (итог)

**Удалено:** `src/fc_sitl/fc_cleanroom.c`, `src/stubs/fc_stub.c`, `src/app/app_flight_replay.c/.h`,
`tests/unit/test_app_flight_replay.c`, `tests/tooling/test_flight_replay_e2e.py`,
`tests/tooling/test_compare_flight_parity.py`, `tests/tooling/test_compare_replay_logs.py`,
`scripts/replay_bf_log_in_cr.py`, `scripts/compare_replay_logs.py`,
`scripts/analyze_parity_acceptance_t194.py`, фикстуры `tests/replays/hover_fc.mtreplay` и
`tests/determinism/golden/hover_fc.hashes`, CR-пресеты `windows-clangcl-cleanroom*`,
`windows-x86-clangcl-cleanroom`, stub-пресет `windows-msvc`.

**CMake/CI/код:** `MT_FC_BACKEND`= `betaflight` (default), иное значение — `FATAL_ERROR`;
BF — единственный backend на Linux x64/ARM64, Windows x64/x86 clang-cl, WASM; BF-функционал
(`app_bf_bridge`, MSP/CLI, OSD, логи, настройки, autotest) сохранён; golden BF (`hover_bf`)
не менялся; удалены только CR-only ветки/скрипты/сравнения CR↔BF. CI (`ci.yml`,
`betaflight.yml`) BF-only.

**WASM soft-reset (закрыто в доработке):** в wasm-ld нет секций `bf_data/bf_bss`; добавлен
`scripts/wasm_bf_reset_gen.py`, который после сборки `libfc_sitl_bf.a` глобализует data/bss-символы
wasm-объектов (кроме `.rodata`/`.data.rel.ro`; локальные `static` получают уникальные имена) и
генерирует `build/<preset>/generated/bf_wasm_reset_table.c` (таблица адресов/размеров с
relocations, 707 регионов: 60 data + 647 bss). `bf_mem_reset` под `__EMSCRIPTEN__` вызывает
`bf_host_wasm_get_regions`; desktop по-прежнему использует секции `bf_data/bf_bss`. Тест
`fc_sitl_bf_msp` получил `NODERAWFS`; сетевые bridge-тесты — `NODERAWSOCKETS=1` +
`ASYNCIFY=1` и `emscripten_sleep` в циклах ожидания (Node `node:net` вместо npm `ws`).

**Активные docs:** `README.md`, `docs/DEV_SETUP.md` (переписан BF-only), `docs/PRODUCT_DECISIONS.md`,
`docs/ORCHESTRATOR.md`, `docs/handoff/*.md`, `docs/adr/ADR-045-remove-cleanroom-bf-only.md`,
`include/mt_api/*` приведены к BF-only; старые cleanroom-команды/пресеты/таблицы/исторические
записи удалены. Исторические `research/`, старые ADR, `docs/audit/*`, старые `docs/acceptance/*`,
`docs/current_research/*`, `docs/perf/*`, `docs/reviews/*`, `docs/spikes/*` не переписывались.

## 2. Фактические результаты (после доработки)

### WASM BF (Emscripten 7.0.5, Release/Ninja, Node 22.17)
- Configure+build OK (включая `bf_wasm_reset_table.c`).
- `ctest -LE slow -j 4`: **71/71 passed** (0 failed) — все BF unit/e2e/детерминизм/bridge/OSD/
  MSP/parity-fast тесты, включая `fc_sitl_bf_*`, `app_bf_bridge_test`, `fc_bridge_transport_test`.
- `check_flags --wasm`: OK (142 файла, emcc). `check_symbols --platform wasm` не выполнен:
  в окружении нет `wasm-objdump` (ограничение среды; в CI устанавливается `wabt`).

### Windows x64 BF (clang-cl 23.1.3, lld-link, VS2022; Release/Ninja, SDL/Viewer ON)
- Build OK.
- Полный `ctest`: **90/93 passed** на момент прогона (3 failed: 2 средовых ниже +
  `encoding_hygiene_test` из-за mixed-script в новых docs; после исправления текста
  `encoding_hygiene_test` прошёл отдельно → 91/93):
  - `flight_control_parity`: `T-210 r5 yaw settle <= 560 ms` (факт 592.6 мс). Регрессии T-213
    нет: по `git diff 2fdd3be..HEAD` BF-код, профиль, сценарии и порог `T-210` не менялись
    (в `test_flight_control_parity.c` изменены только комментарии и удалены CR-ветки
    `#if MT_FC_BACKEND...`; в `fc_betaflight.c`/`fc_parity*`/патчах — только комментарии/
    удаление CR-объявлений). Это существующее расхождение порога сценария на clang-cl 23.
    Тест не ослаблялся.
  - `render_stress_scene_test`: `bench fps 53.53 >= 60` на renderer GeForce 9600 GT.
    Источники/тест рендера T-213 не менялись; это средовое ограничение GPU (SSIM/сцена проходят).
- Остальные BF unit/e2e/логи/детерминизм/UI/powertrain/parity-fast/level/slow прошли
  (`det_hover_bf`, `flight_log_e2e`, `mt_app_e2e`, `mt_app_gl_smoke`, `fc_sitl_bf_*` и др.).

### Windows x86 BF (clang-cl `--target=i686-pc-windows-msvc`, lld-link; SDL ON)
- Build OK.
- `ctest -LE slow -j 4`: **89/90 passed** до правки текста; единственное падение —
  `encoding_hygiene_test` (mixed-script в новых docs); после правки `encoding_hygiene_test`
  прошёл отдельно → 90/90. Все BF unit/e2e/логи/детерминизм/UI/powertrain/parity-fast прошли.

### Гейты
- `check_deps`: OK (13 модулей, граф ацикличен; предупреждения об отсутствующих исторических
  путях `audio_synth`/`platform_fs` не связаны с T-213).
- `check_flags`: OK — Windows x64/x86 (clang-cl), WASM 142 файла (emcc).
- `check_symbols`: OK Windows x64 (10 библиотек, 151467 инструкций) и x86 (10 библиотек,
  167509 инструкций); WASM — не выполнен (нет `wasm-objdump` в среде).
- `check_mojibake`: OK (после исправления mixed-script в docs).
- `py_compile` `scripts/wasm_bf_reset_gen.py`: OK; YAML `ci.yml`/`betaflight.yml`: `yaml.safe_load` OK.
- `git diff --check`: чисто.
- Активный поиск `cleanroom|clean-room|clean room` по `src tests scripts cmake CMakeLists.txt
  CMakePresets.json .github tools` и активным docs (кроме README-ссылки на ADR-045/ADR):
  пусто; в `docs/handoff/*.md` старые cleanroom-записи удалены.

## 3. Остатки и ограничения
- WASM `check_symbols` требует `wasm-objdump` (`wabt`) — в локальном окружении отсутствует,
  в CI wasm-node установлен.
- Windows x64: два средовых/пре-существующих падения (`flight_control_parity` T-210 yaw
  settle на clang-cl 23 и `render_stress_scene_test` FPS на GeForce 9600 GT) не являются
  регрессией T-213 (см. §2); тесты/пороги не ослаблялись.
- `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, `research/`, `output/build/261228-*`,
  `docs/current_research/13_pid_tuning_ai/`, пользовательские JSON — не изменялись.
