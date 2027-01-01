# Handoff: level asset pipeline (Blender -> OBJ/PNG -> mtlvl)

**Задача:** T-002-nemotron-new-levels. **Обновлено:** 2027-01-01.
**Контракты:** [ADR-001](../adr/ADR-001-nemotron-new-levels-asset-import.md) (импорт, оси,
политика исходников), [ADR-002](../adr/ADR-002-nemotron-new-levels-glow-sunset-bounds.md)
(emissive/glow/halo, бюджеты, границы). **Формат импортёра:**
[`asset_import.md`](asset_import.md) (T-001). **Навык для агентов:**
`.opencode/skills/blender-level-assets/SKILL.md`.

Документ описывает воспроизводимый путь создания ассетов для `levels/bando_v2/` (и последующих
уровней): headless Blender-мост готовит нейтральные OBJ/PNG/manifest, `mtool` превращает их в
движковые `.mtmesh`/`.mttex`, автор вручную связывает ссылки в `level.json`/`level.yaml`, далее
существующие validate/bake/compile и desktop/web-сборки. **Blender — инструмент автора, а не
зависимость CI:** из закоммиченных OBJ/PNG уровень пересобирается без Blender.

---

## 1. Схема пайплайна

```
CC0/CC-BY источник или собственная параметрическая модель
        │  (скачивание в рабочий каталог; проверка лицензии и масштаба)
        ▼
Blender 5.3 GUI/MCP (опц., разведка/моделирование)  ──►  build_*.py (текстовый генератор)
        │                                                     │
        │              blender --background --python build_*.py
        ▼                                                     ▼
   model.glb/.fbx/.obj/.blend  ──►  export_scene.py  ──►  src/**/*.obj (+.mtl)
                                                          src/**/*.png
                                                          src/**/manifest.json
        │
        ▼  python tools/mtool.py import-mesh ... --axes canonical
   assets/levels/<level>/**/*.mtmesh (+ *.import.json, опц. fragment.json)
        │  python tools/mtool.py pack-texture ...
        ▼
   assets/levels/<level>/**/*.mttex
        │  автор вручную: mesh://, tex://, материалы, emissive, коллайдеры
        ▼
   levels/<level>/level.json (+ level.yaml, i18n, golden, README)
        │  mtool validate → bake-level (или compile --synthetic-lightmaps) → info
        ▼
   <level>.mtlvl  ──►  desktop ctest / mt_app / mt_ref_render
                  └─►  scripts/package_web_bundle.py (profiles safe/compact/etc1)
                       → scripts/check_web_bundle.py → browser e2e
```

Автоматически переписывать `level.json` ни одна команда не имеет права: `--emit-fragment`
печатает только JSON-фрагмент для ручной вставки.

---

## 2. Инструменты и пути

- Blender **5.3.0**: `C:\Program Files\Blender Foundation\Blender 5.3\blender.exe`
  (headless Python 3.13; `bpy.ops.wm.obj_export` и glTF-аддон доступны). На Linux — любой
  Blender 4.2+/5.x с тем же Python-API; скрипты не используют Windows-специфичных путей.
- Python 3.12+ для `tools/mtool.py` (stdlib-only; PyYAML нужен только для YAML-источника).
- Все команды ниже выполняются из корня репозитория (в этой ветке — из worktree задачи).
- Временные прогоны — только в `%TEMP%` (например `%TEMP%\fpv_t002_*`); в репозиторий
  попадают только осмысленные исходники уровня и скрипты.

---

## 3. Шаг 0 — выбор источника и лицензия

1. Брать модели и текстуры только из проверенного каталога
   [`asset_catalog.md`](../current_research/16_levels_stage5-nemotron-new-levels/asset_catalog.md)
   (Kenney, Grab3D, Poly Haven, ambientCG, OGA и собственные генераторы). Перед скачиванием
   каждого пака Quaternius открыть его страницу и убедиться, что там именно **CC0-1.0**:
   новые релизы могут выходить под QAL (Quaternius Asset License), запрещающей
   перераспространение; паки без подтверждения CC0 **не используются**.
2. **Запрещены** извлечённые ассеты проприетарных FPV-симуляторов (Liftoff, Velocidrone,
   Uncrashed, TRYP и любых других) — правовой анализ в RESEARCH-011 §3.2/ADR-001 D5.
   Открытые карты (например Bubanj Bando) — только референс планировки, ассеты оттуда не
   копируются без проверки лицензии.
