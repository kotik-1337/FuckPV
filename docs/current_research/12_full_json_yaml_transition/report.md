# 12 — Полный переход проекта FuckPV с JSON на YAML: инвентаризация, сломанные контракты, альтернативы и план

**Роль:** Deep Researcher
**Дата:** 2026-12-23
**Статус:** review
**ID:** `RESEARCH-012-full-json-yaml`
**Якоря:** `docs/PRODUCT_DECISIONS.md`; `docs/ORCHESTRATOR.md` §0, §10, §13, §15; `docs/adr/ADR-042-level-yaml-authoring.md`; `docs/adr/ADR-029-stage3-levels-schema-props-materials-bounds.md`; `docs/current_research/01_yaml_levels-hy4-yaml-research/report.md` (`RESEARCH-10`); `docs/DEV_SETUP.md` §4.1; `research/CONSTRAINTS.md`; `include/mt_api/{ui_layer.h,platform_hid.h,render_retro.h}`; `tools/{mtool.py,mtlvl_schema.py,mtlvl_build.py,props_catalog.py,props_catalog_build.py,shader_gen.py,level_yaml.py,level_yaml_dump.py,gfx_bench/*}`; `src/app/{app_settings.c,app_graphics.c,mt_preset.c,app_levels.c,app_hid_device.c,app_ui_assets.c,mt_app.c}`; `src/platform/hid/platform_hid_json.c`; `src/ui/ui_garage.c`; `tools/mtbake/mtb_json.c`; `CMakeLists.txt`; `.github/workflows/ci.yml`; `presets/*`; `shaders/variants.json`; `assets/props/**`; `assets/ui/{manifest,metrics}.json`; `levels/*/{level.json,level.yaml,golden.json}`; `tests/**`
**Рабочая папка:** `docs/current_research/12_full_json_yaml_transition/`

Краткий вывод: **полный переход всего проекта с JSON на YAML нецелесообразен и технически неполон.** JSON — это внешний и машинный контракт проекта: стандарты CMake (`CMakePresets.json`, генерируемый `compile_commands.json`), JSON Schema Draft 2020-12 (`$schema`), `.gen.json`-манифесты генераторов, `catalog.json`/`prop.json` с `canonical_json`-хешами, `golden.json`, отчёты `mtool`/`mtbake`/`check_*`/`gfx_bench`, `meta.json` лога полёта, а также рантайм-настройки и пресеты, которые C-код читает десятками самописных JSON-парсеров без внешних библиотек. В репозитории 220 JSON-файлов (3 167 124 Б): 146 `.gen.json` (46 253 Б), 74 не-генеративных (3 120 871 Б), из которых 20 — неудаляемый архив `research/` (1 982 531 Б), 16 — отчёты/входы `docs/current_research/`, 6 — тестовые golden/фикстуры, 2 — корневые `CMakePresets.json` и `modules.json`. Реально «авторских» JSON, которые можно было бы перевести без потери контрактов, — около 25 файлов (уровни уже имеют `level.yaml` по ADR-042, плюс `presets/*.json`, `shaders/variants.json`, `assets/props/*/prop.json`, `catalog.json`, `tools/gfx_bench/plan.example.json`). Рекомендация: сохранить JSON как единственный машинный/внешний формат и развивать YAML только как **авторский слой с канонизацией в JSON** (по образцу ADR-042), при необходимости — отдельными задачами для пресетов/шейдеров/каталога props; выделять полноценный stage «Полный YAML» не стоит.

---

## 1. Вопросы и рамка исследования

- **Тема:** оценка полного перехода проекта FuckPV с файлов JSON на YAML (не только уровней): объём, затронутые файлы/форматы/инструменты/тесты/CI/документация, риски, компромиссы, альтернативы и план.
- **Вопросы:**
  1. Полная инвентаризация всех `.json` в репозитории и рантайме с размерами и назначением.
  2. Классификация: где JSON — внешний контракт/стандарт/лог/машинный формат/генерируемый артефакт, а где — авторский конфиг.
  3. Что сломается при полном переводе: C/Python/JS-парсеры, детерминизм, `source_hash`/`canonical_json`, golden, CI, сохранённые настройки пользователя, внешние инструменты, JSON Schema, производительность и безопасность YAML, упаковка/бенчмарк.
  4. Альтернативы: полный YAML; dual-format; YAML только для авторских файлов; оставить JSON.
  5. Объём миграции, этапы, разбивка на задачи и stage, критерии готовности, риски и рекомендации.
- **Входит в рамки:** все отслеживаемые git `.json`-файлы; рантайм-файлы настроек/пресетов/профилей/отчётов, создаваемые или читаемые приложением и инструментами; инструменты Python/C/CMake/CI; документация и тесты, ссылающиеся на JSON.
- **Не входит:** изменение кода, тестов, конфигов, `levels/`, `tools/`, `research/`, `include/mt_api/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`; добавление зависимостей/бинарников; принятие продуктовых или архитектурных решений; пересмотр уже принятого ADR-042; генерация новых уровней/ассетов.
- **Метод:** чтение первичных источников (git-дерево, код C/Python/CMake, тесты, CI, ADR, handoff-доки); количественная инвентаризация `git ls-files "*.json"` с подсчётом файлов/байт по категориям; трассировка читателей/писателей через `git grep` (`json.load*`, `json_value`, `js_parse_*`, `app_graphics_parse_json`, `mt_preset_load*`, `hid_profile_from_json`, `yaml_parse`, `canonical_json`, `source_hash`); сверка с внешними стандартами (YAML 1.2.2, JSON Schema Draft 2020-12, CMake Presets) — URL и дата обращения 2026-12-23 в §11. Оценки трудоёмкости и производительности помечены отдельно как **оценка**.

---

## 2. Выводы

