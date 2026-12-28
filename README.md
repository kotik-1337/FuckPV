# FuckPV

Кроссплатформенный FPV-симулятор (C17, SDL3/GL 2.1/WebGL1, Betaflight 4.5.1 SITL, Bluejay ESC).
Продуктовая рамка — `docs/PRODUCT_DECISIONS.md`; роль и регламент оркестратора — `docs/ORCHESTRATOR.md`;
исследование (архив) — `research/`.

> **ADR-045 (с коммита `2fdd3be`):** Betaflight 4.5.1 — единственный FC backend для всех
> сборок и запусков, включая WASM; прежняя альтернативная реализация FC удалена и не
> поддерживается. Актуальные инструкции — `docs/DEV_SETUP.md`, решение —
> `docs/adr/ADR-045-remove-cleanroom-bf-only.md`.

## Статус
Stage 0 «Фундамент» и Stage 1 «Ядро симуляции» закрыты (`AUDIT-004-stage1` — PASS WITH FINDINGS;
5 эталонных реплеев, Linux/ARM64/WASM/Windows MSVC CI — `docs/STATUS.md`).
**Stage 2 «FC SITL» — закрыт (2026-12-16, AUDIT-006 PASS WITH FINDINGS, ADR-026):** Betaflight
4.5.1 SITL — единственный FC backend на всех платформах (Linux x86_64/ARM64, Windows x64/x86
clang-cl + lld-link, WASM/Node): реальный цикл FC в `fc_step` 8 кГц, vSPI + ICM42688P/BMI270,
OSD MAX7456 и MSP DisplayPort, W25Q128/Blackbox `.bbl` (ёмкость по `flash_kb`, детерминированная
`H Firmware date`), MSP/CLI (`diff all`), CRSF RX, eRPM/DShot-телеметрия, модель IMU-шума/
вибраций, оригинальный OSD-шрифт (MIT, R-12), детерминированный `hover_bf` 60 с
(`betaflight-desktop` + `betaflight-windows` CI). Carry-over T-016…T-018 закрыты (PR #18–#20):
bench-harness, протокольный e2e Configurator, ADR-027; остаётся ручной GUI e2e
Configurator/Blackbox Explorer до Stage 4/6.
**Stage 3 — срез 1:** формат `.mtlvl` (компилятор `tools/mtlvl_build.py` + CPU-загрузчик в
`render_retro`, тесты/golden) реализован; GL-рендерер, `rr_ref`, шейдеры и уровни — следующие срезы.
Ограничения web (без полного desktop-окружения) перечислены в `docs/handoff/fc_sitl.md`;
полный статус — `docs/STATUS.md`.

## Быстрый старт (локально)

Полная инструкция по развёртыванию (новая машина, Windows/Linux/WASM, git/gh, гейты, окружение) —
**`docs/DEV_SETUP.md`**. Нужны CMake 3.28+, Ninja, Python 3.11+; на Linux — GCC (C17, strict-FP),
на Windows — clang-cl + lld-link (LLVM 20.1.8+), для WASM — Emscripten 7.0.5 и Node.
На Windows — ASCII-путь к репозиторию и сборке (кириллица ломает binutils).

```powershell
# Windows x64 (после vcvars64.bat, clang-cl/lld-link/ninja в PATH)
cmake --preset windows-clangcl
cmake --build --preset windows-clangcl
ctest --test-dir build/windows-clangcl --output-on-failure -LE slow -j 4
python scripts/check_deps.py --root . --modules modules.json
python scripts/check_flags.py --compile-commands build/windows-clangcl/compile_commands.json --platform windows
python scripts/check_symbols.py --build-dir build/windows-clangcl --platform windows
```

## Платформы и 32-разрядная сборка Windows (x86, T-178)

Поддерживаются Windows x64/x86 (clang-cl + lld-link), Linux x86_64/ARM64 (GCC) и Web (WASM32).
32-разрядная Windows-сборка (PE machine `0x014C`, Win32/x86, запуск на 64-битной Windows через WOW64)
добавлена в T-178 и использует Betaflight 4.5.1 SITL:

```powershell
# из x86 Native Tools Command Prompt или после vcvars32.bat, LLVM/clang-cl в PATH
cmake --preset windows-x86-clangcl
cmake --build --preset windows-x86-clangcl
ctest --test-dir build/windows-x86-clangcl --output-on-failure -LE slow -j 4
```

Подробности (тулчейн, ограничения, гейты `check_symbols` для i386) — `docs/DEV_SETUP.md`.
Пресеты: `windows-x86-clangcl`, `windows-x86-headless-nosdl`.

## Структура
- `include/mt_api/` — замороженная публичная поверхность `mt_api v1.0`;
- `src/` — модули (`core/math`, `stubs`, `app` и далее по плану);
- `tests/` — unit, заголовочные тесты, эталонные реплеи и golden-хеши;
- `tools/` — генераторы, спайк-страницы, зонды; `tools/mtool.py` и `tools/mtlvl_build.py` —
  инструменты уровней (JSON и YAML через restricted-загрузчик `tools/level_yaml.py`, ADR-042);
- `docs/` — продуктовые решения, регламент оркестратора, ADR, спайки, статус;
- `research/` — архив исследования (не редактируется).

## Уровни и YAML
Авторские описания уровней — `levels/<name>/level.json`; при dual-format рядом может лежать
`level.yaml` (ADR-042). В MVP оба уровня (`race_ring`, `bando`) уже имеют dual-format:
`level.json` сохранён без изменений, `level.yaml` сгенерирован эмиттером T-156 с anchors/aliases
≥75 Б (8/56 и 18/85). Формат источника выбирается явно: расширением (`.json`/`.yaml`/`.yml`)
или флагом `--format json|yaml`; тихого автопоиска второго расширения нет. Имя уровня или
каталог без расширения использует приоритет `level.yaml`, затем `level.json`. Комменты `#`
разрешены; `canonical_json`, `source_hash` и `.mtlvl` v1 для JSON и YAML совпадают
(`0xd8405dad2886210c` / `0x0b8842e57011ca06`); `mtool check-source levels/<name> <name>.mtlvl`
работает для обоих форматов. Откат dual-format — удалить `level.yaml` (JSON/golden/`.mtlvl` не
затрагиваются).
Конвертация в author YAML — `python tools/level_yaml_dump.py levels/bando/level.json -o levels/bando/level.yaml --force`
(или `mtool emit-yaml`): anchors/aliases только для повторяющихся поддеревьев канонического JSON
≥75 Б, имена `a0`, `a1`, …; `--no-anchors` даёт plain `safe_dump` (эталон `bando-level.yaml`).

## Переносимая сборка и уровни (T-174)

`mt_app` не содержит абсолютных compile-time путей: все runtime-ресурсы разрешаются
относительно каталога исполняемого файла (`GetModuleFileNameA` на Windows,
`/proc/self/exe` на Linux, `_NSGetExecutablePath` на macOS, fallback `.` для WASM):

- `levels/`, `presets/`, `assets/ui/` — рядом с `mt_app.exe`;
- `settings_ui.json`, `settings_graphics.json`, `settings_hid.json`,
  `settings_calibration.json`, `input_profile_custom.json`, `betaflight_eeprom.bin`,
  `betaflight_osd_font.bin` — рядом с `mt_app.exe` (если явно не заданы CLI-флагами);
- логи полёта по умолчанию — `<каталог mt_app>/output/logs` (при явном `--settings`
  каталог берётся рядом с файлом настроек).

`--data-dir <dir>` позволяет переопределить каталог данных (levels/presets/assets/ui).
CMake post-build автоматически складывает `levels/`, `presets/`, `assets/ui/` в папку
с `mt_app` — папку сборки можно переименовать/перенести и запускать из любого cwd.

Список уровней и метаданные не зашиты в программе: `mt_app` сканирует `levels/`
(подпапки уровней), читает `level.json` (`meta`: `id`, `name`, `description`, `mode`,
`difficulty`, `tags`) с fallback на `level.yaml`/имя папки и выбирает `*.mtlvl`
(приоритет `<id>.mtlvl`, затем `<папка>.mtlvl`). Отсутствующий/повреждённый уровень
пропускается без падения; UI экрана LEVELS строится по найденному списку. Уровни
сортируются детерминированно по `difficulty`, затем по `id`. `--level <id|file>`
принимает id метаданных или путь; сценарии ищут уровень через метаданные.

```
mt_app --help
mt_app --data-dir <dir> --level <id|file> --preset <file|3|5|7>
```

## Логи полёта
По умолчанию запись диагностического лога **выключена** (настройки → «Интерфейс» → «Писать логи
полёта» = ВЫКЛ; ключ `"flight_log"` в `settings_ui.json`, отсутствие поля в старых файлах = ВЫКЛ).
При включении `mt_app` пишет `<каталог mt_app>/output/logs/<YYYYMMDD-HHMMSS>/flight.csv` и `meta.json` (Betaflight —
рядом `flight.bbl`; при явном `--settings` — рядом с файлом настроек). Явные CLI-флаги `--flight-log[=<dir>]` / `--no-flight-log` имеют приоритет над
настройкой; `--flight-log-rate`, `--flight-log-max-rows`, `--blackbox`, `--blackbox-out` — как
раньше. Подробности — `docs/handoff/mt_app.md` (T-151, T-165).
