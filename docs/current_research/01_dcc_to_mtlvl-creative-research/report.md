# 01-creative-research — Создание уровней «мышкой» в 3D/DCC-редакторах и конвертация в mtlvl

**Роль:** Deep Researcher
**Дата:** 2026-12-23
**Статус:** review
**Якоря:** `docs/PRODUCT_DECISIONS.md`, `research/CONSTRAINTS.md` §0–§2, `research/05_graphics_levels/report.md`,
`docs/current_research/01_levels_common/report.md`, `docs/current_research/01_yaml_levels-hy4-yaml-research/report.md`,
`tools/mtlvl_build.py` (TOOL_VERSION 1.5.0), `tools/mtlvl_schema.py`, `tools/mtool.py`, `tools/mtbake/`,
`levels/race_ring/level.yaml`, `levels/bando/level.yaml`, `include/mt_api/render_retro.h`.
**Рабочая папка:** `docs/current_research/01_dcc_to_mtlvl-creative-research/`

Краткий вывод: создание уровней «мышкой» технически возможно и не требует проприетарного движка;
оптимальный бесплатный стек — **Blender (GPL-3.0) как DCC-редактор + glTF 2.0/GLB как экспортный
формат + собственный MIT/stdlib-конвертер в `level.yaml`/`.mtmesh`/`.mttex` → `mtlvl_build compile`**.
Альтернатива под MIT — **Godot Editor (MIT)**; она даёт готовый level-редактор с визуальным
размещением, но слабее по моделированию/ретопологии. Конвертер не может быть «простым импортом
GLB»: требуется нормализация осей/масштаба, генерация коллайдеров, децимация до ≤150 000 tris
в кадре, упаковка текстур в 64–1024 px step 2 и привязка `MATL.diffuse_tex`/`detail_tex` через
`--asset-dir`; трудоёмкость конвертера оценена в 8–14 агент-дней (оценка, не факт).

---

## 1. Вопросы и рамка исследования

- **Тема:** визуальное («мышкой») создание геометрии уровней в бесплатных 3D/level-редакторах и
  последующая конвертация результата в `.mtlvl` проекта FuckPV.
- **Вопросы:** какие известные и бесплатные решения пригодны (предпочтительно MIT, допустимы и
  другие лицензии); какие форматы экспорта и какой конвейер перевода в `mtlvl` минимально
  достаточны; что в текущем пайплайне уже работает, а что требует доработки; риски и оценка
  трудозатрат.
- **Входит в рамки:** обзор редакторов и лицензий, форматы обмена, архитектура CLI-конвертера,
  ограничения бюджетов и детерминизма проекта, план проверки концепции (POC) без правок репозитория.
- **Не входит:** реализация конвертера/редактора, механика трасс и гонки, загрузка проприетарных
  карт игр (см. `02_level_reverse_engineering-creative-research/report.md`), реконструкция по фото
  (см. `03_photo_ai_reconstruction-creative-research/report.md`), изменения `include/mt_api/` и
  `.mtlvl` v1.
- **Метод:** проверка лицензий и активности через GitHub REST API (`https://api.github.com/repos/...`,
  2026-12-23) ипервичные LICENSE-файлы; чтение исходников инструментов проекта с указанием строк;
  отделение проверенных фактов от инженерных оценок (§11).

## 2. Выводы