3. Разрешённые лицензии: **CC0-1.0, MIT, Apache-2.0, CC-BY-4.0** и совместимые permissive.
   CC-BY требует обязательной строки в `ATTRIBUTION.md` (название, автор, URL, лицензия,
   изменения); для CC0 запись в SBOM/манифесте всё равно обязательна (провенанс).
4. Каждый внешний ассет получает запись в `asset_manifest.json` (SBOM) по шаблону каталога
   (id, title, author, license, source_page, source_files_api, retrieved, raw_polycount,
   imported_polycount, formats_taken, modifications, used_by, sha256 исходника).

---

## 4. Шаг 1 — подготовка сцены в Blender

### 4.1. Контракт осей, единиц и обмотки (жёсткий)

- Единицы: 1 единица Blender = 1 метр. Скрипт экспорта принудительно ставит
  `scene.unit_settings.system='METRIC'`, `scale_length=1.0`; множитель `--scale` — единственный
  способ изменить масштаб.
- Оси: Blender **Z-up, −Y forward** → mtlvl **Y-up, −Z forward**. Мост применяет ту же
  фиксированную собственную матрицу, что и `mtool import-mesh --axes blender` (T-001):

  ```
  [x_c]   [-1  0  0] [x_b]      x_c = -x_b
  [y_c] = [ 0  0  1] [y_b]  =>  y_c =  z_b
  [z_c]   [ 0  1  0] [z_b]      z_c =  y_b
  ```

  Это поворот `M = R_y(180°) · R_x(-90°)` вокруг оси `(0,1,1)` на 180°, `det = +1`;
  обмотка треугольников и направления нормалей **не меняются**. Наивная перестановка
  `(x, z, y)` имеет `det = -1` (отражение) и **запрещена**.
- Экспортёр пишет OBJ **уже в канонических осях**, поэтому импортёр вызывается с
  `--axes canonical` (значение по умолчанию). Повторно применять `--axes blender` к OBJ моста
  нельзя — получится двойное преобразование.
- Проверка ориентации после экспорта: у верхних граней `vn ≈ +Y`, у передних (смотревших
  в −Y Blender) — `vn ≈ −Z`; AABB контейнера имеет высоту по Y и глубину по Z.

### 4.2. Именование и материал

- Имена объектов/групп/материалов — стабильные ASCII-токены (`container_20ft`,
  `lamp_bulb`, `halo_cross_warm`, `neon_node9`); из них получаются OBJ `g`/`usemtl` и id частей.
- Один материал = одна диффузная PNG (или осознанный flat tint). Имя материала и его
  пользовательские свойства — источник подсказок для `level.json`:
  - `mt_emissive` (float 0..8) — интенсивность свечения;
  - `mt_variant` (`prop`/`emissive`/`glow`/`masked`) — подсказка варианта материала;
  - `mt_tint` (`[r,g,b,a]`) — tint, если Base Color привязан к текстуре;
  - `mt_collider` (`box`/`convex`) на объекте или префикс `col_`/`collider_` — подсказка
    коллайдера (AABB в манифесте);
  - `mt_group` — переопределить OBJ-группу; `mt_skip=1` — исключить объект.
- Именовые эвристики (только fallback): `halo`/`glow_card` → `glow`;
  `emissive/glow/neon/lamp/bulb/beacon/light` → emissive (по умолчанию 2.0); альфа < 1 →
  `masked`. Автор обязан подтвердить/поправить вариант в `level.json`.
- UV0 сохраняется; если UV нет — детерминированный планарный/box-фолбэк (0.25 тайла/м).
  Модификаторы и трансформы применяются через evaluated mesh.

### 4.3. Бюджеты (ADR-001 D6, ADR-002 D3, дизайн bando_v2 §7–8)

- Уровень: **≤ ~150 000 треугольников**, **≤ 250 draw calls** (ориентир; см.
  `RR_FRAME_MAX_ITEMS=1024`), текстуры POT **64..1024** (диффузные обычно 256/512).
- Один `.mtmesh` — не более 60 000 вершин; импортёр сам режет на чанки по 20 000 треугольников.
- Повторяющиеся объекты (контейнеры, забор, лампы, гало) объединяются в зоновые меши/атласы;
  все гало — 3–5 мешей по цветам и один общий glow-атлас (ADR-002 D1).
- Коллайдеры — простые box/convex; тонкие тросы, лампочки и halo-карточки коллайдеров не имеют.

---