| # | Вывод | Значение / факт | Источник |
|---|---|---|---|
| 1 | Всего JSON в git | **220 файлов, 3 167 124 Б**; из них 146 `.gen.json` (46 253 Б, 1,5 % объёма) и 74 не-генеративных (3 120 871 Б) | `git ls-files "*.json"`, подсчёт 2026-12-23 |
| 2 | Основной объём — архив и исследования, а не рантайм | `research/` — 20 JSON, 1 982 531 Б (62,6 %); `docs/` — 16 JSON, 375 741 Б (11,9 %); `levels/level.json`×2 — 244 200 Б; `assets/ui/metrics.json` — 235 554 Б; `tools/schemas/level_schema_1_1.json` — 62 243 Б | листинг и размеры файлов |
| 3 | Реально авторских JSON — около 25 файлов | 2 `level.json` (уже dual-format с `level.yaml`), 16 `prop.json` + `catalog.json`, 4 `presets/*.json`, `shaders/variants.json`, `tools/gfx_bench/plan.example.json` | категории инвентаризации §6.1 |
| 4 | JSON — внешний стандарт в нескольких местах | `CMakePresets.json` (формат CMake Presets v6, `cmakeMinimumRequired`), `compile_commands.json` (вывод CMake, читается `scripts/check_flags.py`), `$schema` JSON Schema Draft 2020-12 в `tools/schemas/level_schema_1_1.json` и `presets/input_profile_elrs.json`; замена их на YAML невозможна без смены инструментов | §6.2; CMake Presets docs (2026-12-23) |
| 5 | Генерируемые `.gen.json` — машинный контракт | 146 файлов `*.mesh.gen.json` / `*.tex.gen.json` в `levels/*/gen/` и `assets/props/**/gen/`; имена/поля использует `tools/mtgen/*`, `props_catalog_build.py`, `mtool.py`; перевод потребовал бы переписывания кодогенераторов и пересборки всех ассетов | `tools/mtool.py:10`, `tools/props_catalog_build.py:555-562`, `levels/*/gen/` |
| 6 | Типизированные JSON-Schema-подобные хеши и golden | `prop.json`/`catalog.json` содержат `manifest_hash`/`catalog_hash` от `canonical_json` (`props_catalog.py:582,589`), `assets/ui/manifest.json` хранит `sha256` от `metrics.json`, `levels/*/golden.json` — `source_hash`/`content_hash`/`mtlvl_sha256`; YAML-вход допустим только при побайтово равном `canonical_json` | файлы и код |
| 7 | Рантайм-настройки читаются самописными JSON-парсерами на C без внешних библиотек | `settings_ui.json` (`app_settings.c:96` `json_value`, `:337` `js_parse_string`), `settings_graphics.json` (`app_graphics.c:198` `ag_json_valid`, `:515` `app_graphics_parse_json`), `settings_calibration.json` (`app_settings.c:592-747`), `settings_hid.json` (`app_hid_device.c:108-175`), `presets/drone_*.json` (`mt_preset.c:1-10,85-557`), HID-профиль (`platform_hid_json.c:1-4` — «минимальный рекурсивный JSON-парсер без внешних библиотек и без аллокаций»), preset гаражa (`ui_garage.c:856`), `meta` уровня (`app_levels.c:104-302`), `mtbake` (`mtbake/mtb_json.c:1`) | трассировка кода §4.2 |
| 8 | C-запись настроек — тоже JSON через `snprintf` | `app_graphics_build_json` (`app_graphics.c:249`), `app_settings_save` (`app_settings.c:1318`), `ui_preset_write_json` (`ui_garage.c:1072`), JSON-writer `mtb_json.c:482`; тесты проверяют литеральные JSON-строки (`test_app_graphics.c:245-255`, `test_ui_layer.c:734-736`) | код и unit-тесты |
| 9 | YAML уже поддержан только для уровней | Вендорен PyYAML 6.0.5 (`tools/_vendor/yaml/`, 18 файлов), restricted-загрузчик `tools/level_yaml.py`, эмиттер `tools/level_yaml_dump.py`; `levels/{race_ring,bando}/level.yaml` лежат рядом с JSON по ADR-042; C читает только `meta` из `level.yaml` примитивным `yaml_parse` (`app_levels.c:318-390`) | `docs/DEV_SETUP.md:299-345`; ADR-042; файлы |
| 10 | Полный перевод потребует C-YAML-парсер или внешнюю библиотеку | В C-коде нет YAML-библиотеки; для 8+ JSON-форматов рантайма/пресетов нужен полноценный YAML-загрузчик, либо запрещённая ADR внешняя зависимость/собственный парсер (~сотни строк C с памятью/аллокациями/рисками безопасности) | §4.2; `platform_hid_json.c:1-4` |
| 11 | Затронуто не менее 31 C/H-файла, 37 Python-модулей `tools`/`scripts`, 40 файлов тестов | `git grep -l json` по `src`+`include` = 31 файл; по `tools`+`scripts` = 37; по `tests` = 40; плюс `CMakeLists.txt` (десятки путей) и CI-воркфлоу (модули/compile_commands) | подсчёт 2026-12-23 |
| 12 | Документация и упаковка завязаны на JSON-имена | `CMakeLists.txt` перечисляет `presets/drone_*.json`, `presets/input_profile_elrs.json`, `tests/fixtures/**/*.json`, `docs/current_research/02_level_ring/layout_plan.json` как аргументы CMake-тестов; `tools/gfx_bench/package_bundle.py:21-31` упаковывает `plan.example.json`, `levels`, `presets`; `scripts/size_report.py:36` считает `.json` данными; `MANIFEST.json`/`metadata.json`/`plan.json`/`runs.jsonl` — машинные артефакты | файлы §4.4 |
| 13 | Полный перевод несовместим с уже сохранёнными настройками пользователей | `settings_ui.json`, `settings_graphics.json`, `settings_calibration.json` (v2 и legacy v1 `calibration_settings.json`), `settings_hid.json`, `input_profile_custom.json` уже записаны JSON; миграция «на месте» потребует dual-чтения и версионирования, иначе настройки будут потеряны | `app_settings.h:21-22`, `app_graphics.h:16`, `app_hid_device.h:4`, `mt_app.c:80-83` |
| 14 | YAML добавляет риски, уже описанные в RESEARCH-10 | `yes/no/on/off` → bool, даты → `datetime.date`, `010`→8, `1:30`→90, `.inf/.nan`, дубликаты ключей, alias-бомбы, `yaml.load(Loader=Loader)` исполняет код (CVE-2017-18342); парсинг ×22–258 медленнее JSON (`bando`: 1,24 мс JSON против 34,6 мс CSafeLoader / 320,6 мс SafeLoader) | `docs/current_research/01_yaml_levels-hy4-yaml-research/report.md` §2, §4.4, §7 |
| 15 | Вывод по стратегии | Полный YAML — нет: не достигает целей там, где JSON не «авторский», ломает внешние стандарты и требует C-парсера. Рекомендуется **вариант C**: оставить JSON машинным/внешним форматом; YAML — опциональный авторский слой только для файлов, читаемых Python-инструментами и проходящих через `canonical_json` (следующая волна: `presets`, `shaders/variants`, `prop.json`/`catalog.json`), без stage «полный YAML» | синтез §3–§10 |

---

## 3. Альтернативы и сравнение

| Вариант | Охват | Совместимость с внешними контрактами / C-рантаймом | Объём правок | Риск детерминизма / golden | Обратная совместимость сохранённых настроек | Оценка трудоёмкости | Вердикт |
|---|---|---|---|---|---|---|---|
| **A. Полный YAML** (удалить JSON везде, где возможно) | ~220 файлов, включая `.gen.json`, схемы, golden, `modules.json`, `CMakePresets.json`, настройки, пресеты, каталоги, отчёты | **Невозможно** для `CMakePresets.json` (стандарт CMake), `compile_commands.json` (вывод CMake), JSON Schema (стандарт JSON Schema), части машинных отчётов; для C-рантайма нужен C-YAML-парсер | 31 C/H + 37 Python + 40 тестов + CMake/CI/доки; пересборка ассетов и `.gen.json` | Высокий: любая ошибка резолвера/якорей меняет `canonical_json` → ломаются `source_hash`, `manifest_hash`, `sha256` манифестов, golden; ломаются литеральные JSON-тесты | Высокий: старые JSON-файлы перестанут читаться или потребуют ветки дуального чтения на C | Оценка: 35–60 агент-дней, 1–2 крупных stage; C-YAML-парсер отдельно 5–10 дней | **Отвергнуть** |
| **B. Dual-format везде** (YAML для всех авторских + JSON рядом) | ~25 авторских файлов + возможные C-настройки при желании | Сохранение JSON снимает внешние риски, но для C-настроек/пресетов всё равно нужен YAML-загрузчик в C или отказ от YAML-версии | Уже есть для уровней; новые: 4 пресета + `variants.json` + 17 props + план бенчмарка; плюс правки Python-загрузчиков и тестов | Средний: нужен единый strict-loader и проверка `canonical_json` для каждого нового формата; golden можно не менять при равенстве объектов | Полная (JSON остаётся) | Оценка: 5–9 агент-дней на Python-авторские файлы; C-настройки не трогать | **Допустим как поэтапная реализация C** |
| **C. YAML только для авторских файлов, читаемых Python-инструментами, с JSON-каноном** | `presets/drone_*.json` (входы `mt_preset.c` — C; риск), `shaders/variants.json` (Python `shader_gen.py`), `assets/props/**/prop.json` + `catalog.json` (Python `props_catalog*.py`), опционально `tools/gfx_bench/plan.example.json`; уровни уже по ADR-042 | Внешние стандарты, `.gen.json`, отчёты, C-рантайм-настройки остаются JSON; для пресетов либо не переводить (C-читатель), либо добавить только Python-конвертацию с JSON-каноном | Точечно: 1–3 Python-загрузчика (`shader_gen`/`props_catalog`), тесты, доки; для пресетов — отдельное решение по C-парсеру | Низкий–средний: `variants.json` и `prop.json` участвуют в `canonical_json`-хешах; нужен strict-loader и round-trip проверка | Полная для рантайма: JSON-настройки/пресеты не трогаем | Оценка: 2–4 агент-дня на шейдеры+props (без пресетов); +3–5 дней, если делать YAML-пресеты с C-загрузчиком | **Рекомендуется при желании развивать YAML** |
| **D. Оставить JSON, YAML только уровни (статус-кво ADR-042)** | 0 новых форматов | Полная; всё уже работает и проверено | 0 | Нулевой | Полная | 0 | **Базовая линия; рекомендуется, если цели PO — только уровни** |