| # | Вывод | Значение/факт | Источник |
|---|---|---|---|
| 1 | Лицензионно чистый базовый стек | Blender GPL-3.0 (внешний авторский инструмент) + glTF 2.0 (CC-BY-4.0 спецификация / Apache-2.0 tooling) + собственный конвертер на stdlib Python (MIT) | `blender/blender` `COPYING`; `KhronosGroup/glTF` `LICENSE.adoc`; `api.github.com` 2026-12-23 |
| 2 | Единственный крупный MIT-редактор уровня/движка | Godot Engine — MIT, 122 776 звёзд, push 2026-12-22; встроенный 3D-редактор сцен + экспорт glTF, `--headless` для CLI | `api.github.com/repos/godotengine/godot` 2026-12-23 |
| 3 | Специализированные card/level-редакторы | TrenchBroom GPL-3.0 (2 952★), Ultimate Doom Builder GPL-3.0 (566★) — сильны для BSP/Quake-карт, но не для произвольных 3D-локаций | `api.github.com` 2026-12-23 |
| 4 | Экспорт из Blender автоматизирован | Официальный `KhronosGroup/glTF-Blender-IO` (Apache-2.0, 1 724★, push 2026-12-19); CLI `blender -b scene.blend --python-expr "... bpy.ops.export_scene.gltf(...)"` | `api.github.com/repos/KhronosGroup/glTF-Blender-IO` 2026-12-23 |
| 5 | Компилятор уже связывает текстуры с материалами | `MATL.diffuse_tex`/`detail_tex` заполняются при `--asset-dir` и ссылках `tex://...` (`tools/mtlvl_build.py:1671-1689`); без `--asset-dir` = `0xFFFFFFFF` | `tools/mtlvl_build.py:1662-1701` |
| 6 | Ограничение текстур .mttex | только `fmt in (0,1,2,7)`, размеры 64–1024 степень двойки, 1≤mips≤11, xxHash64 целостности | `tools/mtlvl_build.py:1351-1379` |
| 7 | Ограничение budgets компилятора/валидатора | `BUDGET_TEXTURES=2048`, `BUDGET_TEXTURE_BYTES=64 МиБ`, `DRAW_CALL_LIMIT=250`, `TRI_FRAME_LIMIT=150000`, `PRODUCT_TRI_LIMIT=150000` | `tools/mtlvl_build.py:70-73`; `tools/mtlvl_schema.py:84-102` |
| 8 | SURF ещё не привязан к диапазону индексов | `SURF` (48 Б) пишет `off+28=0`, `off+32=0`, `off+40=0xFFFFFFFF` — индексный диапазон геометрии/LOD для surface не заполняется | `tools/mtlvl_build.py:1934-1975` |
| 9 | Публичный формат уровня | dual-format: `level.yaml` (авторский, anchors/комментарии) + `level.json` (сохранён), `.mtlvl` v1 и `source_hash` не меняются | `docs/current_research/01_yaml_levels-hy4-yaml-research/report.md`; `docs/STATUS.md` (2026-12-23) |
| 10 | mtool сегодня | `tools/mtool.py` 1.5-эпохи: `preview` (`map`/`top`/`ref`) + делегирование `validate/compile/info/check-source` в `mtlvl_build.py`; собственного «импорта сцены» нет | `tools/mtool.py:1907-1991` |

## 3. Альтернативы и сравнение

### 3.1 Кандидаты редакторов (лицензии и активность проверены 2026-12-23)

