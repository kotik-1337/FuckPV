# Уровень 3 `bando_v2` — «Bando V2: North Node»

Третий уровень проекта (отдельный от `bando`; `race_ring` и `bando` не меняются):
серый блокинг заброшенного промкомплекса 420×320×268 м
(`world.bounds = [-210,-8,-160]..[210,260,160]`, потолок **260**), режим `freestyle`,
лицензия `CC0-1.0`, схема `level.json` 1.1, `geometry_mode = "grid"` (ячейка 24 м,
PVS heightfield). Дизайн — `docs/current_research/16_levels_stage5-nemotron-new-levels/bando_v2_design.md`.

Блокинг (`T-006a`) содержит только раскладку, коллизии, спавны, закатный `world`
(sky/fog/ambient) и 16 камер приёмки (`editor_hints.camera_bookmarks`). Финальный
арт (`src/cc0`, `src/custom`, `src/textures`), glow и запечённый свет — `T-006b`.

## Состав блокинга

- `level.json` — исходник уровня (схема `tools/schemas/level_schema_1_1.json`),
  генерируется детерминированно: `python levels/bando_v2/build_level.py --check`.
- `level.yaml` — авторский dual-format (ADR-042), генерируется из `level.json`:
  `python tools/mtool.py emit-yaml levels/bando_v2/level.json -o levels/bando_v2/level.yaml --force`
  (114 467 Б, 6 anchors / 101 alias, LF). `canonical_json` и `source_hash` JSON/YAML
  совпадают (`0x7be2f55db1066554`), повторная генерация байт-в-байт совпадает.
- `level.i18n.json` — RU/EN названия/описания уровня (sidecar, на `source_hash` не влияет).
- `gen/*.mesh.gen.json` — 5 спек мешей (`mtool gen-mesh`): общий unit-cube
  `blockout_unit` (prop, 12 tris) и 4 квада земли `ground_{nw,ne,sw,se}` (world,
  210×160 м каждый, `lightmap`-материал, 2 tris).
- `bando_v2.mtlvl` — скомпилированный уровень (коммитится): 2 172 296 Б,
  4 lightmap-страницы 512² RGB565 (по одной на квад земли), 0 текстур.
- `golden.json` — `content_hash`, `source_hash`, SHA-256 `.mtlvl`, бюджеты и счётчики секций.

Блокинг устроен так: вся видимая «серая» геометрия — 225 `PROP` из общего
unit-куба с per-instance `transform.scale` и vertexlit-материалами палитры
(11 материалов `mat://bv2/*`, два неоновых `neon_cyan`/`neon_mag` с `emissive = 2.2`);
статика мира — только 4 `SURF` земли. Физика — отдельная таблица 264 box-коллайдеров
(`colliders[]`, без convex/trimesh); границы мира — ground-плита y[-1,0], стены
x=±209.75 / z=±159.75 на y[0,260] и потолок y[259.5,260]. Спавны — 5 точек
`SPWN`: `sp_free_start` (0, 1.6, 96) yaw 0, `sp_respawn` (0, 1.8, 88) yaw 0
(OOB-респавн), `sp_west_yard` (-120, 1.8, 96) yaw -20, `sp_east_silos`
(120, 1.8, 100) yaw 25, `sp_north_avenue` (6, 1.8, -86) yaw 0.
`gates: []`, `checkpoints: []`, `race: {}`, `detail_props.enabled = false`.

`meta.difficulty = 3` (не 4 из дизайна): сохраняет порядок сканирования
`race_ring` (2) → `bando` (3) → `bando_v2` (3, tie-break по id); UI/меню видят
три уровня (`count=3`).

## Зоны (14, Z01–Z14)

