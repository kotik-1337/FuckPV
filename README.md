# FuckPV

Кроссплатформенный FPV-симулятор (C17, SDL3/GL 2.1/WebGL1, Betaflight 4.5.1 SITL, Bluejay ESC).
Продуктовая рамка — `docs/PRODUCT_DECISIONS.md`; роль и регламент оркестратора — `docs/ORCHESTRATOR.md`;
исследование (архив) — `research/`.

> **ADR-045 (с коммита `2fdd3be`):** Betaflight 4.5.1 — единственный FC backend для всех
> сборок и запусков, включая WASM; прежняя альтернативная реализация FC удалена и не
> поддерживается. Актуальные инструкции — `docs/DEV_SETUP.md`, решение —
> `docs/adr/ADR-045-remove-cleanroom-bf-only.md`.

## Статус

**На 2027-01-02 (`main` `daca36d`, после слияния `frames-fix` `56c833b`):** Stage 0–4 закрыты
(`AUDIT-002`/`AUDIT-003`, `AUDIT-004-stage1`, `AUDIT-006` Stage 2 — 2026-12-16, `AUDIT-008`
Stage 3 — 2026-12-17, `AUDIT-014` Stage 4 — 2026-12-30, **PASS WITH FINDINGS**;
P0/P1 финального `AUDIT-010a/b/c` исправлены в T-245/T-246, PR #257/#258, CI на `d7dcc5b` зелёный).
T-122 закрыт решением PO 2026-12-30 (powered-приёмка 9600 GT 1920×1080: 39/39 точек, 60+ FPS /
p95 ≤ 16,7 мс, `docs/acceptance/T-122-graphics-acceptance.md` §7); HR-003 перенесён на Stage 5.
**Stage 5 «MVP v0.1» начат 2026-12-30 и в работе; MVP v0.1 не закрыт** — часть задач ещё
`planned` (хранение настроек T-217…T-219, финальный PID-тюнинг T-223…T-225, финализация UI и
геймплея T-226…T-228, уровни T-233…T-236, финальная упаковка T-237, финальный гейт `AUDIT-012`).
Выполнены: T-222/T-251 (универсальный алгоритм PID-тюнинга, RESEARCH-15 v2), T-229 (браузерный
WASM-бандл), T-230/T-231/T-232/T-248 (web-текстуры, WebGL1-рантайм, браузерная приёмка
**PASS WITH FINDINGS**, 28/28), T-250 (паритет графики WASM), T-252/T-253 (прицел), **звук в MVP**
— T-254…T-264, T-266 (ADR-048/049/050), T-265 (OSD-вкладка в Betaflight App); T-260 (ручная
калибровка и прослушивание на реальном ESC) остаётся открытой. Влиты ветки `pid-fix` (`9c50922`)
и `frames-fix` (`56c833b`): физика/powertrain исправлены по `AUDIT-001-frames-fix` (2 MAJOR
закрыты), 5 пресетов перекалиброваны по реальным сборкам, 5R/7R — регламентные по ФГДР; T-267 —
fix сравнения строк для Linux CI (`d24980c`, PR #324).

**Пресеты дронов (6):** 3" cinewhoop (GEPRC Cinelog30 V3), 5" freestyle, 5" racing (ФГДР,
класс 200 мм), 7" long-range, 7" racing (ФГДР, класс 330 мм), **tinywhoop 75 мм ФГДР** (≤50 г,
цель ~40 г, 1S 550 LiHV ≤4,35 В, рама 65–75 мм, `presets/drone_tinywhoop_75.json`, класс
`FC_DRONE_CLASS_TINYWHOOP`); у каждого — control-профиль в `presets/control/`. Добавлена **модель
защит пропеллеров (duct)**: `duct_thrust_gain`, `duct_ref_speed_m_s`, `duct_drag_area_m2[3]`,
`duct_momentum_drag_k` (ADR-051 — перенумерация локального ADR ветки `frames-fix`, задача T-269;
CB API 0x0210, CP API 0x0120).

**Звук в MVP (ADR-048, 2027-01-01):** процедурный синтез без сэмплов — модуль `src/audio`
(`audio_synth`, `include/mt_api/audio_synth.h`, API v1.3): слои моторов/пропеллеров/аэродинамики,
ветер, удары, стартовые писки BLHeli_S/Bluejay, постобработка (HPF 120/180/210 Гц по профилям,
per-rotor RPM-гейт, лимитер) и per-layer oversampling (ADR-049/ADR-050); desktop — SDL3 Audio
(`SDL_AUDIO=ON`, `--no-audio`), web — WebAudio/AudioWorklet; настройки — `settings_audio.json` /
`fuckpv.audio.v1`, подэкран «Звук» (10 строк).

**Betaflight 4.5.1 SITL — единственный FC backend** для всех сборок, включая WASM (ADR-045, с
коммита `2fdd3be`): реальный цикл FC в `fc_step` 8 кГц, vSPI + ICM42688P/BMI270, OSD MAX7456 и
MSP DisplayPort, W25Q128/Blackbox `.bbl`, MSP/CLI (`diff all`), CRSF RX, eRPM/DShot-телеметрия,
модель IMU-шума/вибраций, оригинальный OSD-шрифт (MIT, R-12), `hover_bf` 60 с; реализованы
аналоговый видеотракт и постобработка, UI (`night-crt-osd`), HID/геймпад/клавиатура,
калибровка/привязки, настройки графики (7 пресетов + Custom), рендер-оптимизации и исследование
9600 GT. Полный статус, доска задач и планы — `docs/STATUS.md`; аудиты —
`docs/audit/AUDIT-014-stage4-reaudit.md` (Stage 4, 2026-12-30), `docs/audit/AUDIT-001-frames-fix.md`
(физика/пресеты, 2027-01-02) и `docs/audit/AUDIT-015-main-docs-actualization.md` (актуализация
документации, 2027-01-02). Ограничения web перечислены в `docs/handoff/fc_sitl.md`.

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
python scripts/check_flags.py --compile-commands build/windows-clangcl/compile_commands.json
python scripts/check_symbols.py --build-dir build/windows-clangcl --platform windows
```

## Платформы и 32-разрядная сборка Windows (x86, T-178)

Поддерживаются Windows x64/x86 (clang-cl + lld-link), Linux x86_64 (GCC) и Web (WASM32).
BF host-HAL и CI сейчас проверяют Linux x86_64, Windows x64/x86 и Emscripten/WASM; job `linux-arm64`
(QEMU) удалён из CI как неподдерживаемый (коммит `59f9a14`), локальный пресет `linux-arm64`
в `CMakePresets.json` сохранён, но в CI не проверяется.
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
- `include/mt_api/` — замороженная публичная поверхность `mt_api v1.2` (`MT_API_VERSION 0x0120`,
  строка версии `"1.2"`; ADR-030, ADR-043/ADR-044);
- `src/` — модули (13 в `modules.json`: `app`, `core` (`math`/`body`/`physics`/`powertrain`),
  `fc_sitl`, `audio` (`audio_synth`), `platform`, `render`, `ui`);
- `presets/` — 6 пресетов дронов (`drone_*.json`, включая tinywhoop 75 мм) и 6 control-профилей
  (`presets/control/drone_*.json`);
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
- `settings_ui.json`, `settings_graphics.json`, `settings_audio.json`, `settings_hid.json`,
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
mt_app --data-dir <dir> --level <id|file> --preset <file|3|5|7|75>
```

## Логи полёта
По умолчанию запись диагностического лога **выключена** (настройки → «Интерфейс» → «Писать логи
полёта» = ВЫКЛ; ключ `"flight_log"` в `settings_ui.json`, отсутствие поля в старых файлах = ВЫКЛ).
При включении `mt_app` пишет `<каталог mt_app>/output/logs/<YYYYMMDD-HHMMSS>/flight.csv` и `meta.json` (Betaflight —
рядом `flight.bbl`; при явном `--settings` — рядом с файлом настроек). Явные CLI-флаги `--flight-log[=<dir>]` / `--no-flight-log` имеют приоритет над
настройкой; `--flight-log-rate`, `--flight-log-max-rows`, `--blackbox`, `--blackbox-out` — как
раньше. Подробности — `docs/handoff/mt_app.md` (T-151, T-165).