| Редактор | Лицензия (проверено) | Моделирование «мышкой» | Экспорт / headless | Стоимость | Риск для GPL-3.0 продукта | Вердикт |
|---|---|---|---|---|---|---|
| **Blender** | GPL-3.0 (`COPYING`: «Blender uses the GNU General Public License… not available under other licenses») | Полный DCC: mesh, скульпт, UV, ретопология, material nodes, light | glTF 2.0/GLB, OBJ, FBX, USD; `blender -b` + `bpy` | 0 | Низкий: только внешний инструмент; `bpy`-скрипты автора не встраиваются в бинарь, а если вендорить — GPL-совместимо | **Рекомендуется** как основной DCC |
| **Godot Editor** | MIT (`api.github.com`, 122 776★) | 3D-редактор сцен, примитивы, GridMap, инстансы, lightmap/GI | `.tscn`/`.glb` (glTF), `--headless` экспорт/скрипты | 0 | Минимальный (MIT) | **Рекомендуется** как MIT-альтернатива и быстрый блоковый level-редактор |
| TrenchBroom | GPL-3.0 (2 952★) | Блочное редактирование Quake `.map`, CSG, текстуры | `.map` → компилятор BSP | 0 | Низкий | Для Quake-подобных геометрий; не универсальный DCC |
| Ultimate Doom Builder | GPL-3.0 (566★) | 2.5D sectors Doom/Hexen | `.wad` | 0 | Низкий | Узкоспециализированный |
| Blockbench | GPL-3.0 (6 400★) | Low-poly/model-редактор, voxel | glTF/OBJ/Bedrock | 0 | Низкий | Хорош для пропов/ворот, не для ландшафта |
| FreeCAD | LGPL-2.1 (36 853★) | Параметрическое CAD, точные	size | STEP/OBJ/glTF | 0 | Низкий | Технические конструкции, избыточен для уровней |
| O3DE | Apache-2.0 / MIT на выбор (`LICENSE.txt`) | Полный редактор мира, компоненты, Prefab, terrain | glTF/FBX, CLI | 0 | Низкий | Тяжёлый (~десятки ГБ), не оправдан для MVP |
| Tiled | GPL (ядро), смешанные лицензии плагинов (`COPYING`) | 2D/изометрические карты, тайлсеты | TMX/JSON (2D) | 0 | Низкий | Только 2D-планирование, не 3D-геометрия |
| Three.js Editor | MIT (122 213★ у `three.js`) | Web-редактор сцен, примитивы, glTF | glTF/GLB/JSON | 0 | Низкий | Легковесный прототипинг; нет полноценного modeling/UV |
| PlayCanvas Engine | MIT (17 562★) | Web-редактор сцен (Editor — отдельный сервис) | glTF/GLB | 0 (engine); Editor freemium | Низкий | Зависимость от веб-сервиса |
| MagicaVoxel | freeware, проприетарный | Voxel-скульпт | OBJ/glTF | 0 | Средний: проприетарный бинарь, исходников нет | Только как внешний генератор пропов по желанию |
| SketchUp Free / Unity / Unreal | проприетарные | Полный level design | glTF/FBX/USD | 0 (free tier) / лицензия | Высокий: EULA/зависимость от экосистемы | Не рекомендованы |

**Вывод по лицензиям:** продукт FuckPV — GPL-3.0-or-later (`docs/PRODUCT_DECISIONS.md` B4).
Использование Blender/TrenchBroom/Godot как *внешних авторских программ* не накладывает
копилефт на выходные данные уровня или на код движка; копилефт возникает только при
встраивании/линковании их кода. Конвертер лучше писать на stdlib Python под MIT (как
`tools/mtlvl_build.py`), без привязки к `bpy` в рантайме продукта.

### 3.2 Формат обмена: glTF 2.0/GLB vs альтернативы

| Формат | Носитель геометрии | Материалы/текстуры | Узлы/трансформы | Итог |
|---|---|---|---|---|
| **glTF 2.0 / GLB** (рекомендуется) | индексированные triangle-меши, POSITION/NORMAL/TEXCOORD_0, accessor-типы | PBR metallic-roughness, встроенные PNG/JPEG (GLB) | node-иерархия, TRS/матрица, extras | **Принять**: один файл, открытая спецификация, экспорт из Blender/Godot/Blockbench |
| OBJ + MTL | triangles/quads, uv, нормали | MTL (простые) | нет иерархии, группировка `o`/`g` | Запасной простой путь (без материалов PBR) |
| `.map` (Quake/BSP) | brushes → BSP | текстурные имена | entities | Только для BSP-ориентированной геометрии |
| `.tscn` (Godot) | scenes/nodes | Godot-ресурсы | полная сцена | Требует парсера Godot; лучше экспортировать в glTF |
| FBX / USD | полные сцены | PBR | иерархия | Проприетарный/тяжёлый парсер, не нужен для MVP |

## 4. Анализ/архитектура/механизмы

### 4.1 Текущий пайплайн проекта (проверено по коду)

