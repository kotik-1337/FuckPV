# handoff: asset_import (T-001-nemotron-new-levels, ADR-001)

**Состояние:** реализованы offline-команды `mtool import-mesh` и `mtool pack-texture`
(`tools/asset_import.py`, делегация из `tools/mtool.py`), stdlib-only; форматы `.mtmesh`
v1 / `.mttex` v1 / `.mtlvl` v1 и `include/mt_api` не меняются. Сериализация только через
канонические писатели `tools/mtgen/meshlib.py:write_mtmesh` и
`tools/mtgen/texcore.py:encode_mttex` (в последнем добавлен необязательный параметр
`max_mips` для `--no-mips`; поведение по умолчанию не изменилось). Каждый результат
проходит round-trip через `tools/mtlvl_build.py:_parse_mtmesh` / `_parse_mttex`.

## Команды

### `import-mesh`

```
python tools/mtool.py import-mesh <model.obj> \
    --asset-dir DIR --name ID \
    [--vertex-format prop|world] [--scale S] [--axes canonical|blender] \
    [--flip-winding] [--bind-texture MAT=tex://...mttex] \
    [--emit-fragment PATH] [--fragment-kind props|static_geometry] \
    [--report PATH] [--force]
```

* `--asset-dir DIR` или `--out DIR` — корень вывода (обязателен хотя бы один; при обоих
  приоритет у `--out`). `--name ID` — обязательный asset-относительный ID без расширения,
  например `levels/bando_v2/props/crate` (POSIX-путь, только `[A-Za-z0-9_./-]`, без `..`).
* Выход: `<root>/<name>__<part>.mtmesh`; при чанковании `<name>__<part>__c0.mtmesh`,
  `__c1.mtmesh`, …; ссылка для `level.json` — `mesh://<name>__<part>.mtmesh`.
* Часть = пара `(group-or-default, usemtl-or-default)`; `g` и `o` задают метку группы
  (последняя директива побеждает), `usemtl` — материал. `mtllib` читается только для имён
  в манифесте (MTL-файлы не загружаются: материалы задаёт автор в `level.json`).
* Поддерживаемый OBJ: `v`, `vt`, `vn`, `f` (`v`, `v/vt`, `v//vn`, `v/vt/vn`), положительные
  и отрицательные индексы, полигоны через фан-триангуляцию, комментарии `#`, CRLF,
  continuation `\\`. Нет `vn` → геометрическая нормаль по обмотке; нет `vt` → UV `(0,0)`.
* Каждый треугольник получает три собственные вершины (без дедупликации, порядок — порядок
  OBJ), поэтому чанк = до `20000` треугольников = `60000` вершин (жёсткий лимит `.mtmesh` v1);
  треугольник никогда не разрывается. По умолчанию `lod_count=1`, `vertex_format=1` (`prop`).
* `--bind-texture` (повторяемо) подставляет `diffuse` в подсказку фрагмента по имени
  материала из OBJ. Фрагмент **никогда не переписывает `level.json`**.

### `pack-texture`

```
python tools/mtool.py pack-texture <image.png> --out <x.mttex> \
    [--format rgba8|rgb565|dxt1] [--mips|--no-mips] [--size N] \
    [--report PATH] [--force]
```

* Декодер PNG (stdlib `zlib`): non-interlaced 8-bit, color types `0` (gray), `2` (RGB),
  `3` (palette, depth 1/2/4/8 с `PLTE`/`tRNS`), `4` (gray+alpha), `6` (RGBA); все 5
  фильтров scanline (0–4), множественные `IDAT`, проверка CRC. 16-bit и Adam7 → явная
  ошибка `MT-E-FORMAT` с кодом 2.
* Приведение к POT `64..1024`: `--size N` задаёт квадрат `N×N`; без него каждый канал
  округляется до ближайшего POT в `[64,1024]` (при равенстве — вверх, по минимальной
  границе 64). Ресайз — разделимый детерминированный box/area-фильтр в линейных байтах
  (без color management). Мипы строит `encode_mttex` тем же box-фильтром; `--no-mips`
  ограничивает цепочку уровнем 0.
* По умолчанию `rgba8` (режим без потерь, сохраняет альфу; `flags` bit2 = alpha при
  наличии полупрозрачных пикселей). `rgb565`/`dxt1` не хранят альфу в текущем кодеке: при
  альфа-источнике RGB кодируется, альфа отбрасывается с предупреждением в отчёте.
* Сгенерированные текстуры помечаются `tileable=false` (bit0 = 0), так как произвольный
  внешний image не обязан быть бесшовным.

## Контракт осей и масштаба

Канон проекта: **Y-up, −Z forward**, метры, правая система. `--axes canonical` (default) —
только `--scale`. `--axes blender` для исходника в системе Blender **Z-up / −Y forward**
применяет фиксированную собственную матрицу поворота (det = +1, 180° вокруг `(0,1,1)`):

