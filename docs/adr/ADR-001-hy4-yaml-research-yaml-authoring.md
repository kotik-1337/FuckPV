# ADR-001-hy4-yaml-research — Авторский формат уровней YAML (dual-format) и вендоринг PyYAML

**Дата:** 2026-12-23. **Статус:** принято оркестратором ветки `hy4-yaml-research` по решениям PO 2026-12-23; **реализация не начата** (отдельная задача по явному указанию PO).

**Нумерация:** локальный ID ветки `hy4-yaml-research` по `docs/ORCHESTRATOR.md` §0.4; при слиянии в `main` оркестратор `main` присваивает глобальный `ADR-NNN` и фиксирует соответствие в `docs/ORCHESTRATOR_LOG.md`.

## Контекст

- Исследование `RESEARCH-001-hy4-yaml-research` (`docs/current_research/01_yaml_levels-hy4-yaml-research/report.md`, PR #164, слит в `hy4-yaml-research` `032c726`) сравнило полный перевод описания уровней с JSON на YAML и добавление YAML при сохранении JSON.
- Проверенные числа на уровнях MVP: `race_ring` 72 180 → 38 470 Б (−46,7 %), `bando` 172 020 → 90 120 Б (−47,6 %); с anchors/aliases −60,1 % / −60,6 %; дублирующиеся структуры 32,2 % / 38,3 % канонического JSON; оценка токенов падает ~40–60 %. Round-trip `canonical_json`, `source_hash` (`0xd8405dad2886210c`, `0x0b8842e57011ca06`) и компиляция `.mtlvl` побайтово совпадают с JSON-путём.
- Цена: парсинг YAML в ~27–258 раз медленнее `json.loads`; `yaml.safe_load` по умолчанию неоднозначен (`yes/no`, даты, `010`, `1:30`, `.inf/.nan`, дубликаты ключей), `yaml.load(..., Loader=yaml.Loader)` исполняет произвольный код (CVE-2017-18342); alias-бомба 291 Б → 196 653 Б канона; встроенный offline Python дистрибутива (`output/t137-benchmark/python/python.exe`) модуль `yaml` не содержит.
- Решения PO 2026-12-23 (`L-003-hy4-yaml-research`, `L-004-hy4-yaml-research`, `L-005-hy4-yaml-research`): dual-format; приоритет «размер/токены» перед полным устранением копипаста; `level.yaml`; явный путь без тихого автопоиска; anchors для повторов ≥75 Б; комментарии `#` разрешены; вендоринг PyYAML; `sha256` в отчёте `mtool preview` от `canonical_json`.

## Решение

1. **Dual-format без изменения контрактов.** Добавляется YAML как авторский слой описания уровней; `level.json` сохраняется как полноправный вход и не удаляется. Не изменяются: `.mtlvl` v1, `include/mt_api/` (включая `MT_API_VERSION` и `render_retro.h:217` `source_hash` — xxHash64 канонического исходного JSON), JSON Schema 1.1 (`tools/schemas/level_schema_1_1.json`), `tools/json_schema_2020.py`, `tools/mtlvl_hash.py`, `tools/mtlvl_decode.py`, C-код, golden `.mtlvl`, `ADR-029` §6 и формулировка `research/CONSTRAINTS.md` C9.
2. **Имя и выбор файла.** Авторский файл — `levels/<name>/level.yaml`. Выбор формата **явный** (расширение пути или явный флаг CLI); тихий автопоиск второго файла запрещён. При обращении по имени уровня без расширения приоритет у `level.yaml`. `check-source` всегда сверяет выбранный исходник с `.mtlvl` по `source_hash`.
3. **Канонизация.** Единый поток: `level.yaml` → restricted YAML-загрузчик → объектная модель → `canonical_json` (существующая канонизация) → JSON Schema 1.1 → `validate` / `bake-level` / `compile` / `preview` / `check-source`. Комментарии `#` разрешены и не попадают в объектную модель (`YAML 1.2.2 §3.2.3.3`), поэтому не влияют на `canonical_json`, `source_hash` и `.mtlvl`.
4. **Anchors/aliases с порогом ≥75 Б.** Разрешены anchors/aliases для повторяющихся поддеревьев канонического JSON размером **≥75 Б**; более мелкие повторы (физические материалы коллайдеров 51–57 Б, `transform` 26 Б, `collider` 15 Б, `flags: []`) оставляются повторенными. В текущих уровнях зазор 58–81 Б (`bando`) и 56–113 Б (`race_ring`) пуст, поэтому порог ≥75 Б даёт ровно 18 anchors / 85 aliases / −10 742 Б (−11,9 % к plain YAML) на `bando` и 8 anchors / 56 aliases / −7 179 Б (−18,7 %) на `race_ring`.
5. **Парсер и зависимость — вендоринг PyYAML 6.0.5 (MIT).** Вендорится чистый Python PyYAML 6.0.5 в `tools/_vendor/yaml/` (~218 647 Б исходников, ~0,21 МиБ из бюджета дистрибутива <100 МиБ; C-расширение `_yaml*.pyd/.so` не вендорится), лицензия MIT уже представлена в `LICENSES/MIT.txt`. Использование `SafeLoader` (или `CSafeLoader` при наличии в системном Python, если поведение обёртки подтверждено тестами) обязательно; `yaml.load(..., Loader=yaml.Loader/FullLoader/UnsafeLoader)` запрещён.
6. **Restricted-обёртка (~60 строк, отдельный модуль `tools/level_yaml.py`):**
   - ровно один документ (multi-doc → ошибка), только строковые ключи, отказ от произвольных тегов (`!!python/*` и др.);
   - только JSON-совместимые скаляры: `str`, `int`, `float` (конечные, без `.inf`/`.nan`), `bool`, `None`; явный резолвер вместо неоднозначных `yes/no/on/off`, дат/времени, октальных `010`, сексагезимальных `1:30` и `1e5 → str`;
   - отказ от дубликатов ключей (в любом объекте);
   - лимиты на развёрнутый граф (суммарный размер канонического JSON и глубину вложенности) против alias-бомб; лимит числа alias-событий сам по себе недостаточен;
   - ошибки с `line:col` и кодом ошибки формата по соглашению валидатора `tools/mtlvl_schema.py`.
7. **Точки интеграции (при будущей реализации):** один `load_level_document(path)` подключается в `tools/mtlvl_schema.py:133` (`load_json_file` — вызывается из `tools/mtlvl_build.py:2714` и `:2917`), `tools/mtbs_build.py:1025` (через `build._load_validate`) и `tools/mtool.py:948` (`load_subject`). `tools/mtool.py:953` (`sha256` в `mtool preview --report`) вычисляется от **`canonical_json`**, чтобы отчёт был инвариантен к формату входа; перегенерация golden превью при миграции контента не требуется.
8. **Миграция и откат.** Перевод `levels/*/level.json` в `level.yaml` — отдельная задача после реализации загрузчика, с обязательной парой `check-source` против существующих `.mtlvl`. Откат dual-format: удаление `tools/_vendor/yaml/` + `tools/level_yaml.py` и возврат точек входа на JSON; `.mtlvl`, golden и `source_hash` не затрагиваются.

## Последствия

- **Плюсы:** −47 % размера исходников и ~−40 % токенов уже на базовом YAML, −11,9 % / −18,7 % дополнительно при пороге ≥75 Б; комментарии для ИИ и ревьюера; сохранение всех контрактов и детерминизма; минимальная миграция (1 новый модуль + 3 точки входа).
- **Минусы:** +0,21 МиБ вендоренного кода и новая зависимость, требующая контроля лицензии/offline; парсинг в ~22–258 раз медленнее (`~35 мс` с `CSafeLoader` / `~320 мс` чистый PyYAML на `bando` против 1,24 мс `json.loads`), но валидация схемы остаётся доминантой полной компиляции (~0,93 с); новый класс ошибок YAML (indentation, скаляры, дубликаты, alias-бомбы), полностью перехватываемый restricted-обёрткой.
- **Проверки при приёмке будущей реализации:** round-trip `canonical_json` для `race_ring`, `bando`, `example_level`; `source_hash` совпадает с коммитнутыми `.mtlvl`; побайтовая идентичность `compile` из JSON и YAML (с ассетами и без); негативные тесты (теги, дубликаты, multi-doc, `yes/no`, даты, `010`, `1:30`, `.inf/.nan`, alias-бомба, табуляция, неверный indent) с `MT-E-FORMAT` и `line:col`; `check_mojibake`, `git diff --check`, `ctest -LE slow`, `check_deps/flags/symbols`; встроенный offline Python без pip.

## Связанные документы

- `docs/current_research/01_yaml_levels-hy4-yaml-research/report.md` (§2, §3, §4, §6, §10, §11)
- `docs/ORCHESTRATOR_LOG.md`: `L-001-hy4-yaml-research` … `L-005-hy4-yaml-research`, `L-200`
- `docs/adr/ADR-029-stage3-levels-schema-props-materials-bounds.md`; `research/CONSTRAINTS.md` C9; `include/mt_api/render_retro.h`