```
DCC (Blender / Godot)  --[glTF 2.0 / GLB]-->  конвертер (новый, CLI, stdlib Python)
   --> .mtmesh (LOD0 + LOD-таблица), .mttex (fmt 0/1/2/7, 64..1024 px)
   --> levels/<id>/level.yaml (+ level.json, dual-format по решению PO 2026-12-23)
   --> python tools/mtlvl_build.py validate|compile <level.json|level.yaml> --asset-dir <dir>
   --> <id>.mtlvl v1 (секции INFO STRT MATL MESI MESD TEXI TEXD LMPI LMPD SURF BSPL LEAF PVSD GRID PROP OCTR GATE CKPT TRIG ...)
   --> python tools/mtool.py preview ... [--renderer map|top|ref]  /  mt_ref_render  /  mtbake
```

- Компилятор `tools/mtlvl_build.py` 1.5.0: 21 имя секций в списке `SECTION_ORDER`
  (`tools/mtlvl_build.py:78-79`), `MATL` 64 Б (`1662-1701`), `SURF` 48 Б (`1934-1975`),
  `MESD` (`1703-1759`), `TEXI`/`TEXD` (`1770-1797`).
- Валидатор `tools/mtlvl_schema.py`: JSON Schema Draft 2020-12 + проверки V-01…V-41, G1–G9,
  бюджеты `DRAW_CALL_LIMIT=250`, `TRI_FRAME_LIMIT=150000`, `PRODUCT_TRI_LIMIT=150000`,
  `TEXTURE_BYTES_LIMIT=64*1024*1024` (`84-102`), `V-08` обнаруживает незамкнутость/вырожденные
  треугольники/пересечения при `--asset-dir` (`678-679`, `924-943`).
- Референсный CPU-рендер `src/render/ref/rr_ref.c` и `mtool preview --renderer ref` дают
  детерминированный SPIKE-контроль без GPU; `mtbake` (`tools/mtbake/`) считает лайтмапы в `.mtbs`.

### 4.2 Что именно должен делать конвертер (разбор по этапам)

1. **Загрузка GLB/glTF:** JSON-чанк + BIN-буфер, `accessors` → `float32` позиции/нормали/UV,
   `uint16` индексы; разворачивание `node.matrix`/TRS; обход сцены с отсечением служебных
   объектов (камеры, свет, helper-ы), проверка конечности координат (V-34: NaN/Inf).
2. **Нормализация координат и единиц:** glTF — right-handed **Y-up, +Z forward**; контракт
   проекта — **Y-up, −Z forward**, СИ (м) (`research/CONSTRAINTS.md` §3). При экспорте из Blender
   (Z-up, −Y forward) пальцевый порядок осей задаётся экспортёром glTF; конвертер обязан
   явно привести к Y-up/−Z forward и проверить знак детерминанта матрицы (не допускать
   отражения windings без переворота обхода треугольников). Масштаб: 1 glTF unit = 1 м, но
   DCC часто экспортирует в см/дюймах — обязателен явный `--unit-scale` и проверка
   `world.bounds` уровня (`levels/race_ring/level.yaml:22-26` — 192×192×54 м).
3. **Разделение семантики по именам/extras:** `static_geometry` (статика уровня), `props`
   (переиспользуемые объекты из каталога `prefab://`), `collision` (OBB/trimesh),
   `spawn_points`, `world.sky/fog/ambient`, `lightmap`. Правила именования задаются контрактом
   конвертера (например, `col_*`, `prop_*`, `sg_*`), повторяя соглашения текущих уровней.
4. **Геометрия и бюджеты:** децимация/ре-топология (≤150 000 tris в кадре, ≤400 000 в уровне),
   проверка замкнутости/вырожденности (V-05…V-08), генерация LOD0/LOD1 (в `.mtmesh` уже есть
   LOD-таблица с `first_index/index_count/target_ratio_q16`, `tools/mtlvl_build.py:1276-1342`).
5. **Текстуры:** приведение к `.mttex` (fmt 0=RGBA8, 1=RGB565, 2=DXT1, 7=R8; 64–1024 px,
   степень двойки, 1–11 mip, xxHash64 в хвосте файла — `1351-1379`), перепаковка Atlas UV,
   отказ от DXT5/ETC1/ASTC на этом этапе (форматы не поддерживаются загрузчиком `.mttex`,
   см. `docs/current_research/01_levels_common/report.md` §2 п.11). PBR metallic-roughness
   из glTF сводится к вариантам материала `render_retro` (retro 2000–2005, `MAT_CLASS`/`MAT_FLAGS`).
