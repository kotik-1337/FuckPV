# Пробелы mtlvl для полноценных локаций FPV-симулятора

Дополнение к `report.md` (11_creative_research, 2026-12-23; `RESEARCH-011-creative-research`).

## Уже есть

| Возможность | Где подтверждено |
|---|---|
| Схема 1.1: `static_geometry`, `props`, `gates`, `checkpoints`, `spawn_points`, `triggers`, `colliders`, `audio_emitters`, `race`, `nav`, `track`, `editor_hints` | `tools/schemas/level_schema_1_1.json` |
| Мир: `bounds`, `geometry_mode` (bsp/grid), `grid`, `sky`, `fog`, `ambient`, `lightmap`, `out_of_bounds` | `tools/schemas/level_schema_1_1.json` |
| Материал: `variant`, `tint`, `uv_scale`, `uv_offset`, `alpha_ref`, `emissive`, `diffuse`, `detail` | `tools/schemas/level_schema_1_1.json`, `$defs.material_ref` |
| Коллайдеры: `box`, `convex` (4–128 вершин), `trimesh`; флаги `solid/one_way/kill/water/no_drone`; материал (friction/restitution/surface) | `tools/schemas/level_schema_1_1.json`, `$defs.collider` |
| `.mtmesh` v1: uint16-индексы, ≤60 000 вершин, 1–3 LOD, AABB, file_hash | `tools/mtlvl_build.py:1244-1350` |
| `.mttex` v1: RGBA8/RGB565/DXT1/R8, мипы | `tools/mtlvl_build.py:1354+` |
| Компилятор/валидатор/превью: `mtool.py` (`validate`, `compile`, `gen-mesh`, `gen-texture`, `bake-lightmaps`, `bake-level`, `info`, `check-source`, `preview`) | `tools/mtool.py`, `levels/*/README.md` |
| Запечённые lightmap RGB565, до 8 страниц 512² | `tools/schemas/level_schema_1_1.json`, `01_levels_common/report.md` |

## Пробелы

1. **Импорт мешей.** `mtlvl_build.py` парсит только `.mtmesh` (`MESH_MAGIC = b"MTMSH"`). Нет OBJ/glTF/FBX/PLY-импортера; `tools/mtgen` — процедурные примитивы. → нужен `import-mesh`.
2. **Импорт текстур.** Нет упаковки PNG → `.mttex`; `gen-texture` — процедурные спеки. → нужен `pack-texture`.
3. **Материалы.** Нет normal/specular/roughness/metallic, PBR не поддерживается (GL 2.1/WebGL1, ретро-шейдер). Есть только diffuse+detail, tint, uv_scale/offset, alpha_ref, emissive. → запекание или расширение шейдера (ADR).
4. **Вода.** `research/05_graphics_levels/report.md` фиксирует «Water — нет»; в схеме только флаг `water` коллайдера.
5. **Растительность/инстансинг.** Нет системы инстансов/билбордов; каждый PROP — draw call.
6. **LOD.** В `MESD` экспортируется только LOD0; LOD-цепочка пропов не экспортируется (`01_levels_common/report.md`, вывод 7). Лимит LOD в `.mtmesh` — 1..3.
7. **Merge статики.** `merge_static_props=false`, `detail_props=false`; каждый SURF/PROP = 1 draw call; жёсткий предел 250 DC (`ADR-029`, `01_levels_common` вывод 8, 12).
8. **Рельеф.** Нет heightmap/terrain-генератора; `geometry_mode=grid` — ячеечная PVS-сетка, не источник рельефа. Рельеф — обычный меш.
9. **Коллизии.** Схема поддерживает `trimesh`, но валидатор V-37 пропускает проверку mesh-коллайдеров; на практике используются box-коллайдеры. Нужна поддержка trimesh/BVH и автогенерация коллайдеров.
10. **Аудио/ветер/навигация.** `audio_emitters`, `wind_volumes`, `nav` пустые (решение PO: MVP без них).
11. **Редактор.** Визуального редактора уровней внутри FuckPV нет; `editor_hints` — только подсказки. Рабочий путь — внешний редактор + импорт.
12. **Бюджеты.** ≤150k tris (error), цель 50–100k (warning), ≤150–200 видимых SURF+PROP, ≤250 DC, ≤64 МБ текстур, ≤8 lightmap-страниц 512². Импорт «как есть» из фотограмметрии/Blender эти бюджеты превысит.

## Рекомендуемый порядок закрытия

1. `import-mesh` (OBJ, затем glTF) + `pack-texture` (PNG → `.mttex`).
2. Генератор рельефа из heightmap (PNG/R16) с LOD.
3. Экспорт LOD-цепочек пропов + merge/инстансинг статики.
4. `trimesh`-коллизии и автогенерация.
5. Вода/растительность/аудио/ветер — post-MVP по решению PO.