```
[x_c]   [-1  0  0] [x_b]
[y_c] = [ 0  0  1] [y_b]      =>   x_c = -x_b,  y_c = z_b,  z_c = y_b
[z_c]   [ 0  1  0] [z_b]
```

Проверка: `+Z_b` (up) → `+Y_c` (up); `−Y_b` (forward) → `−Z_c` (forward); правая сторона
`−X_b` → `+X_c`. Наивная перестановка `(x, z, y)` имеет det = −1 (отражение) и переворачивает
обмотку — она **не** используется. `--flip-winding` обращает порядок углов каждого face до
фан-триангуляции; при отсутствии `vn` плоская нормаль пересчитывается по обновлённой обмотке,
а авторские `vn` нормализуются и сохраняются. UV из `vt` передаются без изменений (V без flip).

## Манифест и фрагмент

`<name>.import.json` (и `--report`, если задан — та же детерминированная копия):

```json
{
  "schema": "mt_asset_import-1.0",
  "source": "<путь OBJ как передан в CLI>",
  "source_sha256": "<sha256 исходника>",
  "parameters": {"name": "...", "vertex_format": "prop", "scale": 1.0,
                 "axes": "canonical", "flip_winding": false,
                 "chunk_vertex_limit": 60000, "triangles_per_chunk": 20000},
  "material_libraries": ["props.mtl"],
  "part_count": 2, "file_count": 2,
  "total_vertices": 42, "total_triangles": 14,
  "parts": [{"part": "body", "chunk": 0, "chunk_count": 1,
             "group": "body", "material": "wood",
             "ref": "mesh://levels/x/crate__body.mtmesh",
             "file": "levels/x/crate__body.mtmesh",
             "vertex_count": 36, "triangles": 12,
             "aabb_min": [0, 0, 0], "aabb_max": [1, 1, 1],
             "sha256": "...", "file_hash": "0x..."}]
}
```

Без полей времени и абсолютных путей вывода: повторный импорт того же OBJ даёт
байт-в-байт те же `.mtmesh`, манифест, отчёт и фрагмент. `--emit-fragment` пишет
`{"props": [...], "materials": [...]}` (или `{"static_geometry": [...], "materials": [...]}`)
с `mesh://`, `mat://` и (при `--bind-texture`) `tex://` ссылками и identity-transform.

## Коды ошибок

`0` ok · `1` usage/validation (`MT-E-ARG`) · `2` формат/данные (`MT-E-FORMAT`: битый OBJ/PNG,
16-bit/interlace, неверный индекс) · `3` файл/IO (`MT-E-IO-NOTFOUND`, `MT-E-IO-EXISTS`,
`MT-E-IO-WRITE`) · `4` internal (`MT-E-INTERNAL`). Запись атомарная (`<target>.tmp` +
`os.replace`); существующие выходы без `--force` не перезаписываются, проверка всех целей
выполняется до записи.

## Сквозной пример

```
python tools/mtool.py import-mesh src/crate_sign.obj --asset-dir levels/bando_v2/assets \
    --name levels/bando_v2/props/crate --emit-fragment levels/bando_v2/gen/crate.fragment.json
python tools/mtool.py pack-texture src/crate.png --out levels/bando_v2/assets/levels/bando_v2/props/crate.mttex
# автор вручную вносит mesh://... и tex://... в level.json (variant prop / emissive)
python tools/mtool.py validate levels/bando_v2/level.json --asset-dir levels/bando_v2/assets
python tools/mtool.py compile levels/bando_v2/level.json -o levels/bando_v2/bando_v2.mtlvl \
    --asset-dir levels/bando_v2/assets [--synthetic-lightmaps]
python tools/mtool.py info levels/bando_v2/bando_v2.mtlvl --json
```

## Проверки и ограничения

* `tests/tooling/test_asset_import.py` (зарегистрирован в `CMakeLists.txt` как
  `asset_import_test`, без `slow`): 170 проверок — OBJ-части, отрицательные индексы,
  полигоны, чанкование 120k вершин, детерминизм ×2, фрагмент/манифест, все 5 фильтров
  PNG и цветовые типы, resize/мипы/форматы, сквозной мини-уровень (`validate` → `compile`
  → `info` → опционально C `test_render_retro_level --check`).
* Ограничения: `mtllib` не загружается; MTL-материалы и текстурные привязки задаёт автор;
  V-координата UV не инвертируется (если текстура перевёрнута — править источник/UV);
  текущий `encode_dxt1` — непрозрачный BC1 без 1-bit alpha, для альфы использовать `rgba8`;
  LOD1/2 при импорте не генерируются (`lod_count=1`).