6. **Сборка уровня:** запись `level.yaml` + `level.json` (dual-format, канонический JSON и
   `source_hash` по `tools/mtlvl_hash.py`), запуск `mtlvl_build compile --asset-dir`, проверка
   `mtool preview`/`rr_ref`, запекание лайтмап через `mtbake` и `--lightmap-dir`.

### 4.3 Известные пробелы текущего пайплайна, влияющие на конвертацию

| Пробел | Факт (строка) | Влияние на «мышкой» | Действие |
|---|---|---|---|
| `SURF` без индексного диапазона | `tools/mtlvl_build.py:1970-1973` (`0`, `0`, `0xFFFFFFFF`) | Нет точного LOD/индексного ranges на surface; каждый `static_geo` рендерится отдельно | Доработка компилятора/рантайма в отдельной задаче |
| Лимит `.mttex` 1024 px | `tools/mtlvl_build.py:1365` | Большие текстуры из DCC нужно ресайзить/нарезать | Встроить в конвертер атласизацию |
| Нет импортёра glTF/OBJ | `tools/mtool.py:1907-1991` (только preview + делегирование) | Конвертер писать с нуля | Отдельная задача Dev-H (CLI, stdlib) |
| Ручная генерация коллайдеров | `tools/mtlvl_schema.py` V-05..V-10, V-37..V-39 | Геометрия «мышкой» не даёт физической коллизии автоматически | Правила `col_*` + OBB/trimesh-экспорт из DCC |
| Нет lightmap-dir продуктивного пути | `docs/current_research/01_levels_common/report.md` §2 п.10; `tools/mtlvl_build.py:1961-1964` | Импортированная сцена останется с синтетическими лайтмапами | `--lightmap-dir` + `mtbake` (отдельная задача) |

## 5. Математика и алгоритмы

- **Преобразование осей:** пусть `M_DCC` — матрица приведения исходной системы в Y-up/−Z forward.
  Для точки `p' = s·(M_DCC·p + t)`, где `s` — масштаб «единица DCC → метр». Если
  `det(M_DCC) < 0`, порядок вершин каждого треугольника меняется `(i0, i1, i2) → (i0, i2, i1)`,
  иначе нормали инвертируются и проверка V-07 (winding) провалится.
- **Выбор масштаба по эталону:** если в сцене есть известный объект размером `L_ref` м
  (например, ворота 3 м), `s = L_ref / L_measured`; иначе `s = 1.0` при экспорте из Blender
  в метрической системе (`scene.unit_settings.scale_length = 1.0`).
- **Детерминизм конвертации:** запрещены `time()`, `rand()`, `getenv()`, порядок обхода
  узлов/accessor-ов строго по индексам в GLB, вещественные операции — `float32` с
  округлением до 6 знаков (`_r6` в `tools/mtool.py:194`), поименованные файлы/хэши без
  времени модификации. Иначе `source_hash` и `.mtlvl` не будут воспроизводимы.
- **Оценка сложности парсера GLB:** O(N_accessors + N_triangles + N_texels); узкое место —
  репакинг текстур и децимация (O(N_tri log N_tri)).

## 6. Данные и форматы

| Уровень | Формат | Ключевые ограничения |
|---|---|---|
| Авторский DCC | `.blend` / `.tscn` | Внешний инструмент; в репозиторий коммитить только текстовые производные (`level.yaml`, генераторы) |
| Обмен | glTF 2.0 / GLB | `POSITION` float32×3, `NORMAL` float32×3, `TEXCOORD_0` float32×2, индексы u16/u32; Y-up, +Z forward, 1 unit = 1 m |
| Проект level | `level.yaml` + `level.json` (dual-format) | schema 1.1; `static_geometry`, `props`, `collision`, `spawn_points`, `world.bounds/sky/fog/ambient/lightmap`, `meta` |
| Ассеты | `.mtmesh` (LOD0…), `.mttex` | `.mttex`: 8Б magic + header 40Б + mip-данные + xxHash64; fmt 0/1/2/7; 64..1024 px power-of-two |
| Компилят | `.mtlvl` v1 | секции INFO/STRT/MATL/MESI/MESD/TEXI/TEXD/LMPI/LMPD/SURF/BSPL/LEAF/PVSD/GRID/PROP/OCTR/GATE/CKPT/TRIG; 3 хеша + `source_hash` |
| Свет | `.mtbs` / LMPI/LMPD | RGB565 + overbright, ≤8 страниц, `mtbake` |