## 5. Шаг 2 — headless-экспорт OBJ + PNG + manifest

Справка по флагам: `blender --background --python tools/blender/export_scene.py -- --help`.

### 5.1. Существующая модель (glTF/FBX/OBJ/Blend)

```powershell
$blender = "C:\Program Files\Blender Foundation\Blender 5.3\blender.exe"
& $blender --background --factory-startup `
  --python tools/blender/export_scene.py -- `
  --input  "$env:TEMP\dl\construction-crane.glb" `
  --out    "levels/bando_v2/src/crane" `
  --name   crane_tower `
  --target-tris 12000 `
  --author "Grab3D / ..." --source-url "https://..." --license "CC0-1.0"
```

- Входы: `.blend` открывается как сцена; `.glb/.gltf` (аддон `io_scene_gltf2` включается
  автоматически), `.fbx` (стандартный importer), `.obj` (`wm.obj_import`).
- Децимация: `--decimate-ratio R` или `--target-tris N` (глобальный ориентир; COLLAPSE
  с триангуляцией, фиксированный порядок объектов, без симметрии). Мелкие карточки
  децимируются слабо/никак — это нормально.
- `--no-split-materials` — один OBJ на группу с переходами `usemtl` (по умолчанию каждая пара
  `(group, материал)` — отдельный OBJ).
- `--obj-axes canonical|blender` — конвенция осей входного `.obj`: по умолчанию `canonical`
  (Wavefront Y-up/−Z, дефолт импортёра); `blender` — сырой OBJ, экспортированный из Blender
  в Z-up/−Y. Для glTF/FBX флаг не нужен (оси описаны в самом формате). Проверено: OBJ в осях
  Blender без флага получает повёрнутый AABB, с `--obj-axes blender` — корректный канонический.
- `--collider-hints hints|all|none` (по умолчанию `hints`); `--vertex-format prop|world` —
  только подсказка в манифесте; `--max-verts` (по умолчанию 60000); `--atlas-none` — явный
  режим «только диффузные текстуры» (атласы мост не строит).
- Текстуры: встроенные в `.blend`/`.glb` извлекаются байт-в-байт, если это PNG; внешние PNG
  копируются без перекодирования; прочие форматы и сгенерированные изображения кодируются
  детерминированным PNG-писателем скрипта (RGBA8, filter 0, zlib level 9). Имена —
  `<name>__tex_NN.png`.
- В `manifest.json` (schema `1.0`) лежат: `source` (имя файла и SHA-256 исходника),
  `blender_version`, `units`, `axis_conversion` (матрица и правило), `decimation`, `parts[]`
  (OBJ, группа, материал, числа вершин/треугольников, AABB в каноне, `mesh_ref`, SHA-256),
  `materials[]` (id, diffuse PNG, tint, alpha, `emissive`, `variant_hint`, hint),
  `textures[]`, `collider_hints[]`, `attribution`, `import_hint`.
- Скрипт печатает одну JSON-строку отчёта и возвращает ненулевой код с `code`
  `MT-BLENDER-E01..E99` при ошибке. Пишет только в `--out`; защищённые каталоги
  (`tools/`, `research/`, `include/mt_api/`, корень репо) отклоняются (`MT-BLENDER-E08`).

### 5.2. Собственная параметрическая модель

Генераторы живут в `levels/bando_v2/src/**/build_*.py` (по образцу
[`tools/blender/build_sample.py`](../../tools/blender/build_sample.py)) и вызываются так же:

```powershell
& $blender --background --factory-startup `
  --python tools/blender/build_sample.py -- --out "$env:TEMP\fpv_t002_sample" --name sample
& $blender --background --factory-startup `
  --python tools/blender/export_scene.py -- `
  --input "$env:TEMP\fpv_t002_sample\sample.blend" `
  --out   "$env:TEMP\fpv_t002_sample\export" --name sample
```

`build_sample.py` — маленький сквозной пример: ящик-контейнер, сфера-лампочка, две
скрещённые halo-плоскости и quad неоновой вывески с процедурными PNG (гофра, радиальное
свечение, пиксельная надпись). Флаг `--no-pack` оставляет PNG внешними.

---

## 6. Шаг 3 — импорт в `.mtmesh` / `.mttex` (T-001)

Точная семантика и коды ошибок — в [`asset_import.md`](asset_import.md). Сводка для пайплайна:

```powershell
# Каждый OBJ-частник моста импортируется с каноническими осями.
python tools/mtool.py import-mesh levels/bando_v2/src/zone01/container__corr.obj `
  --asset-dir levels/bando_v2/assets `
  --name levels/bando_v2/props/container_20ft `
  --axes canonical --vertex-format prop `
  --emit-fragment levels/bando_v2/gen/container_20ft.fragment.json

# Текстура -> POT .mttex (resize/мипы детерминированы импортёром).
python tools/mtool.py pack-texture levels/bando_v2/src/zone01/container.png `
  --out levels/bando_v2/assets/levels/bando_v2/props/container_20ft.mttex
```

- `--name` — asset-относительный POSIX-путь без расширения; выход:
  `<asset-dir>/<name>__<part>.mtmesh` (при чанках `__c0`, `__c1`, …). Ссылка в уровне —
  `mesh://<name>__<part>.mtmesh`.
- Один `.mtmesh` = одна пара `(group, usemtl)`; импортёр сам делает фан-триангуляцию,
  плоские/сглаженные нормали при отсутствии `vn`, UV `(0,0)` при отсутствии `vt`, чанк
  20 000 треугольников = 60 000 вершин.
- `pack-texture` понимает 8-bit RGB/RGBA/gray/palette PNG (все 5 фильтров, без interlace и
  16-bit); приводит к POT 64..1024, строит мипы. Для альфы использовать `--format rgba8`
  (текущий DXT1-кодек без 1-bit alpha).
- `--emit-fragment` даёт готовые JSON-блоки `props`/`static_geometry` + `materials` с
  `mesh://`, `mat://` и (при `--bind-texture MAT=tex://...`) `tex://` — вставка в level
  выполняется автором вручную.

---

## 7. Шаг 4 — сборка level-источника

1. Скопировать/адаптировать фрагменты в `levels/bando_v2/level.json` (и при желании в
   `level.yaml`; `mtool emit-yaml` умеет генерировать YAML из JSON).
2. Материалы: `variant` (`prop`, `vertexlit`, `emissive`, `lightmap`, `masked`; `glow`
   появляется с T-004), числовой `emissive` 0..8, `tint`, `diffuse: tex://...`. Для halo —
   кросс-плоскости с радиальной RGBA-текстурой; до готовности additive-режима (T-004)
   использовать alpha-test/alpha-blend карточки, без правки blend вручную (ADR-002 D1).
3. Коллайдеры: перенести `collider_hints[]` манифеста в `colliders[]` уровня (box:
   `transform.position` = центр, `half_extents` из манифеста; convex — по схеме). Тонкие
   декоративные элементы коллайдеров не получают.
4. Следовать координатам и зонам
   [`bando_v2_design.md`](../current_research/16_levels_stage5-nemotron-new-levels/bando_v2_design.md):
   `meta.id="bando_v2"`, `difficulty=4`, bounds/туман/свет по §2, спавны §5, список светящихся
   объектов L01–L15 §8, ракурсы приёмки §9.
5. Не менять `levels/bando/` и `levels/race_ring/` — их golden и хеши не должны измениться.

---

## 8. Шаг 5 — валидация, бейк, компиляция

```powershell
# Быстрая проверка без лайтмапов:
python tools/mtool.py validate levels/bando_v2/level.json `
  --asset-dir levels/bando_v2/assets --json

# Полный путь: validate -> bake-lightmaps (mtbake) -> compile -> checks:
python tools/mtool.py bake-level --level levels/bando_v2/level.json `
  --asset-dir levels/bando_v2/assets --out levels/bando_v2 `
  --quality normal --bounce 1 --force

# Либо компиляция с синтетическими лайтмапами (для мини-проверок/CI без mtbake):
python tools/mtool.py compile levels/bando_v2/level.json `
  -o levels/bando_v2/bando_v2.mtlvl `
  --asset-dir levels/bando_v2/assets --synthetic-lightmaps --force