| Зона | Содержимое блокинга (габариты/ключевые объёмы) |
|---|---|
| Z01 Club Yard | клуб-контейнер 12×3.2×3.2 `(-20,58)` с неоновой вывеской, склад, штабель, граффити-стена `(8,104)`, столбы гирлянд, костровая площадка `(0,79)` |
| Z02 Hangar A | 72×44×18 м, южные ворота 14×10, северные 10×8, боковая дверь, люк в крыше 14×10, мостовой кран-балка y13, колонны |
| Z03 Hangar B | 56×36×15 м, сквозные порталы 12×9 (юг/север), боковой проём 5×5, антресоль y5.2, колонны |
| Z04 Tower Crane | мачта 3.4×104×3.4 в `(155,-100)`, кабина y104–108, апекс y108–112, стрела на запад x[93,153] y≈105.5, противовес/лебёдка; dive-колодец x[158,172], z[-108,-92], y[15,190] свободен от коллайдеров |
| Z05 Gantry Yard | козловой кран: 4 ноги, балка 44 м на y22–24, тельфер, штабели под краном |
| Z06 Container Maze | 5 рядов контейнеров 6×2.6×2.4 (включая двухъярусный), два моста, неоновые кромки; коридор-каньон z≈3..9 |
| Z07 Silos / pipes | 4 силоса 9×9 (h32–38), кольцевые площадки на двух, 3 цистерны 12×3.5, N-S и E-W эстакады труб на опорах, riser |
| Z08 Scaffold / wells | каркас из 6 колонн 28.8 м с плитами y3.6/7.2/14.4/21.6/28.8 и проёмами под шахты, леса (общий box-коллайдер) |
| Z09 Causeway | надземный мост y5.7–6.3 (4 секции по 55 м, x≈-110..110), опоры, южная и северная рампы |
| Z10 Perimeter | забор h5 по x=±196 / z=±148, 4 вышки h14 в `(±185,±137)`, 4 мачты света h20–24, южные ворота у `(0,148)` |
| Z11 Parking | плита-крыша y6.0 (78×48), колонны, рампа, северная стена с проёмом у `sp_west_yard`, 2 контейнера (наземный вариант вместо полуподземного бункера) |
| Z12 Gate Park | 5 ворот разной высоты (3–12 м) в связке по диагонали + мачта |
| Z13 Stack Yard | слитые ряды штабелей (−2.6/5.2 м), трубы, блоки |
| Z14 Chimney | кирпичная труба h60 (два яруса 5.5→3.8), руины котельной, труба к ангару |

## Сборка (во временный каталог)

Из корня репозитория (Python 3.12+, собранный `mtbake` из `build/`):

```powershell
$assets = "build/bv_blockout_assets"
$out    = "build/bv_out"
python tools/mtool.py gen-mesh levels/bando_v2/gen/*.mesh.gen.json --asset-dir $assets --force
python levels/bando_v2/build_level.py --check
python tools/mtool.py validate levels/bando_v2/level.json --asset-dir $assets --json
python tools/mtool.py bake-level --level levels/bando_v2/level.json --asset-dir $assets `
       --out $out --mtbake build/windows-clangcl/mtbake.exe --quality normal --bounce 1 --force
python tools/mtool.py info $out/bando_v2.mtlvl --json
python tools/mtool.py check-source levels/bando_v2/level.json $out/bando_v2.mtlvl
Copy-Item $out/bando_v2.mtlvl levels/bando_v2/bando_v2.mtlvl -Force
```

`bake-level` детерминирован (`bake_deterministic = true`, `compile_deterministic = true`):
повторный прогон даёт побайтово тот же `bando_v2.mtlvl`. `validate --asset-dir` —
0 ошибок (только предупреждение `V-37` о пропуске mesh-коллайдеров: все 264 коллайдера —
box). `check-source` — `OK source_hash=0x7be2f55db1066554`.

Ожидаемые бюджеты блокинга: `tris = 20` (геометрия 5 мешей; 225 prop-инстансов куба),
`SURF + PROP = 4 + 225 = 229`, `textures = 0`, `colliders = 264` box,
`lightmap = 4` страницы 512² RGB565, `.mtlvl` ≈ 2,17 МБ. Число видимых объектов (229)
выше целевого бюджета финального уровня (≤170 SURF+PROP): это промежуточный блокинг,
в `T-006b` зоны заменяются объединёнными мешами/атласами.

## Проверка и скриншоты

```powershell
# 16 ракурсов приёмки (§9 дизайна) через CPU-референс:
build/windows-clangcl/mt_ref_render.exe --level levels/bando_v2/bando_v2.mtlvl `
  --camera 120,70,180,-27.6,-9.8,95 --width 960 --height 540 `
  --out build/bv_shots/bv_01_sunset_overview.png --force
# headless-проверка приложения: LEVELS count=3 skipped=0, LEVEL_I18N index=2 id=bando_v2
build/windows-clangcl/mt_app.exe --headless --frames 60 --width 640 --height 360 `
  --level levels/bando_v2/bando_v2.mtlvl --preset presets/drone_5_freestyle.json
```

`meta.preview_camera` — `[120,70,150]` yaw -27.6 pitch -9.8 fov 95 (внутри bounds+8;
камера `bv_01` из §9 стоит в `z=180`, за пределами bounds+8, и используется только
как книга камер для рендера).