Ключевой критерий: в проекте JSON выполняет три разные роли — (1) **внешний/машинный контракт** (CMake, JSON Schema, отчёты, `.gen.json`, golden, `MANIFEST.json`, `meta.json`), (2) **рантайм-хранилище настроек/пресетов**, читаемое собственным C-кодом, (3) **авторский конфиг**, который человек/ИИ редактирует и который затем компилируется в бинарный `.mtlvl` или машинный JSON. YAML даёт выигрыш только в роли (3); в ролях (1)–(2) он либо невозможен, либо добавляет парсер и риски без пользы.

---

## 4. Анализ / архитектура / механизмы

### 4.1. Инвентаризация по категориям (проверено, 2026-12-23)

Полная таблица — Приложение A. Сводка:

| Категория | Файлов | Байт | Примеры | Тип |
|---|---:|---:|---|---|
| `levels/*/gen/*.gen.json` | 114 | 37 372 | `levels/race_ring/gen/gate_hoop_2_4.mesh.gen.json` | генерируемый машинный |
| `assets/props/**/gen/*.gen.json` | 32 | 8 881 | `assets/props/shared/props/tree/gen/tree.mesh.gen.json` | генерируемый машинный |
| `levels/*/{level,golden}.json` | 4 | 261 656 | `levels/bando/level.json` 172 020 Б, `level.yaml` рядом | авторский (dual) + golden |
| `assets/props/**/prop.json` + `catalog.json` | 17 | 66 705 | `assets/props/catalog.json`, `.../prop.json` | авторский + хеши |
| `assets/ui/{manifest,metrics}.json` | 2 | 247 930 | `metrics.json` 235 554 Б, `manifest.json` 12 376 Б | генерируемый/машинный |
| `presets/*.json` | 4 | 44 546 | `drone_5_freestyle.json` 13 807 Б, `input_profile_elrs.json` 2 762 Б | рантайм/авторский |
| `shaders/variants.json` | 1 | 9 655 | описание программ/вариантов | авторский (Python) |
| `tools/schemas/*.json`, `tools/gfx_bench/plan.example.json` | 2 | 62 904 | `level_schema_1_1.json` 62 243 Б | стандарт JSON Schema; шаблон плана |
| Корень: `CMakePresets.json`, `modules.json` | 2 | 12 178 | Presets v6; граф модулей | внешний стандарт / конфиг сборки |
| `tests/**` | 6 | 57 025 | `example_level.json`, `golden_hashes.json`, `stress_scene_golden.json` | фикстуры/golden |
| `research/**` | 20 | 1 982 531 | `det_math_vectors.json` 1 644 435 Б | архив, не редактируется |
| `docs/current_research/**` | 16 | 375 741 | `layout_plan.json` (используется CMake-тестами), `measurements.json` | отчёты/входы тестов |
| **Итого** | **220** | **3 167 124** | | |

Дополнительно рантайм создаёт/читает файлы вне git: `settings_ui.json`, `settings_graphics.json`, `settings_calibration.json`, `settings_hid.json`, `input_profile_custom.json`, `output/logs/<date>/meta.json`, `mtool preview --report` (`mt_output.json`), `bake_report.json`, `build_report.json`, `lm_index.json`, `shader_manifest.json`, `check_* --json-out`, `gfx_bench` (`metadata.json`, `plan.json`, `configs/*.json`, `runs.jsonl`, `runs.csv`), `MANIFEST.json` дистрибутива, `references` кэш (`mtgen_cache.py`). Все они — машинные/логи/отчёты.

### 4.2. C-рантайм и самописные JSON-парсеры (главный барьер)

- `src/app/app_settings.c`: `settings_ui.json` читается эвристикой `json_value()` (`:96`, поиск `"key"` через `strstr`) и мини-парсером `js_parse_string`/`js_find_member` (`:337`, `:401`); `settings_calibration.json` v2 разбирается `json_get_*`/`cal_find_device_entry` (`:592-747`), сохраняется строкой через `snprintf` (`:1318`).
- `src/app/app_graphics.c`: `settings_graphics.json` (`format_version 1`, `$schema` urn) разбирается `app_graphics_parse_json()` (`:515`) с грубой проверкой скобок `ag_json_valid()` (`:198`) и поиском ключей `ag_find_key` (`:155`); запись — `app_graphics_build_json()` (`:249`).
- `src/app/mt_preset.c`: полноценный минимальный рекурсивный JSON-парсер `jp_parse()` (`:85-557`, без аллокаций? DOM `jval`), загрузка пресетов `mt_preset_load_text/file` (`:1346`, `:1376`) и `video_link` (`:1447`, `:1493`), строгая проверка ключей `check_known_keys` (`:827`).
- `src/platform/hid/platform_hid_json.c`: «Минимальный рекурсивный JSON-парсер без внешних библиотек и без аллокаций» (`:1-4`), `hid_profile_from_json` — профиль HID (`format_version 1`).
- `src/app/app_hid_device.c`: `settings_hid.json` — `json_value`/`json_get_string`/`json_get_bool` (`:108-175`).
- `src/ui/ui_garage.c`: `ui_preset_parse_json` (`:856`) и `ui_preset_write_json` (`:1072`) — JSON пресета гаража (`format_version 1`).
- `src/app/app_levels.c`: метаданные уровня из `level.json` (`:104-308`), а для `level.yaml` — примитивный `yaml_parse` только для `meta` (`:318-390`, `:492-535`). Это доказывает, что YAML в C сейчас поддержан лишь как узкий fallback метаданных, а не общий формат.
- `src/app/app_ui_assets.c`: читает `manifest.json` (`:118`); `src/fc_sitl/.../fc_sitl_ext.h` упоминает `settings_bf_nvm.bin` (не JSON).
- `tools/mtbake/mtb_json.c`: отдельный «minimal JSON parser (DOM) and deterministic JSON writer» (`:1`, `:482`), используется `mtb_scene.c` для settings JSON сцены/lightmap.