python tools/mtool.py info levels/bando_v2/bando_v2.mtlvl --json
```

Критерий: validate без ошибок (`severity:"error"`), compile/info с `checks.* = true`;
предупреждения (advisory-коллайдеры спавна, деградация UV1 и т.п.) разбираются по существу.
После бейка обязательна визуальная проверка через `mt_ref_render` (CPU) и `mt_gl_smoke`/
`mt_app --screenshot` по ракурсам дизайна §9; закатный свет требует перезапекания лайтмапов
(ADR-002 D2).

---

## 9. Шаг 6 — desktop и web

- Desktop: штатный `ctest -LE slow` и level-тесты; при изменении общих путей рендера —
  полный набор гейтов из ADR-001 D7 (`check_deps`, `check_flags`, `check_symbols`,
  `check_mojibake`, `git diff --check`).
- Web (после того как уровень стабилен; T-007):

  ```powershell
  python scripts/package_web_bundle.py --build-dir build/wasm-release/web-bundle `
    --out build/wasm-release/web-bundle --web-profile safe
  python scripts/check_web_bundle.py ...   # параметры по --help
  ```

  Профили `safe|compact|etc1`; категория `levels` ≤ 32 МиБ в `safe` (ADR-001 D6, ADR-002 D5).
  Один и тот же `.mtlvl` обслуживается общим C-загрузчиком на desktop и в WASM; никакого
  runtime-импорта и desktop-only путей.

---

## 10. Что коммитить, а что генерировать

По ADR-001 D4 для `levels/bando_v2/` (и аналогично для других уровней ветки):

**Коммитится (нейтральные источники и текст уровня):**

- `level.json`, `level.yaml`, `level.i18n.json`, `golden.json`, `README.md`, `gen/*.json`;
- `src/**/*.obj` (+ `.mtl`, если есть), используемые `src/**/*.png`;
- `src/**/build_*.py` и другие Python-генераторы;
- `asset_manifest.json` (SBOM по каждому внешнему ассету);
- `ATTRIBUTION.md` (CC-BY и общий список источников);
- финальный скомпилированный `bando_v2.mtlvl` (как для остальных уровней).

**Не коммитится (генерируется детерминированно):**

- `**/*.mtmesh`, `**/*.mttex`, лайтмапы/`.mtbs` (пересобираются через `import-mesh`,
  `pack-texture`, `bake-level`);
- `build/`, `output/`, `__pycache__/`, временные рендеры и экспорты;
- большие сырые библиотеки, 4K/PSD, `.blend` с упакованными текстурами. Исключение: малые
  (< ~5 МиБ) ключевые `.blend` только с явного решения оркестратора; обычно источник правды —
  Python-генератор + экспортированный OBJ/PNG.

Для `tools/blender/` коммитятся только версионируемые Python-скрипты (`export_scene.py`,
`build_sample.py`, `_common.py`); результаты их запуска в репозиторий не попадают.

---

## 11. Ограничения импортёра (помнить при подготовке)

- MTL читается только для имён материалов; параметры/текстуры MTL в `.mtmesh` не переносятся —
  материал уровня задаёт автор в `level.json`.
- V-координата UV не инвертируется: если текстура лежит вверх ногами, править UV/источник,
  а не ждать флипа.
- LOD1/2 при импорте не генерируются (`lod_count=1`); чанкинг — по треугольникам без разрыва
  треугольника.
- Палитровые/grayscale PNG поддерживаются декодером T-001; 16-bit и Adam7 interlace — нет
  (явная ошибка).
- Имена частей стабильны и детерминированы (сортированные ключи `(group, material)`);
  переименование группы/материала в источнике меняет имена `.mtmesh` и ссылки в level.

---

## 12. Интеграция с каталогом T-003

Каталог `asset_catalog.md` — список источников и бюджетов; дизайн `bando_v2_design.md` —
зоны, имена объектов и список светящихся элементов. Порядок работы T-005:

1. Для каждой строки каталога (например Grab3D `construction-crane`, Poly Haven
   `overhead_crane`, ambientCG `CorrugatedSteel009`) завести запись SBOM в
   `levels/bando_v2/asset_manifest.json` и рабочий каталог `src/<zone>/`.
2. Скачать исходник во временный/рабочий каталог (не в `research/` и не в git до подготовки).
3. Прогнать `export_scene.py` с децимацией под бюджет строки каталога (поля `tris`/`polycount`
   — до конвертации; после децимации цифры меняются и фиксируются в `imported_polycount`).
4. Прогнать `import-mesh`/`pack-texture`, вставить фрагмент в level, добавить коллайдеры и
   материал (emissive/variant) согласно дизайн-документу.
5. Обновить SBOM (`sha256` исходника, модификации, `used_by` — зона/объект) и
   `ATTRIBUTION.md`; для собственных моделей источником является `build_*.py` с лицензией
   CC0-1.0 уровня.

---

## 13. Детерминизм и проверка моста (T-002, 2027-01-01)