## 7. Производительность

Проверенные бюджеты проекта (`research/CONSTRAINTS.md` §2, `tools/mtlvl_schema.py:84-102`,
`tools/mtlvl_build.py:70-73`, `docs/PRODUCT_DECISIONS.md`): ≤250 draw calls в кадре,
≤150 000 triangles в кадре / ≤400 000 в уровне, ≤64 МиБ текстур, ≤24 МиБ геометрии,
≤8 МиБ буферов, ≤2048 ссылок на текстуры, ≤8 страниц lightmap, 60+ FPS на GPU класса
GT 8600, профили High 8k/8k / Medium 4k/4k / Low 2k/2k, дистрибутив <100 МиБ.
Для «мышкой»-редактора это означает: экспортёру нужен жёсткий лимит на число уникальных
материалов и мешей (иначе STATIC-пропы дадут >250 draw calls — см. `01_levels_common` §2 п.8),
а конвертер обязан считать и отчитывать budgets до компиляции.

## 8. Детерминизм и надёжность

- `source_hash` = `xxh64(canonical_json(source))` (`tools/mtlvl_schema.py:1850`), поэтому
  конвертер должен порождать канонический, отсортированный по ID JSON/YAML без временных
  полей и нестабильных ordered-словарей.
- `.mtlvl` компилируется байт-в-байт при одинаковом sourcedir (V-31/V-32 в
  `tools/mtlvl_schema.py:36-43`); бинарные ассеты `.mtmesh`/`.mttex` должны иметь
  детерминированный порядок записей и хеши (xxHash64 для `.mttex`, `tools/mtlvl_build.py:1376-1378`).
- Ошибки конвертации — явные exit-коды и отчёт (по образцу `mtlvl_build validate --json`),
  без «тихой» подмены форматов/материалов и без молчаливого обрезания геометрии.

## 9. Риски

| Риск | Вероятность | Влияние | Смягчение |
|---|---|---|---|
| Ручная доводка коллайдеров после импорта | Высокая | Среднее | Экспорт `col_*` из DCC + автоматическая генерация OBB по AABB меша с последующей ручной проверкой V-09/V-10 |
|Превышение budgets (tris/draw calls/VRAM) при свободном моделировании | Высокая | Высокое | Валидатор+конвертер считают бюджеты до компиляции; децимация и атласизация по умолчанию |
| Расхождение осей/масштаба (Z-up → Y-up, см → м) | Средняя | Высокое | Единый `--unit-scale`, явный `det(M)` и контрольный куб 1×1×1 м в POC |
| Лицензионная путаница (GPL Blender vs GPL-3.0 продукта) | Низкая | Низкая | Blender — внешний инструмент; конвертер — MIT stdlib Python; LICENCES-проверка при релизе |
| Несовместимость WebGL1 (DXT1/S3TC нет в WebGL1) | Средняя | Среднее | Конвертер сразу выпускает RGB565/RGBA8-вариант для web-профиля; DXT1 — десктопный optional |
| Ограничение `.mttex` 1024 px | Высокая | Среднее | Автоматическая нарезка/даунскейл больших текстур + тайлинг в `material.uv_scale` |

## 10. Рекомендации и план проверки/внедрения

> Рекомендации — вход для решения оркестратора/product-owner, а не само решение.

1. **Принять Blender + glTF 2.0/GLB** как основной путь «мышкой» (GPL-3.0 внешний инструмент,
   нулевая стоимость, полный DCC, официальный Apache-2.0 экспортёр). **Godot (MIT)** —
   альтернатива, если принципиален чистый MIT-стек или нужен быстрый level-редактор с
   размещением объектов; его тоже экспортировать в glTF.