Вывод: чтобы сделать YAML форматом рантайм-настроек/пресетов, нужен **C-YAML-парсер** (строгий, без тегов/алиасов-бомб, с лимитами, либо вендоринг C-библиотеки), а также переписывание 8+ читателей/писателей и всех unit-тестов, которые сравнивают JSON-строки (`tests/unit/test_app_graphics.c:245-255`, `tests/unit/test_ui_layer.c:734-736`, `tests/unit/test_presets.c:405-452`, `tests/unit/test_platform_hid.c:43-176`, `tests/unit/test_app_calibration.c:102-247`, `tests/unit/test_app_levels.c:56-156`, `tests/unit/test_video_link.c:170-209`). В C нет YAML-зависимости; любая внешняя библиотека требует ADR (`AGENTS.md` п.9) и сборки на 4 платформах, а собственный C-YAML — большой объём кода и рисков безопасности.

### 4.3. Python-инструменты

37 Python-модулей в `tools/` и `scripts/` упоминают JSON (проверено `git grep -l json`). Ключевые читатели/писатели JSON-контрактов:
- `tools/mtool.py`: `level.*` через `load_level_document` (YAML уже поддержан), но также `--cameras` (`json.loads`, `:1661`), отчёты `json.dumps` (`:1889`), `mtlvl_schema`/`props_catalog`.
- `tools/mtlvl_schema.py`, `tools/mtlvl_build.py`, `tools/mtlvl_hash.py`: `load_json_file`/`loads_strict` для схем, `lm_index.json`, `canonical_json`; `json_schema_2020.py` — валидатор Draft 2020-12.
- `tools/props_catalog.py`: `load_json_file` (`:97`) с `_no_dup_pairs`, `catalog.json`/`prop.json` (`:694-807`), `canonical_json`-хеши (`:582,589`).
- `tools/props_catalog_build.py`: пишет `*.gen.json` (`:555-562`), `prop.json` (`:704`), `catalog.json` (`:732`) через `_write_json` (`:504`).
- `tools/shader_gen.py`: читает `shaders/variants.json` (`:666-671`), пишет `shader_manifest.json` (`:1095`).
- `tools/mtbs_build.py`, `tools/mtbake`-обвязки: читают JSON-настройки сцены; `tools/mtgen/{meshspec,texspec}.py` — JSON спецификации.
- `tools/gfx_bench/bench_core.py`, `mt_gfx_bench.py`, `package_bundle.py`: `json.loads`/`json.dumps`, `plan.example.json`, `runs.jsonl`, `MANIFEST.json` (`bench_core.py:827`, `mt_gfx_bench.py:780-812`, `package_bundle.py:257`).
- `scripts/`: `check_deps.py` (`modules.json`), `check_flags.py` (`compile_commands.json`), `size_report.py` (`.json` как данные, `:36`), `detmath_compare.py`, `hashes_compare.py`, `compare_flight_log_bb.py`, `bisect_replay.py` — отчёты/логи JSON.

Перевод каждого такого формата на YAML означает либо единый загрузчик (по образцу `tools/level_yaml.py`), либо дуальные ветки, плюс тесты на round-trip. Но для большей части из них JSON — это **выходной/внешний** формат, где YAML не нужен.

### 4.4. Тесты, CI, сборка, упаковка

- `CMakeLists.txt` прямо перечисляет JSON-пути: пресеты (`:646`, `:1278-1282`, `:1307-1309`, `:1373-1375`), фикстуры `tests/fixtures/mtlvl/example_level.json`, `tests/fixtures/rr_ref/*.json`, `tests/fixtures/stress/stress_scene_golden.json`, `docs/current_research/02_level_race_ring/layout_plan.json` (`:1606,1616`), `levels/bando/level.json` (`:1624`). Переименование/смена формата ломает CMake-тесты и их аргументы.
- CI: `.github/workflows/ci.yml` запускает `scripts/check_deps.py --modules modules.json` и `scripts/check_flags.py --compile-commands build/*/compile_commands.json` (`:64-65,110-111,160-161,254-255,400-401`); `betaflight.yml` — то же; `ci/ci_pipeline.yml` упоминает `CMakePresets.json`, `modules.json`, `det_math/hashes.json` и `--json-out`.
- Упаковка/переносимость: `CMakeLists.txt:652-661` staging `levels/`, `presets/`, `assets/ui/` рядом с `mt_app`; `tools/gfx_bench/package_bundle.py:21-31` кладёт `plan.example.json` и каталоги `levels`, `presets`; `scripts/size_report.py` считает `.json` данными (`DATA_SUFFIXES = {".json", ".glsl", ".md"}`), бюджет данных 2 МиБ.
- Тесты Python: 40 файлов упоминают JSON; 6 tooling-тестов уровня уже проверяют dual-format YAML (`test_level_yaml*.py`), остальные читают JSON/golden/`bake_report.json`/`runs.jsonl`/`MANIFEST.json`.
- Документация: `docs/DEV_SETUP.md`, `docs/handoff/{mt_app,render_retro,ui_layer,platform_hid,fc_sitl,ci_testing}.md`, `docs/perf/*`, ADR-029/035/038/039/042, `docs/audit/*`, `docs/STATUS.md` — 725 упоминаний ключевых JSON-имён; полная миграция потребует массовой правки доков (или расхождения кода и документации).

### 4.5. Совместимость сохранённых настроек и внешних инструментов

- Пользовательские файлы, созданные ранее: `settings_ui.json`, `settings_graphics.json` (v1), `settings_calibration.json` (v2 и legacy `calibration_settings.json` v1), `settings_hid.json`, `input_profile_custom.json`, `presets/input_profile_elrs.json` (format_version 1), `presets/drone_*.json` (format_version 2). Если приложение начнёт писать только `.yaml`, старые файлы нужно читать в dual-режиме с явным приоритетом и миграцией; иначе — потеря калибровки, графики, HID-выбора. В C это отдельная логика и тесты, которых сейчас нет (кроме миграции v1→v2 калибровки).
- Внешние инструменты: CMake (`--preset` читает только `CMakePresets.json`), JSON Schema валидаторы (схемы — JSON, `$schema` — URL JSON Schema), IDE/инструменты, читающие `compile_commands.json`, `scripts/size_report.py`, `check_flags.py`. Их нельзя перевести на YAML без замены инструментов; `CMakePresets.json` и `compile_commands.json` должны остаться JSON (стандарты CMake).
- Пользовательские отчёты/логи (`mtool preview --report`, `bake_report.json`, `meta.json`, `runs.jsonl`, `runs.csv`, `MANIFEST.json`, `check_* --json-out`) — это машинный интерфейс для скриптов/сравнений/CI; YAML здесь только ухудшит совместимость и увеличит зависимость от YAML-парсера в анализаторах.

---

## 5. Математика и алгоритмы

Применимо в части канонизации и оценки объёма:

1. **Инвариант канонизации** (уже принят для уровней, `tools/mtlvl_hash.py:136-173`): `canonical_json(doc)` сортирует ключи, печатает без пробелов, UTF-8 без BOM, float `%.9g`, int `str()`, запрещает нефинитные числа и нестроковые ключи. Для любого нового YAML-формата, участвующего в хешах (`prop.json` → `manifest_hash`, `catalog.json` → `catalog_hash`, `variants.json` → `shader_manifest.json`), обязателен инвариант `canonical_json(load_yaml(f)) == canonical_json(load_json(f))`; иначе меняются хеши и ломаются проверки каталога/сборки.
2. **Оценка доли мигрируемого объёма**: от общего 3 167 124 Б авторские файлы (25 файлов) составляют примерно 244 200 (levels) + 44 546 (presets) + 9 655 (shaders) + 66 705 (props) + 661 (plan) ≈ 365 767 Б = **11,5 %** объёма всех JSON; при этом 26,6 % объёма — `levels/level.json` (уже имеют YAML-пару), а 73,6 % — `research/`+`docs/` (архив/отчёты, не подлежат переводу) и генерируемые/машинные файлы. То есть «полный YAML» затронет подавляющее число файлов, но реальная польза для авторства — лишь в этих ~11,5 %.
3. **Оценка объёма `.gen.json`**: 146 файлов, но всего 46 253 Б (в среднем 317 Б/файл); их перевод не даёт выигрыша по размеру и требует переписывания `mtgen`/`props_catalog_build` и пересборки ассетов.
4. **Оценка стоимости парсинга** (из RESEARCH-10, проверено): `bando/level.json` 1,24 мс `json.loads`; 34,59 мс `CSafeLoader`; 320,62 мс `SafeLoader`; restricted-загрузчик ~292 мс. Для настроек C-рантайма парсинг JSON и так минимален (самописные сканеры), а C-YAML-парсер добавит код/память/время на каждом запуске/сохранении (оценка: десятки–сотни строк C и единицы–десятки миллисекунд на файл, если писать свой парсер; точный замер невозможен без реализации — помечено как оценка).

---

## 6. Данные и форматы

### 6.1. Классификация JSON: авторский конфиг vs внешний/машинный контракт

| Файл/группа | Назначение | Класс | Можно ли YAML | Почему |
|---|---|---|---|---|
| `levels/*/level.json` | авторское описание уровня | авторский (dual) | **Уже есть** `level.yaml` (ADR-042) | канонизация в JSON, `.mtlvl` не меняется |
| `presets/drone_*.json` | параметры дрона (format_version 2) | авторский + рантайм C | Только dual-format с JSON-каноном или не трогать | читает C `mt_preset.c`; тесты ждут JSON-строки; пресеты входят в упаковку и `test_video_link` |
| `presets/input_profile_elrs.json` | HID-профиль (format_version 1) | рантайм/авторский | Только dual или не трогать | C `platform_hid_json.c` читает JSON; файл упаковывается и передаётся `mt_app` |
| `shaders/variants.json` | описание шейдерных программ/вариантов | авторский (Python) | Да, при strict-loader + round-trip | читает только `tools/shader_gen.py` (Python); `shader_manifest.json` остаётся JSON |
| `assets/props/**/prop.json`, `assets/props/catalog.json` | манифесты props и индекс | авторский + хеши | Да, при строгом `canonical_json`-равенстве | читают `props_catalog.py`/`props_catalog_build.py`; `manifest_hash`/`catalog_hash` должны совпасть |
| `tools/gfx_bench/plan.example.json` | шаблон плана бенчмарка | авторский (Python) | Да (низкий приоритет) | читает `bench_core.py:827`; но `plan.json`/`metadata.json`/`runs.jsonl` остаются JSON |
| `tools/schemas/level_schema_1_1.json` | JSON Schema 1.1 | **машинный/внешний стандарт** | **Нет** | JSON Schema Draft 2020-12 — формат JSON; валидатор `json_schema_2020.py` и `$schema` |
| `modules.json` | граф модулей сборки | конфиг сборки/CI | Технически можно (Python), но бессмысленно | читает `scripts/check_deps.py`; CI передаёт `--modules modules.json`; нет цели «уменьшить/упростить авторство» |
| `CMakePresets.json` | пресеты CMake | **внешний стандарт CMake** | **Нет** | CMake читает только JSON Presets (v6) |
| `compile_commands.json` | база компиляции | **вывод CMake** | **Нет (не наш файл)** | генерируется CMake, читается `check_flags.py` |
| `levels/*/golden.json` | golden-хеши уровня | машинный/тестовый | **Нет смысла** | читается/сравнивается тестами; должен оставаться стабильным JSON |
| `tests/fixtures/**/*.json` | фикстуры/эталоны | тестовый машинный | Частично (только при обновлении тестов) | `example_level.json` — уровень 1.0; golden/камеры/стресс — эталоны; пути зашиты в CMake |
| `.gen.json` (146 файлов) | выход генераторов мешей/текстур | **генерируемый машинный** | **Нет** | генерируются `mtgen`/`props_catalog_build`; участвуют в хешах/сборке; выигрыша 0 |
| `assets/ui/manifest.json`, `metrics.json` | ассеты UI, метрики шрифтов | генерируемый машинный | **Нет** | `manifest.json` содержит `sha256` от `metrics.json`; читает `app_ui_assets.c:118`, `ui_font_data.c` |
| `research/**` (20 файлов) | архив исследования/векторы | архив | **Запрещено** | `research/` не редактируется (`AGENTS.md` п.4); 1,98 МБ |
| `docs/current_research/**` (16) | отчёты/замеры/планы | документация/входы тестов | **Нет** | `layout_plan.json` используется CMake-тестами; отчёты — артефакты исследований |
| Рантайм: `settings_ui.json`, `settings_graphics.json`, `settings_calibration.json`, `settings_hid.json`, `input_profile_custom.json` | пользовательские настройки/калибровка/HID | **рантайм-хранилище C** | **Нет** (без C-YAML и миграции) | самописные JSON-парсеры/писатели; критические пользовательские данные; версии форматов |
| Отчёты/логи: `mt_output.json`, `bake_report.json`, `build_report.json`, `lm_index.json`, `shader_manifest.json`, `meta.json`, `check_* --json-out`, `MANIFEST.json`, `metadata.json`, `plan.json`, `configs/*.json`, `runs.jsonl`, `runs.csv` | машинные выходы/логи | **машинный/внешний** | **Нет** | потребители — скрипты/CI/анализ; YAML усложнит парсинг и не даст пользы |

### 6.2. Внешние стандарты (проверено по первичным источникам)

- **CMake Presets**: `CMakePresets.json` в репозитории имеет `"version": 6` и `cmakeMinimumRequired` — формат CMake Presets, читается CMake; YAML не поддерживается (CMake 3.23+ Presets v6, см. документацию CMake, дата обращения 2026-12-23).
- **JSON Schema**: `tools/schemas/level_schema_1_1.json` объявляет `"$schema": "https://json-schema.org/draft/2020-12/schema"`; JSON Schema — формат описания на JSON, валидатор `tools/json_schema_2020.py` реализует Draft 2020-12.
- **compile_commands.json**: формат Clang/CMake Compilation Database, генерируется CMake при `CMAKE_EXPORT_COMPILE_COMMANDS=ON`; читается `scripts/check_flags.py` и CI.
- **YAML 1.2.2**: `yaml.safe_load`/PyYAML реализует YAML 1.1-резолверы с неоднозначностями (`yes/no`, даты, окталы), что уже подтверждено edge-тестами RESEARCH-10; restricted-обёртка обязательна.

### 6.3. Детерминизм, канонизация и версионирование

- `tools/mtlvl_hash.py:136-173` — единственный канонизатор для `source_hash`; `include/mt_api/render_retro.h:217` фиксирует `source_hash = xxHash64 of canonical source JSON`; `.mtlvl` v1 не меняется.
- `props_catalog.py:582,589` считает `manifest_hash`/`catalog_hash` от `canonical_json` объекта; `assets/ui/manifest.json` — `sha256` `metrics.json`; `shaders` манифест — детерминированный JSON (`shader_gen.py:1095`).
- Если переводить `prop.json`/`catalog.json`/`variants.json` на YAML, канонизация должна дать **побайтово тот же объект**, иначе изменятся `manifest_hash`/`catalog_hash`/`shader_manifest.json` и golden-проверки; значит нужен тот же restricted-загрузчик (`tools/level_yaml.py` уже есть) и round-trip-тесты.
- Настройки C имеют `format_version` (`settings_ui` — неявно поля, `settings_graphics` v1, `settings_calibration` v2, HID v1, пресеты v2). Смена синтаксиса файла без смены версии/dual-чтения ломает совместимость; поднимать версии и писать миграции — дополнительная цена.

