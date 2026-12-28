# ADR-045 — Удаление cleanroom-версии; Betaflight — единственный backend

- **Статус:** принято (product-owner, 2026-12-28); заменяет cleanroom-часть ADR-021.
- **Задача:** T-213 (`task/T-213-remove-cleanroom`), база `2fdd3be`.
- **Контекст:** T-212 закрыта: паритет CR↔BF практически недостижим, дальнейшая работа по
  паритету прекращена, PID-тюнинг отложен. Betaflight 4.5.1 SITL работает на desktop
  (Windows x64/x86, Linux x86_64/ARM64) и в WASM (Emscripten), поэтому отдельный
  clean-room FC для web больше не нужен. Продуктовое решение PO (B2) допускало fallback
  только при провале Betaflight в WASM; ADR-021 и B2 в этой части сняты.

## Решение

1. Cleanroom-версия удаляется полностью. **С коммита `2fdd3be` cleanroom-версия не
   поддерживается.**
2. **Betaflight — единственный FC backend** для всех сборок, тестов, инструментов и
   запусков, включая будущие и существующие WASM-сборки.
3. Публичный ABI `include/mt_api/fc_sitl.h` не меняется; BF-поведение, PID, физика,
   пресеты, формат BF-логов и BF golden-хеши не меняются.
4. Удаляются cleanroom-only исходники, фикстуры, тесты, скрипты, CMake-опции/пресеты,
   CI jobs и ссылки на cleanroom как на поддерживаемый backend.

## Границы и последствия

- Удалены: `src/fc_sitl/fc_cleanroom.c`, `src/stubs/fc_stub.c` (stub-backend больше не
  поддерживается), `src/app/app_flight_replay.c/.h` (CR-only replay BF-лога),
  CR-only тесты/скрипты (`replay_bf_log_in_cr.py`, `compare_replay_logs.py`,
  `compare_flight_parity.py`, `test_flight_replay_e2e.py`, `test_app_flight_replay.c`,
  `test_compare_*`), фикстуры `hover_fc.mtreplay` / `hover_fc.hashes`.
- CMake: `MT_FC_BACKEND` принимает только `betaflight` (default), иное значение —
  `FATAL_ERROR`; удалены preset'ы `windows-clangcl-cleanroom*`; добавлен BF-preset
  `windows-clangcl-cache`; headless-пресеты переведены на BF.
- Тесты: сохранены и работают все BF unit/e2e/детерминизм/логи/UI/powertrain/parity-сценарные
  проверки; удалены только CR-специфичные ветки, сравнение CR↔BF и CR-only replay.
  Общие контрактные проверки, остававшиеся на CR, оставлены на BF (где применимо) или
  удалены как проверявшие только cleanroom-реализацию.
- CI: `betaflight.yml` (Linux/Windows BF) и `ci.yml` (Linux x64/ARM64, WASM, slow,
  llvmpipe, SDL desktop) собирают и тестируют только BF; Windows MSVC/stub job удалён,
  cleanroom job и парный CR↔BF steps/артефакты удалены.
- Скрипты анализа логов сохранены в BF-only виде; `run_autotest_flights.py` работает
  только с BF-сборкой.
- Исторические материалы (`research/`, старые `docs/adr/ADR-*`, `docs/audit/`,
  `docs/acceptance/` прошлых задач, `docs/current_research/` кроме активных правок,
  `docs/perf/`, старые handoff-записи) не переписываются; они являются архивом и не
  задают поддерживаемый backend. В активных docs (README, DEV_SETUP, PRODUCT_DECISIONS,
  ORCHESTRATOR, handoff-заголовки) добавлена пометка о снятии поддержки/ADR-045.

## План миграции/совместимости

- Команды/CI, передававшие `-DMT_FC_BACKEND=cleanroom`, заменить на
  `-DMT_FC_BACKEND=betaflight` (или убрать переменную — default уже betaflight).
- Для сборки нужен submodule `third_party/betaflight` (4.5.1, pinned commit) и применения
  патч-сета `src/fc_sitl/patches/`.
- Прежние cleanroom-пресеты удалены: используйте `windows-clangcl` (x64),
  `windows-clangcl-cache` (кэш), `windows-x86-clangcl` (x86), `windows-headless-nosdl`,
  `windows-x86-headless-nosdl`, `linux-gcc`, `linux-arm64`, `wasm-release`, `wasm-debug`,
  `headless`, `asan`.
- Replay BF-лога в CR (`--replay-log`) и сравнение CR↔BF удалены; BF-логи читаются
  штатными BF-инструментами/анализом Blackbox и CSV.

## WASM soft-reset и WASM-тесты (уточнение T-213)

- В wasm-ld нет именованных секций `bf_data/bf_bss`, поэтому soft-reset BF в WASM
  реализован явной таблицей reset-регионов: `scripts/wasm_bf_reset_gen.py` после
  сборки `libfc_sitl_bf.a` глобализует data/bss-символы wasm-объектов (локальные
  `static` получают уникальные имена, не входящие в `.rodata`/`.data.rel.ro`)
  и генерирует `build/<preset>/generated/bf_wasm_reset_table.c` с адресными
  relocations (`bf_host_wasm_get_regions`). `bf_mem_reset` вызывает её под
  `__EMSCRIPTEN__`, desktop-сборки по-прежнему используют секции `bf_data/bf_bss`.
  Адреса разрешает линкер (relocations), поэтому таблица корректна для каждого
  executable и после оптимизаций Emscripten/wasm-opt; BF-логика и golden не меняются.
- WASM-тест `fc_sitl_bf_msp` читает фикстуру с диска через `NODERAWFS`.
- Сетевые bridge-тесты в WASM используют `-sNODERAWSOCKETS=1` (node:net вместо
  WebSocket-эмуляции, не требующей npm `ws`) и `-sASYNCIFY=1` + `emscripten_sleep`
  в циклах ожидания, чтобы отдавать управление event loop Node.

## Исключения

- `research/` — неприкосновенный архив, не редактируется.
- Исторические ADR (включая ADR-021), отчёты `docs/acceptance/*`, `docs/audit/*`,
  `docs/current_research/*` (в т.ч. старый `13_pid_tuning_ai/`), `docs/perf/*`,
  `docs/reviews/*`, `docs/spikes/*` не переписываются; упоминания cleanroom в них —
  история решений.
- `docs/STATUS.md` и `docs/ORCHESTRATOR_LOG.md` в рамках T-213 не изменяются (правило
  задачи); актуальность отражается этим ADR и отчётом приёмки.