2. **Не встраивать `bpy` в продукт.** Конвертер — отдельный CLI на stdlib Python (MIT),
   читающий GLB и пишущий `.mtmesh`/`.mttex`/`level.yaml`+`level.json`; запуск Blender
   (`blender -b --python export_gltf.py`) — опциональный первый шаг для `.blend`-сцен.
3. **Зафиксировать контракт семантики DCC→level** (имена узлов/материалов, `extras`,
   `--unit-scale`, правила коллайдеров) до написания конвертера; это исключит ручную правку
   `level.yaml` после каждого экспорта.
4. **POC без правок репозитория (оценка 2–3 агент-дня):** во временном каталоге создать в
   Blender сцену «пол 20×20 м + стена 10×3×0,5 м + куб 1×1×1 м + 1 текстура 512×512»;
   экспортировать в GLB; минимальным скриптом разобрать GLB → `.mtmesh` + `.mttex`
   (fmt 0/1) → `level.yaml`/`level.json` → `mtlvl_build.py compile --asset-dir` →
   `mtool.py preview --renderer ref`. Критерии: 0 ошибок валидатора, AABB куба 1×1×1 м,
   `MATL.diffuse_tex != 0xFFFFFFFF`, байт-в-байт повторной компиляции.
5. **Оценка полной реализации конвертера:** 8–14 агент-дней (оценка: парсер GLB 2–3,
   ассеты/текстуры 2–3, семантика/коллайдеры 2–3, децимация/LOD 1–2, тесты/документация 2–3)
   при условии, что доработки `SURF` и `--lightmap-dir` ведутся отдельными задачами.

## 11. Источники

**Проверенное:**
- `https://api.github.com/repos/{blender/blender,godotengine/godot,TrenchBroom/TrenchBroom,UltimateDoomBuilder/UltimateDoomBuilder,JannisX11/blockbench,FreeCAD/FreeCAD,o3de/o3de,mapeditor/tiled,mrdoob/three.js,playcanvas/engine,KhronosGroup/glTF-Blender-IO,KhronosGroup/glTF}` (2026-12-23) — лицензии, звёзды, даты push, archived.
- `https://raw.githubusercontent.com/blender/blender/main/COPYING` (2026-12-23) — GPL, «not available under other licenses».
- `https://raw.githubusercontent.com/o3de/o3de/development/LICENSE.txt` (2026-12-23) — Apache-2.0 или MIT на выбор.
- `https://raw.githubusercontent.com/mapeditor/tiled/master/COPYING` (2026-12-23) — GPL и смешанные лицензии плагинов.
- `https://raw.githubusercontent.com/KhronosGroup/glTF/main/LICENSE.adoc` (2026-12-23) — CC-BY-4.0 для спецификации, Apache-2.0 для tooling.
- `tools/mtlvl_build.py:59-86,1276-1342,1351-1379,1662-1701,1703-1797,1934-1975`; `tools/mtlvl_schema.py:66-102,678-679,924-943,1850`; `tools/mtool.py:1907-1991`; `levels/race_ring/level.yaml:1-70`; `research/CONSTRAINTS.md:7-49`; `docs/PRODUCT_DECISIONS.md`; `docs/current_research/01_levels_common/report.md` §2–§4; `docs/current_research/01_yaml_levels-hy4-yaml-research/report.md`.

**Не проверено (оценка/предположение):**
- Трудоёмкость 8–14 агент-дней и POC 2–3 агент-дня — инженерная оценка по объёму кода, не замер.
- Реальное время/workflow `blender -b` + `bpy` на целевой машине не запускалось; проверка — в POC.
- Поведение `SURF` при появлении LOD-цепочек в рантайме не проверено замером (пробел зафиксирован по коду компилятора).

## Приложения

- Таблица лицензий и метрик кандидатов — в разделе 3.1; дополнительная выжимка по Q1/Q2/Q3/Q4-инструментам доступна в `sources.md` (при наличии).