---

## 7. Производительность

| Аспект | Факт / оценка | Комментарий |
|---|---|---|
| Размер исходников | YAML-уровни дают −46,7 % / −47,6 % (проверено RESEARCH-10); для `.gen.json`/настроек/отчётов выигрыш близок к 0 или отрицателен (YAML-синтаксис с отступами/кавычками на мелких файлах) | **проверено** для уровней; **оценка** для остальных (мелкие файлы 300–4000 Б) |
| Парсинг Python | `json.loads` 0,65/1,24 мс против 14,3/34,6 мс `CSafeLoader` и 133/320 мс `SafeLoader` на `race_ring`/`bando` | **проверено** (RESEARCH-10 §7); для мелких файлов абсолютные затраты малы, но на C-рантайме парсинг идёт при каждом запуске/сохранении |
| Парсинг C | Сейчас самописный JSON-сканер без аллокаций (`platform_hid_json.c:1-4`), `strstr`-эвристики (`app_settings.c:96`). Для YAML нужен C-парсер с отступами/потоками/якорями; оценка: минимум сотни строк C и заметно больший объём кода/памяти на файл | **оценка**; требуется прототип и замер |
| Сборка/CI | Полный перевод добавит обновление CMake-аргументов, тестов, CI-скриптов; время CI определяется сборкой/тестами, а не парсингом JSON | **оценка**; при dual-format уровней время не изменилось (JSON остаётся) |
| Размер дистрибутива | `size_report.py` считает `.json` в `data` (бюджет 2 МиБ); замена JSON на YAML не даст заметного снижения для 25 авторских файлов (~0,37 МБ), а вендоринг PyYAML уже +0,21 МиБ (уровни) | **проверено** по `scripts/size_report.py:36`; оценка выигрыша |

---

## 8. Детерминизм и надёжность

| Аспект | Риск при полном YAML | Подтверждение |
|---|---|---|
| `source_hash`/`.mtlvl` | Уровни уже dual и проверены; перевод других файлов на YAML не должен менять их канон, но любая ошибка резолвера меняет `canonical_json` | RESEARCH-10 §6.3, ADR-042; `tools/mtlvl_hash.py` |
| Хеши `prop.json`/`catalog.json` | `manifest_hash`/`catalog_hash` пересчитаются при малейшем отличии объекта; нужно сверять до/после | `tools/props_catalog.py:582,589` |
| Golden-тесты | `tests/fixtures/rr_ref/*.json`, `stress_scene_golden.json`, `levels/*/golden.json`, `tests/fixtures/mtlvl/example_level.json` — эталоны и аргументы CMake; перевод меняет имена/пути/байты | `CMakeLists.txt:1424-1624` |
| C-настройки | Потеря/нечитаемость старых `settings_*.json`, `input_profile_custom.json`; нужен dual-reader и миграции; риски безопасности YAML в C (теги, алиасы, лимиты) | `app_settings.c`, `app_graphics.c`, `mt_preset.c`, `platform_hid_json.c` |
| Python/CI | `check_deps.py`/`check_flags.py`/`size_report.py`/`gfx_bench` ожидают JSON; YAML-парсер нужно вендорить/импортировать и обрабатывать ошибки | `scripts/*`, `tools/gfx_bench/*` |
| Кроссплатформенность | YAML чувствителен к отступам/табуляции/CRLF/Unicode/якорям; в C и Python поведение разных парсеров различается; `safe_load` создаёт `date`/`nan` | RESEARCH-10 §4.4, §8 |
| Обратная совместимость | Без явного решения «JSON остаётся полноправным входом» ломаются старые файлы пользователей и внешние потребители отчётов | `docs/handoff/mt_app.md` §форматы; `docs/DEV_SETUP.md` |

---

## 9. Риски

| Риск | Вероятность | Влияние | Смягчение |
|---|---|---|---|
| Полный перевод ломает внешние стандарты (`CMakePresets.json`, `compile_commands.json`, JSON Schema) | Высокая (если делать буквально) | Блокер сборки/валидации | Исключить эти файлы из миграции; зафиксировать в ADR «JSON — внешний контракт» |
| Потеря/нечитаемость сохранённых настроек пользователей | Высокая при смене расширения без dual-read | Высокое (калибровка, HID, графика) | Не менять формат рантайм-настроек; при желании — dual-read + миграция с версией |
| Рост C-кода и поверхности атак (YAML-парсер) | Высокая при заходе в рантайм | Высокое (память, безопасность, размер) | Не внедрять YAML в C-рантайм; оставить JSON-парсеры |
| Ломка хешей (`manifest_hash`, `catalog_hash`, `source_hash`, `sha256` манифестов) | Средняя при YAML для props/шейдеров | Высокое (golden/каталог/сборка) | Строгий loader + обязательный round-trip `canonical_json`; тесты до/после |
| Ломка golden/CMake-путей тестов | Высокая при массовом переименовании | Среднее–высокое | Не переименовывать фикстуры/golden; для новых форматов — отдельные файлы и явные аргументы |
| Расхождение документации и кода (725 упоминаний в docs/include/src/tests) | Высокая | Среднее | Обновлять доки точечно; не делать массовую замену ради замены |
| Неочевидные ошибки YAML (отступы, скаляры, дубликаты, alias-бомбы) в новых авторских файлах | Средняя | Среднее | Использовать `tools/level_yaml.py` (restricted), лимиты, `MT-E-FORMAT` с `line:col`, негативные тесты |
| Запрет на внешние зависимости/бинарники (`AGENTS.md` п.9) | Средняя | Среднее | Вендоринг PyYAML уже одобрен для уровней; для C — не добавлять без ADR |
| Трудозатраты/расползание stage | Высокая | Среднее–высокое | Не открывать stage «полный YAML»; ограничиться авторскими Python-форматами отдельными задачами |

---

## 10. Рекомендации и план проверки/внедрения

> Рекомендации — вход для решения оркестратора/product-owner, а не само решение.