Выполнено на машине PO, Blender 5.3.0, ветка
`task/T-002-nemotron-new-levels-blender-bridge` (родитель `nemotron-new-levels` с влитым T-001,
коммит `c3387de`).

- `build_sample.py` -> `sample.blend` (5 меш-объектов, 4 процедурные PNG, упакованы в blend);
  `export_scene.py` -> 5 OBJ + `sample.mtl` + 4 PNG + `manifest.json`; итог 186 треугольников,
  396 угловых вершин OBJ, 1 коллайдер-хинт.
- **Детерминизм экспорта (финальный прогон):** два экспорта одного `.blend` в разные каталоги
  дают полное совпадение SHA-256 всех 11 файлов (`SAME_BLEND_FILE_DIFFS=0`); хеш
  `manifest.json` финальной схемы (с полем `obj_input_axes`) =
  `b3bc2b1b7be686d05e252e6950e5f5cae5c73df06bf775bd4bd72cd2bd295687`. Хеши OBJ/PNG финального
  примера: `sample_container` `90a3d656a5d7f318e469a5957fc4047c519739194506a38e9f60941876420c0a`,
  `sample_bulb` `753dfeb8652b033ddc08cfbfc3e037a97410994c215a4025d0b5efc8f6585ddb`,
  `halo_a` `711d42f8be00b15ef20bff49eb93f94a0fc2c3aa31b4636e9d52f2f5954d6649`,
  `halo_b` `dfafb6c6a332781fa9c2365baeb77e5b635f7867c363d71f3c9103d5aedbbb31`,
  `neon_sign` `d76ddc99655e6ce5d830ba50cf66e210e070e8e8a9b9c010e60482b048af94f9`;
  PNG `11fefcc6…` (лампа), `e8cdbe76…` (гофра), `1bba1570…` (halo), `14978ce1…` (неон).
- Полная независимая пересборка `build -> export` в разных каталогах: все OBJ/PNG и хеши
  частей совпадают; манифесты отличаются **только** полем `source.sha256` (2 строки diff),
  потому что сам `.blend` не байт-детерминирован между процессами Blender (писатель
  встраивает сессионные и путёвые данные упакованных файлов). Это соответствует ADR-001 D4:
  `.blend` не является закоммиченным источником правды; источник правды — Python-генератор +
  OBJ/PNG.
- Опции проверены: `--decimate-ratio 0.5` (186→96 tris), `--target-tris 100`
  (ratio 0.537634, 102 tris), `--no-split-materials`, `--collider-hints all` (5 хинтов),
  `--scale 2.0` (AABB ящика ×2), `--vertex-format world`, `--no-pack` (внешние PNG,
  байт-идентичны исходным), повторный импорт собственного OBJ и GLB (AABB без дрейфа осей),
  ошибки `MT-BLENDER-E01/E02/E03/E08`.
- **Сквозной импорт T-001:** 5 OBJ моста + hand-written ground OBJ -> 6 `.mtmesh`; 4 PNG ->
  4 `.mttex`; мини-уровень `level.json` (5 пропов, 1 static ground, 2 box-коллайдера, спавн)
  -> `mtool validate` (0 ошибок; 3 advisory-предупреждения) ->
  `mtool compile --synthetic-lightmaps` -> `mtool info`: **mesh_count=6, texture_count=4,
  tri_count=188, lightmap_count=1**, все `checks.* = true`. AABB контейнера после
  `import-mesh --axes canonical` совпал с манифестом моста
  (`[-3,0,-1.22] … [3,2.59,1.22]`).
- Гейты репозитория: `python scripts/check_mojibake.py --root .` и `git diff --check` —
  результаты в отчёте задачи/PR.

---

## 14. Blender-MCP (необязательная интерактивная надстройка)

`mcp-for-blender` установлен в `C:\Python312` (14 инструментов), аддон `blender_mcp.py` включён
в пользовательских настройках Blender 5.3, глобальный конфиг OpenCode содержит сервер
`blender` (`C:\Python312\Scripts\mcp-for-blender.exe`, `localhost:9876`). Для живой сессии
нужен GUI Blender с кнопкой **Start MCP Server** в панели BlenderMCP (N). MCP состояни и
зависит от GUI, поэтому в детерминированный сборочный путь не входит: разведка и быстрое
моделирование через MCP заканчиваются переносом результата в версионируемый `build_*.py`
и headless-экспортом. Подробности и чек-лист — в навыке
`.opencode/skills/blender-level-assets/SKILL.md`.