1. **Зафиксировать границу «JSON — машинный/внешний контракт».** В отдельном ADR (или дополнении к ADR-042) перечислить файлы, которые остаются JSON независимо от YAML-авторства: `CMakePresets.json`, `compile_commands.json`, `tools/schemas/*.json`, `modules.json`, `.gen.json`, `assets/ui/{manifest,metrics}.json`, `levels/*/golden.json`, `tests/fixtures/rr_ref/*`, `tests/fixtures/stress/*`, `research/**`, `docs/current_research/**`, все отчёты/логи (`mt_output.json`, `bake_report.json`, `build_report.json`, `lm_index.json`, `shader_manifest.json`, `meta.json`, `MANIFEST.json`, `metadata.json`, `plan.json`, `runs.jsonl`, `check_* --json-out`) и рантайм-настройки C (`settings_ui.json`, `settings_graphics.json`, `settings_calibration.json`, `settings_hid.json`, `input_profile_custom.json`).
2. **Не переводить рантайм-настройки и пресеты на YAML**, пока не появится отдельное решение PO + ADR на C-YAML-парсер/формат; текущий C-код и тесты завязаны на JSON, а выигрыш для пользователя нулевой (пользователь эти файлы не редактирует вручную).
3. **Если PO хочет расширить YAML-авторство** — только вторая волна, отдельными задачами, с JSON-каноном и без удаления JSON:
   - **Задача A (низкий риск):** `shaders/variants.json` → `variants.yaml` (dual-format), загрузчик в `tools/shader_gen.py` через `tools/level_yaml.py`; `shader_manifest.json` остаётся JSON; round-trip `canonical_json` и тест `test_shader_gen.py`.
   - **Задача B (средний риск):** `assets/props/**/prop.json` + `assets/props/catalog.json` → YAML-варианты (dual), загрузчик в `tools/props_catalog.py`/`props_catalog_build.py`; обязательная проверка `manifest_hash`/`catalog_hash` до/после; `gen/*.gen.json` не трогать.
   - **Задача C (низкий приоритет):** `tools/gfx_bench/plan.example.json` → `plan.example.yaml` (пример только для чтения `bench_core.py`), машинные `plan.json`/`metadata.json`/`runs.jsonl` не трогать.
   - **Задача D (только по отдельному решению):** YAML-версии `presets/drone_*.json` без удаления JSON; требует либо dual-загрузчика в Python с канонизацией в JSON для C (`mt_preset.c` читает JSON), либо C-YAML-парсера — последнее не рекомендуется в MVP.
4. **Не выделять отдельный stage «Полный переход JSON→YAML».** Максимум — небольшая задача/эпик «YAML authoring layer, phase 2» в рамках существующего этапа документации/инструментов, с критериями готовности ниже; полный перевод оценивается в 35–60 агент-дней (оценка) и не даёт пропорциональной пользы.
5. **Критерии готовности для любой будущей YAML-задачи (DoD):**
   - JSON-файл не удаляется; оба входа дают побайтово равный `canonical_json` (или равные хеши `manifest_hash`/`catalog_hash`/`source_hash`);
   - используется единый restricted-загрузчик (`tools/level_yaml.py` или его обобщение), ошибки `MT-E-FORMAT` с `line:col`, лимиты alias/размера/глубины;
   - негативные тесты (теги, дубликаты, `yes/no`, даты, `010`, `1:30`, `.inf/.nan`, alias-бомба, табуляция, неверный indent) и round-trip-тест;
   - `check_mojibake`, `git diff --check`, `ctest -LE slow`, профильные pytest/скрипты, `check_deps/flags/symbols` — зелёные;
   - документация (`docs/DEV_SETUP.md`, `docs/handoff/*`, README каталога) обновлена; внешние контракты и golden не изменены.
6. **План проверки (если PO решит делать задачи A–C):** на каждую задачу — прототип конвертации в temp, сравнение `canonical_json`/хешей, прогон существующих тестов на JSON-входе и новом YAML-входе, негативные тесты, замер времени парсинга; откат = удаление YAML-файла/ветки загрузчика (JSON остаётся).

---

## 11. Источники

**Проверенное:**
- `git ls-files "*.json"` и подсчёт размеров в worktree `research/RESEARCH-012-full-json-yaml` (коммит `433d314`, 2026-12-23): 220 файлов, 3 167 124 Б; разбивка по категориям — Приложение A.
- `src/app/app_settings.c:96,337,401,592-747,1318`; `src/app/app_graphics.c:155,198,249,515`; `src/app/mt_preset.c:1-10,85-557,1346,1376,1447,1493`; `src/platform/hid/platform_hid_json.c:1-4`; `src/app/app_hid_device.c:108-175`; `src/ui/ui_garage.c:856,1072`; `src/app/app_levels.c:104-535`; `src/app/app_ui_assets.c:118`; `tools/mtbake/mtb_json.c:1,482` — самописные JSON-парсеры/писатели и узкий `yaml_parse` метаданных.
- `include/mt_api/platform_hid.h:361` (JSON-профиль HID), `include/mt_api/ui_layer.h:553,631,867` (`settings_ui.json`, JSON-схема `drone_preset.schema.json`, парсер/сериализатор JSON), `include/mt_api/render_retro.h:217` (`source_hash` канонического JSON).
- `tools/props_catalog.py:97,582,589,694-807`; `tools/props_catalog_build.py:504-505,555-562,704-732`; `tools/shader_gen.py:666-671,1095`; `tools/mtool.py:10,20-24,1025,1661,1889,1917-1946`; `tools/mtlvl_hash.py:136-173`.
- `CMakeLists.txt:646,652-661,1278-1282,1424-1624`; `.github/workflows/{ci.yml,betaflight.yml}`; `ci/ci_pipeline.yml`; `scripts/{check_deps.py,check_flags.py,size_report.py:36}`; `tools/gfx_bench/{package_bundle.py:21-31,257,bench_core.py:476,514,827,mt_gfx_bench.py:780-812}`.
- `tests/unit/{test_app_graphics.c:245-255,test_ui_layer.c:734-736,test_presets.c:405-452,test_platform_hid.c:43-176,test_app_calibration.c:102-247,test_app_levels.c:56-156,test_video_link.c:170-209}`; `tests/tooling/*` (40 файлов с JSON); `docs/DEV_SETUP.md:299-345`; `docs/adr/ADR-042-level-yaml-authoring.md`; `docs/current_research/01_yaml_levels-hy4-yaml-research/report.md` §2, §4.4, §6.3, §7.
- JSON Schema Draft 2020-12 — https://json-schema.org/draft/2020-12/schema (2026-12-23), объявлен в `tools/schemas/level_schema_1_1.json:1-3`.
- CMake Presets (формат JSON, версия 6) — https://cmake.org/cmake/help/latest/manual/cmake-presets.7.html (2026-12-23); проверено `CMakePresets.json:1-3` (`"version": 6`, `cmakeMinimumRequired`).
- YAML 1.2.2 Specification — https://yaml.org/spec/1.2.2/ (2026-12-23); неоднозначности PyYAML `SafeLoader` и CVE-2017-18342 подтверждены тестами в `docs/current_research/01_yaml_levels-hy4-yaml-research/report.md` §4.4.

**Не проверено (оценка/предположение):**
- Трудоёмкость вариантов A (35–60 агент-дней), B (5–9), C (2–4 без пресетов; +3–5 с YAML-пресетами) — экспертная оценка по объёму файлов/читателей, не замер.
- Стоимость C-YAML-парсера (сотни строк C, десятки мс на файл) — оценка без реализации; проверять прототипом при отдельном ADR.
- Выигрыш размера YAML для мелких авторских файлов (presets/shaders/props) — не измерялся; для уровней измерен в RESEARCH-10; для мелких файлов вероятен около нуля или отрицательный из-за отступов/кавычек; проверять конвертером.
- Влияние на реальное время CI — оценка; определяется сборкой/тестами, не парсингом JSON.
- Наличие других внешних потребителей JSON-отчётов вне репозитория — не проверялось; исходить из консервативного предположения, что они есть.

---

## Приложения

### Приложение A. Полная инвентаризация JSON-файлов git (2026-12-23)

**Сводка по каталогам (файлов / байт):**

| Категория | Файлов | Байт |
|---|---:|---:|
| `levels/*/gen/*.gen.json` | 114 | 37 372 |
| `assets/props/**/gen/*.gen.json` | 32 | 8 881 |
| `levels/*/{level,golden}.json` | 4 | 261 656 |
| `assets/props/**/prop.json` + `catalog.json` | 17 | 66 705 |
| `assets/ui/{manifest,metrics}.json` | 2 | 247 930 |
| `presets/*.json` | 4 | 44 546 |
| `shaders/variants.json` | 1 | 9 655 |
| `tools/{schemas/level_schema_1_1.json,gfx_bench/plan.example.json}` | 2 | 62 904 |
| корень: `CMakePresets.json`, `modules.json` | 2 | 12 178 |
| `tests/**` | 6 | 57 025 |
| `research/**` | 20 | 1 982 531 |
| `docs/**` | 16 | 375 741 |
| **Итого** | **220** | **3 167 124** |

**Не-генеративные JSON крупнее 10 КБ (проверено):**

| Байт | Файл |
|---:|---|
| 235 554 | `assets/ui/metrics.json` (и копия `docs/current_research/06_ui_design_night_crt/atlas/metrics.json`) |
| 172 020 | `levels/bando/level.json` (рядом `level.yaml` 79 395 Б) |
| 72 180 | `levels/race_ring/level.json` (рядом `level.yaml` 31 068 Б) |
| 62 243 | `tools/schemas/level_schema_1_1.json` |
| 40 581 | `tests/fixtures/mtlvl/example_level.json` (и копия `research/05_graphics_levels/example_level.json`) |
| 33 753 | `research/05_graphics_levels/level_schema.json` (архив) |
| 23 030 | `docs/current_research/09_9600gt_perf/measurements.json` |
| 18 259 | `docs/current_research/08_flight_control_parity/measurements.json` |
| 17 666 | `research/02_fc_sitl/fc_config.schema.json` (архив) |
| 16 329 | `levels/race_ring/golden.json` |
| 15 476 | `docs/current_research/03_level_bando/layout_plan.json` |
| 14 515 | `docs/current_research/01_levels_common/props_catalog.schema.proposed.json` |
| 14 101 | `presets/drone_7_longrange.json` |
| 13 876 | `presets/drone_3_cinewhoop.json` |
| 13 807 | `presets/drone_5_freestyle.json` |
| 13 726 | `docs/current_research/01_levels_common/level_schema_1_1.delta.proposed.json` |
| 13 039 | `docs/current_research/02_level_race_ring/layout_plan.json` |
| 12 376 | `assets/ui/manifest.json` |
| 11 189 | `docs/current_research/07_build_speedup/measurements.json` |
| 9 655 | `shaders/variants.json` |
| 9 587 | `CMakePresets.json` |
| 7 082 | `docs/current_research/01_levels_common/level_with_track.example.json` |
| 6 385 | `research/04_aerodynamics/test_vectors/trajectories.json` (архив) |
| 6 231 | `research/08_build_qa/CMakePresets.json` (архив) |
| 6 186 | `assets/props/catalog.json` |
| 5 683 | `research/05_graphics_levels/shaders/variants.json` (архив) |
| 5 500 | `research/07_hid_audio/presets/input_profile_elrs.json` (архив) |
| 5 490 | `docs/current_research/04_fpv_lenses/profiles.json` |
| 5 400 | `tests/fixtures/stress/stress_scene_golden.json` |
| 4 876 | `docs/current_research/06_ui_design_night_crt/atlas/coverage_report.json` |
| 4 619 | `research/06_camera_ui/drone_preset.schema.json` (архив) |
| 3 016–4 016 | `assets/props/**/prop.json` (16 файлов) |
| 3 747 | `tests/fixtures/rr_ref/level_render_cameras.json` |
| 3 145 | `tests/fixtures/rr_ref/level_render_hashes.json` |
| 2 762 | `presets/input_profile_elrs.json` |
| 2 591 | `modules.json` |
| 2 094 | `tests/fixtures/rr_ref/golden_cameras.json` |
| 2 058 | `tests/fixtures/rr_ref/golden_hashes.json` |
| 1 127 | `levels/bando/golden.json` |
| 661 | `tools/gfx_bench/plan.example.json` |

*Примечание:* 146 `.gen.json` (по 300–590 Б) перечислены в `git ls-files "levels/*/gen/*.gen.json"` и `"assets/props/**/gen/*.gen.json"`; их полный список воспроизводится командой `git ls-files "*.gen.json"`.

### Приложение B. Трассировка «файл → читатель/писатель → формат»

| Файл/группа | Читатель | Писатель | Формат/контракт |
|---|---|---|---|
| `levels/*/level.{json,yaml}` | `tools/mtlvl_schema.py`/`mtlvl_build.py`/`mtool.py` (Python); C: `app_levels.c` читает meta (`level.json` и узкий `level.yaml`) | автор/эмиттер `level_yaml_dump.py` | dual-format (ADR-042), канон JSON |
| `levels/*/golden.json` | тесты/скрипты | генерация при обновлении эталонов | машинный эталон |
| `levels/*/gen/*.gen.json` | `mtgen`/сборка/`props_catalog` | `tools/mtgen/*` | генерируемый машинный |
| `assets/props/catalog.json`, `prop.json` | `tools/props_catalog.py` (`load_json_file:97`) | `tools/props_catalog_build.py` (`_write_json:504`) | авторский + `canonical_json`-хеши |
| `assets/ui/{manifest,metrics}.json` | `src/app/app_ui_assets.c:118`, `tools/...` | генератор шрифтового атласа | генерируемый машинный (`sha256`) |
| `presets/drone_*.json` | C `mt_preset.c:1346,1376`; `test_presets.c`, `test_video_link.c`; Python `bench_core.py` | автор/редактор | рантайм+упаковка, format_version 2 |
| `presets/input_profile_elrs.json`, `input_profile_custom.json` | C `platform_hid_json.c` (`hid_profile_from_json`) | `app_settings_save_hid_profile` (`app_settings.c:1464`) | рантайм/упаковка, format_version 1 |
| `shaders/variants.json` | `tools/shader_gen.py:666` | автор | авторский (Python); `shader_manifest.json` — выход |
| `tools/gfx_bench/plan.example.json` | `tools/gfx_bench/bench_core.py:827` | автор | шаблон; машинные отчёты рядом — JSON/JSONL/CSV |
| `tools/schemas/level_schema_1_1.json` | `tools/json_schema_2020.py` / `mtlvl_schema.py` | автор схемы | JSON Schema Draft 2020-12 |
| `modules.json` | `scripts/check_deps.py` (CI) | автор | конфиг сборки |
| `CMakePresets.json` | CMake | автор | стандарт CMake Presets v6 |
| `compile_commands.json` | `scripts/check_flags.py` (CI) | CMake | стандарт Compilation Database |
| `settings_ui.json` | `app_settings.c` (`json_get_*:1159-1198`) | `app_settings_save:1318` | рантайм, C JSON |
| `settings_graphics.json` | `app_graphics.c:515` | `app_graphics.c:249` | рантайм, v1, C JSON |
| `settings_calibration.json` | `app_settings.c:928-1019` | `app_settings.c:1023-1092` | рантайм, v2 (+legacy v1), C JSON |
| `settings_hid.json` | `app_hid_device.c:108-212` | `app_hid_device.c` | рантайм, C JSON |
| `output/logs/*/meta.json` | тесты/анализаторы | `app_flight_log.c:270` | машинный лог |
| `mt_output.json`, `bake_report.json`, `build_report.json`, `lm_index.json`, `shader_manifest.json` | скрипты/тесты | `mtool.py`, `mtbs_build.py`, `shader_gen.py` | машинные отчёты |
| `runs.jsonl`, `plan.json`, `metadata.json`, `MANIFEST.json` | `gfx_bench`/анализ | `mt_gfx_bench.py`, `package_bundle.py` | машинные артефакты |
